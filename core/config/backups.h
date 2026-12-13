// Config backups (DIRECTOR-VERDICT "Persistence": seven daily backups plus one before every migration), in `<data>/backups/`.
//
// The storage seam (storage::FileOps) cannot list a directory, so the names are fixed and nothing needs pruning:
//   config.daily-<k>.json          k = 0..6, seven slots chosen by CONTENT, so a PC that runs only on some days still keeps its
//                                  last 7 run days: today's backup goes into an empty (or damaged) slot, else into a slot dated
//                                  after today (the clock was wrong, then fixed), else over the oldest day. At most one per day.
//   config.pre-migration-v<N>.json the file exactly as it was before migrating from schema N (one per migration).
// Each file is a wrapper {"format":"mithnah.config-backup","formatVersion":1,"reason":"daily"|"pre-migration","day":"YYYY-MM-DD",
// "config":{...}}, written through DurableFiles (atomic, last-good kept).
//
// Phase 7 (N2): a slot whose file exists but cannot be read now is "unreadable", never "absent" or "damaged": it is not written over, and
// scanDaily() reports it, because it may hold the newest backup. leaveAlone() keeps such slots untouched for the rest of a run even when
// they can be read again (ruling 45).
//
// After the store gave up on unreadable slots (ruling 73) the next start is an ordinary one, so the rotation itself has to spare them:
//   config.kept-slots.json         {"slots":[k,...]}: the slots that could not be read when the store gave up.
// While such a slot cannot be read it is never written (as every unreadable slot). Once it can be read, the NEWEST kept backup stays out of
// the rotation, also when it is dated today, as long as another slot can take the new backup; older kept ones rotate normally and
// leave the list when they are replaced. scanDaily() reads kept slots like the others.
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QVector>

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

struct BackupScan {
    std::optional<BackupRead> newest;  ///< the newest readable daily backup of a usable schema version
    bool unreadable = false;           ///< at least one backup exists and cannot be read now; it may be newer than `newest`
    QString errorCode;                 ///< why (storage code), when `unreadable`
    QVector<int> unreadableSlots;      ///< which, when `unreadable`
    bool found = false;                ///< at least one slot holds a file, whatever its state: this folder has been in use (ruling 61)
};

/// `retry` of every call: the caller's backoff; a save passes one with a PauseBudget so the backups share its 250 ms.
class ConfigBackups {
public:
    ConfigBackups(storage::DurableFiles& files, QString backupDir, EnsureDir ensureDir);

    QString dailyPath(int slot) const;
    QString keptListPath() const;
    QString preMigrationPath(int fromVersion) const;

    /// True when one of the daily slots holds a backup taken on `day` (a kept one does not count).
    bool hasDaily(const common::CivilDate& day, const storage::RetryPolicy& retry = storage::RetryPolicy());
    /// Writes today's backup into the slot chosen as described in the file comment (the slot already holding `day`, if any). When no
    /// slot can be read: that read error, nothing written.
    common::Status writeDaily(const QJsonObject& config, const common::CivilDate& day,
                              const storage::RetryPolicy& retry = storage::RetryPolicy());
    common::Status writePreMigration(const QJsonObject& originalConfig, int fromVersion, const common::CivilDate& day,
                                     const storage::RetryPolicy& retry = storage::RetryPolicy());
    /// Reads every daily slot; `newest` is limited to backups whose config schemaVersion lies in [minVersion, maxVersion].
    BackupScan scanDaily(int minVersion, int maxVersion, const storage::RetryPolicy& retry = storage::RetryPolicy());

    /// These daily slots are neither written nor counted as a backup of their day until the next call.
    void leaveAlone(const QVector<int>& dailySlots) { leftAlone_ = dailySlots; }

    /// Adds these daily slots to the kept ones (file comment), also for later runs.
    common::Status keep(const QVector<int>& dailySlots, const storage::RetryPolicy& retry = storage::RetryPolicy());

    static storage::Verdict judge(const QByteArray& bytes);
    static storage::Verdict judgeKeptList(const QByteArray& bytes);

private:
    common::Status write(const QString& path, const QJsonObject& config, const char* reason, const common::CivilDate& day,
                         const storage::RetryPolicy& retry);
    /// Errors: storage::kErrNotFound / kErrCorrupt (the slot holds nothing usable); any other code means unreadable now.
    common::Result<BackupRead> read(const QString& path, const storage::RetryPolicy& retry);
    /// The slot for a backup of `day` (see the file comment).
    common::Result<int> chooseDailySlot(const common::CivilDate& day, const storage::RetryPolicy& retry);

    /// Empty when there is no list, or a damaged one; an error when it cannot be read now.
    common::Result<QVector<int>> keptSlots(const storage::RetryPolicy& retry);
    common::Status writeKeptSlots(const QVector<int>& dailySlots, const storage::RetryPolicy& retry);

    storage::DurableFiles& files_;
    QString dir_;
    EnsureDir ensureDir_;
    QVector<int> leftAlone_;
};

}  // namespace mithnah::config
