#include "config/backups.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>

#include "config/schema.h"

namespace mithnah::config {

namespace {

const QString kFormat = QStringLiteral("mithnah.config-backup");

QString dayText(const common::CivilDate& d) {
    return QStringLiteral("%1-%2-%3")
        .arg(d.y, 4, 10, QLatin1Char('0'))
        .arg(d.m, 2, 10, QLatin1Char('0'))
        .arg(d.d, 2, 10, QLatin1Char('0'));
}

std::optional<common::CivilDate> parseDay(const QString& s) {
    if (s.size() != 10 || s.at(4) != QLatin1Char('-') || s.at(7) != QLatin1Char('-')) return std::nullopt;
    bool okY = false;
    bool okM = false;
    bool okD = false;
    const common::CivilDate d{s.left(4).toInt(&okY), s.mid(5, 2).toInt(&okM), s.mid(8, 2).toInt(&okD)};
    if (!okY || !okM || !okD || !common::isValid(d)) return std::nullopt;
    return d;
}

std::optional<QVector<int>> parseKeptList(const QByteArray& bytes) {
    const QJsonDocument doc = QJsonDocument::fromJson(bytes);
    const QJsonValue list = doc.object().value(QStringLiteral("slots"));
    if (!list.isArray()) return std::nullopt;
    QVector<int> out;
    for (const QJsonValue& v : list.toArray()) {
        const int k = v.toInt(-1);
        if (k < 0 || k >= kDailyBackups) return std::nullopt;
        if (!out.contains(k)) out.append(k);
    }
    return out;
}

/// The slot is empty or its content is damaged. Any other error: it exists and cannot be read now.
bool saysNothingUsable(const common::Error& e) { return e.code == storage::kErrNotFound || e.code == storage::kErrCorrupt; }

}  // namespace

EnsureDir defaultEnsureDir() {
    return [](const QString& dir) { return QDir().mkpath(dir); };
}

ConfigBackups::ConfigBackups(storage::DurableFiles& files, QString backupDir, EnsureDir ensureDir)
    : files_(files), dir_(std::move(backupDir)), ensureDir_(std::move(ensureDir)) {}

QString ConfigBackups::dailyPath(int slot) const {
    return dir_ + QStringLiteral("/config.daily-") + QString::number(slot) + QStringLiteral(".json");
}

QString ConfigBackups::keptListPath() const { return dir_ + QStringLiteral("/config.kept-slots.json"); }

QString ConfigBackups::preMigrationPath(int fromVersion) const {
    return dir_ + QStringLiteral("/config.pre-migration-v") + QString::number(fromVersion) + QStringLiteral(".json");
}

storage::Verdict ConfigBackups::judge(const QByteArray& bytes) {
    if (bytes.size() > 2 * kMaxFileBytes) return storage::Verdict::Corrupt;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return storage::Verdict::Corrupt;
    const QJsonObject o = doc.object();
    if (o.value(QStringLiteral("format")).toString() != kFormat || !o.value(QStringLiteral("config")).isObject() ||
        !parseDay(o.value(QStringLiteral("day")).toString())) {
        return storage::Verdict::Corrupt;
    }
    return storage::Verdict::Intact;
}

storage::Verdict ConfigBackups::judgeKeptList(const QByteArray& bytes) {
    return parseKeptList(bytes) ? storage::Verdict::Intact : storage::Verdict::Corrupt;
}

common::Result<QVector<int>> ConfigBackups::keptSlots(const storage::RetryPolicy& retry) {
    storage::ReadOptions options;
    options.retry = retry;
    const common::Result<storage::DurableRead> r = files_.readDurable(keptListPath(), &ConfigBackups::judgeKeptList, options);
    if (r) return parseKeptList(r.value().bytes).value_or(QVector<int>());
    if (saysNothingUsable(r.error())) return QVector<int>();
    return r.error();
}

common::Status ConfigBackups::writeKeptSlots(const QVector<int>& dailySlots, const storage::RetryPolicy& retry) {
    if (ensureDir_ && !ensureDir_(dir_)) {
        return common::Status::failure(storage::kErrIo, "cannot create backup directory " + dir_.toStdString());
    }
    QJsonArray a;
    for (int k : dailySlots) a.append(k);
    QJsonObject o;
    o.insert(QStringLiteral("slots"), a);
    return files_.writeDurable(keptListPath(), QJsonDocument(o).toJson(QJsonDocument::Compact), &ConfigBackups::judgeKeptList, retry,
                               storage::StuckLastGood::Skip);
}

common::Status ConfigBackups::keep(const QVector<int>& dailySlots, const storage::RetryPolicy& retry) {
    const common::Result<QVector<int>> before = keptSlots(retry);
    if (!before) return before.error();
    QVector<int> all = before.value();
    for (int k : dailySlots) {
        if (!all.contains(k)) all.append(k);
    }
    if (all.size() == before.value().size()) return common::Status();
    return writeKeptSlots(all, retry);
}

common::Status ConfigBackups::write(const QString& path, const QJsonObject& config, const char* reason,
                                    const common::CivilDate& day, const storage::RetryPolicy& retry) {
    if (ensureDir_ && !ensureDir_(dir_)) {
        return common::Status::failure(storage::kErrIo, "cannot create backup directory " + dir_.toStdString());
    }
    QJsonObject w;
    w.insert(QStringLiteral("format"), kFormat);
    w.insert(QStringLiteral("formatVersion"), 1);
    w.insert(QStringLiteral("reason"), QString::fromLatin1(reason));
    w.insert(QStringLiteral("day"), dayText(day));
    w.insert(QStringLiteral("config"), config);
    // Skip: a slot whose own last-good is stuck must not stop the daily backups. What the slot held was read before it was chosen.
    return files_.writeDurable(path, QJsonDocument(w).toJson(QJsonDocument::Indented), &ConfigBackups::judge, retry,
                               storage::StuckLastGood::Skip);
}

common::Result<BackupRead> ConfigBackups::read(const QString& path, const storage::RetryPolicy& retry) {
    storage::ReadOptions options;
    options.retry = retry;
    common::Result<storage::DurableRead> r = files_.readDurable(path, &ConfigBackups::judge, options);
    if (!r) return r.error();
    const QJsonObject o = QJsonDocument::fromJson(r.value().bytes).object();
    const auto day = parseDay(o.value(QStringLiteral("day")).toString());
    if (!day) return common::Error{storage::kErrCorrupt, "backup without a day"};  // unreachable: judge() checked it
    return BackupRead{o.value(QStringLiteral("config")).toObject(), *day, path};
}

bool ConfigBackups::hasDaily(const common::CivilDate& day, const storage::RetryPolicy& retry) {
    const QVector<int> kept = keptSlots(retry).valueOr(QVector<int>());
    for (int k = 0; k < kDailyBackups; ++k) {
        if (leftAlone_.contains(k) || kept.contains(k)) continue;
        const auto b = read(dailyPath(k), retry);
        if (b && b.value().day == day) return true;
    }
    return false;
}

common::Result<int> ConfigBackups::chooseDailySlot(const common::CivilDate& day, const storage::RetryPolicy& retry) {
    std::optional<int> empty;
    std::optional<int> future;
    std::optional<int> oldest;
    common::CivilDate oldestDay;
    std::optional<int> sameDay;
    std::optional<int> newestKept;
    common::CivilDate newestKeptDay;
    common::Error unreadable{storage::kErrIo, "every daily slot is left alone"};
    const common::Result<QVector<int>> keptRead = keptSlots(retry);
    if (!keptRead) return keptRead.error();  // any slot may be a kept one: the next save tries again
    const QVector<int> kept = keptRead.value();
    const auto consider = [&](int k, const common::CivilDate& held) {
        if (held == day) {
            if (!sameDay) sameDay = k;
        } else if (day < held) {
            if (!future) future = k;
        } else if (!oldest || held < oldestDay) {
            oldestDay = held;
            oldest = k;
        }
    };
    for (int k = 0; k < kDailyBackups; ++k) {
        if (leftAlone_.contains(k)) continue;
        const auto b = read(dailyPath(k), retry);
        if (!b) {
            if (!saysNothingUsable(b.error())) unreadable = b.error();  // it may hold a good backup: not ours to overwrite
            else if (!empty) empty = k;
            continue;
        }
        const common::CivilDate held = b.value().day;
        if (!kept.contains(k)) {
            consider(k, held);
        } else if (!newestKept) {
            newestKept = k;
            newestKeptDay = held;
        } else if (newestKeptDay < held) {
            consider(*newestKept, newestKeptDay);
            newestKept = k;
            newestKeptDay = held;
        } else {
            consider(k, held);
        }
    }
    if (sameDay) return *sameDay;
    if (empty) return *empty;
    if (future) return *future;
    if (oldest) return *oldest;
    if (newestKept) return *newestKept;  // the only slot there is: the settings in use need a backup
    return unreadable;
}

common::Status ConfigBackups::writeDaily(const QJsonObject& config, const common::CivilDate& day, const storage::RetryPolicy& retry) {
    const common::Result<int> slot = chooseDailySlot(day, retry);
    if (!slot) return slot.error();
    QVector<int> kept = keptSlots(retry).valueOr(QVector<int>());
    if (kept.contains(slot.value())) {
        kept.removeAll(slot.value());  // first: else the new backup would be the one that is kept
        const common::Status s = writeKeptSlots(kept, retry);
        if (!s) return s;
    }
    return write(dailyPath(slot.value()), config, "daily", day, retry);
}

common::Status ConfigBackups::writePreMigration(const QJsonObject& originalConfig, int fromVersion, const common::CivilDate& day,
                                                const storage::RetryPolicy& retry) {
    return write(preMigrationPath(fromVersion), originalConfig, "pre-migration", day, retry);
}

BackupScan ConfigBackups::scanDaily(int minVersion, int maxVersion, const storage::RetryPolicy& retry) {
    BackupScan out;
    const QVector<int> kept = keptSlots(retry).valueOr(QVector<int>());
    bool newestIsKept = false;
    for (int k = 0; k < kDailyBackups; ++k) {
        const auto b = read(dailyPath(k), retry);
        if (!b) {
            if (!saysNothingUsable(b.error())) {
                out.unreadable = true;
                out.unreadableSlots.append(k);
                out.errorCode = QString::fromStdString(b.error().code);
            }
            if (b.error().code != storage::kErrNotFound) out.found = true;
            continue;
        }
        out.found = true;
        const auto v = schemaVersionOf(b.value().config);
        if (!v || *v < minVersion || *v > maxVersion) continue;
        // Of two from the same day a kept one is the older: it was there when the store gave up.
        if (!out.newest || out.newest->day < b.value().day || (newestIsKept && out.newest->day == b.value().day)) {
            out.newest = b.value();
            newestIsKept = kept.contains(k);
        }
    }
    return out;
}

}  // namespace mithnah::config
