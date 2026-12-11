// Config backups (DIRECTOR-VERDICT "Persistence": seven daily backups plus one before every migration), in `<data>/backups/`.
//
// The storage seam (storage::FileOps) cannot list a directory, so the names are fixed and nothing needs pruning:
//   config.daily-<k>.json          k = (civil day number of the OS wall date) mod 7: the newest backup of each of the last 7 days the
//                                  app ran on; day d+7 overwrites day d. At most one write per day.
//   config.pre-migration-v<N>.json the file exactly as it was before migrating from schema N (one per migration).
// Each file is a wrapper {"format":"mithnah.config-backup","formatVersion":1,"reason":"daily"|"pre-migration","day":"YYYY-MM-DD",
// "config":{...}}, written through DurableFiles (atomic, last-good kept).
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <functional>
#include <optional>

#include "common/civil_date.h"
#include "common/result.h"
#include "storage/atomic_file.h"

namespace mithnah::config {

constexpr int kDailyBackups = 7;

/// Creates a directory (and its parents); true when it exists afterwards. Production: QDir().mkpath.
using EnsureDir = std::function<bool(const QString& dir)>;
EnsureDir defaultEnsureDir();

struct BackupRead {
    QJsonObject config;  ///< the wrapped config object, as stored
    common::CivilDate day;
    QString path;
};

class ConfigBackups {
public:
    ConfigBackups(storage::DurableFiles& files, QString backupDir, EnsureDir ensureDir);

    QString dailyPath(const common::CivilDate& day) const;
    QString preMigrationPath(int fromVersion) const;

    /// True when the daily slot of `day` already holds a backup taken on `day`.
    bool hasDaily(const common::CivilDate& day);
    common::Status writeDaily(const QJsonObject& config, const common::CivilDate& day);
    common::Status writePreMigration(const QJsonObject& originalConfig, int fromVersion, const common::CivilDate& day);
    /// The newest readable daily backup whose config schemaVersion lies in [minVersion, maxVersion], or nothing.
    std::optional<BackupRead> newestDaily(int minVersion, int maxVersion);

    static storage::Verdict judge(const QByteArray& bytes);

private:
    common::Status write(const QString& path, const QJsonObject& config, const char* reason, const common::CivilDate& day);
    std::optional<BackupRead> read(const QString& path);

    storage::DurableFiles& files_;
    QString dir_;
    EnsureDir ensureDir_;
};

}  // namespace mithnah::config
