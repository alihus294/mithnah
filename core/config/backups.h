// Config backups (DIRECTOR-VERDICT "Persistence": seven daily backups plus one before every migration), in `<data>/backups/`.
//
// The storage seam (storage::FileOps) cannot list a directory, so the names are fixed and nothing needs pruning:
//   config.daily-<k>.json          k = 0..6, seven slots chosen by CONTENT, so a PC that runs only on some days still keeps its
//                                  last 7 run days: today's backup goes into an empty (or unreadable) slot, else into a slot dated
//                                  after today (the clock was wrong, then fixed), else over the oldest day. At most one per day.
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

/// `retry` of every call: the caller's backoff; a save passes one with a PauseBudget so the backups share its 250 ms.
class ConfigBackups {
public:
    ConfigBackups(storage::DurableFiles& files, QString backupDir, EnsureDir ensureDir);

    QString dailyPath(int slot) const;
    QString preMigrationPath(int fromVersion) const;

    /// True when one of the daily slots holds a backup taken on `day`.
    bool hasDaily(const common::CivilDate& day, const storage::RetryPolicy& retry = storage::RetryPolicy());
    /// Writes today's backup into the slot chosen as described in the file comment (the slot already holding `day`, if any).
    common::Status writeDaily(const QJsonObject& config, const common::CivilDate& day,
                              const storage::RetryPolicy& retry = storage::RetryPolicy());
    common::Status writePreMigration(const QJsonObject& originalConfig, int fromVersion, const common::CivilDate& day,
                                     const storage::RetryPolicy& retry = storage::RetryPolicy());
    /// The newest readable daily backup whose config schemaVersion lies in [minVersion, maxVersion], or nothing.
    std::optional<BackupRead> newestDaily(int minVersion, int maxVersion);

    static storage::Verdict judge(const QByteArray& bytes);

private:
    common::Status write(const QString& path, const QJsonObject& config, const char* reason, const common::CivilDate& day,
                         const storage::RetryPolicy& retry);
    std::optional<BackupRead> read(const QString& path, const storage::RetryPolicy& retry);
    /// The slot for a backup of `day` (see the file comment).
    int chooseDailySlot(const common::CivilDate& day, const storage::RetryPolicy& retry);

    storage::DurableFiles& files_;
    QString dir_;
    EnsureDir ensureDir_;
};

}  // namespace mithnah::config
