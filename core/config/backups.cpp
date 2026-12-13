#include "config/backups.h"

#include <QDir>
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
    for (int k = 0; k < kDailyBackups; ++k) {
        if (leftAlone_.contains(k)) continue;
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
    common::Error unreadable{storage::kErrIo, "every daily slot is left alone"};
    for (int k = 0; k < kDailyBackups; ++k) {
        if (leftAlone_.contains(k)) continue;
        const auto b = read(dailyPath(k), retry);
        if (!b) {
            if (!saysNothingUsable(b.error())) unreadable = b.error();  // it may hold a good backup: not ours to overwrite
            else if (!empty) empty = k;
            continue;
        }
        const common::CivilDate& held = b.value().day;
        if (held == day) return k;
        if (day < held) {
            if (!future) future = k;
            continue;
        }
        if (!oldest || held < oldestDay) {
            oldestDay = held;
            oldest = k;
        }
    }
    if (empty) return *empty;
    if (future) return *future;
    if (oldest) return *oldest;
    return unreadable;
}

common::Status ConfigBackups::writeDaily(const QJsonObject& config, const common::CivilDate& day, const storage::RetryPolicy& retry) {
    const common::Result<int> slot = chooseDailySlot(day, retry);
    if (!slot) return slot.error();
    return write(dailyPath(slot.value()), config, "daily", day, retry);
}

common::Status ConfigBackups::writePreMigration(const QJsonObject& originalConfig, int fromVersion, const common::CivilDate& day,
                                                const storage::RetryPolicy& retry) {
    return write(preMigrationPath(fromVersion), originalConfig, "pre-migration", day, retry);
}

BackupScan ConfigBackups::scanDaily(int minVersion, int maxVersion, const storage::RetryPolicy& retry) {
    BackupScan out;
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
        if (!out.newest || out.newest->day < b.value().day) out.newest = b.value();
    }
    return out;
}

}  // namespace mithnah::config
