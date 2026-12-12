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
    return files_.writeDurable(path, QJsonDocument(w).toJson(QJsonDocument::Indented), &ConfigBackups::judge, retry);
}

std::optional<BackupRead> ConfigBackups::read(const QString& path, const storage::RetryPolicy& retry) {
    storage::ReadOptions options;
    options.retry = retry;
    common::Result<storage::DurableRead> r = files_.readDurable(path, &ConfigBackups::judge, options);
    if (!r) return std::nullopt;
    const QJsonObject o = QJsonDocument::fromJson(r.value().bytes).object();
    const auto day = parseDay(o.value(QStringLiteral("day")).toString());
    if (!day) return std::nullopt;
    return BackupRead{o.value(QStringLiteral("config")).toObject(), *day, path};
}

bool ConfigBackups::hasDaily(const common::CivilDate& day, const storage::RetryPolicy& retry) {
    for (int k = 0; k < kDailyBackups; ++k) {
        const auto b = read(dailyPath(k), retry);
        if (b && b->day == day) return true;
    }
    return false;
}

int ConfigBackups::chooseDailySlot(const common::CivilDate& day, const storage::RetryPolicy& retry) {
    std::optional<int> empty;
    std::optional<int> future;
    int oldest = 0;
    std::optional<common::CivilDate> oldestDay;
    for (int k = 0; k < kDailyBackups; ++k) {
        const auto b = read(dailyPath(k), retry);
        if (!b) {
            if (!empty) empty = k;
            continue;
        }
        if (b->day == day) return k;
        if (day < b->day) {
            if (!future) future = k;
            continue;
        }
        if (!oldestDay || b->day < *oldestDay) {
            oldestDay = b->day;
            oldest = k;
        }
    }
    if (empty) return *empty;
    if (future) return *future;
    return oldest;
}

common::Status ConfigBackups::writeDaily(const QJsonObject& config, const common::CivilDate& day, const storage::RetryPolicy& retry) {
    return write(dailyPath(chooseDailySlot(day, retry)), config, "daily", day, retry);
}

common::Status ConfigBackups::writePreMigration(const QJsonObject& originalConfig, int fromVersion, const common::CivilDate& day,
                                                const storage::RetryPolicy& retry) {
    return write(preMigrationPath(fromVersion), originalConfig, "pre-migration", day, retry);
}

std::optional<BackupRead> ConfigBackups::newestDaily(int minVersion, int maxVersion) {
    std::optional<BackupRead> best;
    for (int k = 0; k < kDailyBackups; ++k) {
        const auto b = read(dailyPath(k), storage::RetryPolicy());
        if (!b) continue;
        const auto v = schemaVersionOf(b->config);
        if (!v || *v < minVersion || *v > maxVersion) continue;
        if (!best || best->day < b->day) best = b;
    }
    return best;
}

}  // namespace mithnah::config
