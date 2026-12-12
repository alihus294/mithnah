// ConfigStore (work order 3A): the one owner of config.json. Lives on the main thread (CONVENTIONS section 6); every change goes
// through ONE entry (commit) in this order:
//   1. edit a copy, normalise, validate STRICTLY (a broken rule refuses the whole change: kErrInvalidValue, nothing else happens);
//   2. diff with the current config; no difference -> success with an empty change: no write, no undo entry, no signal;
//   3. write durably (core/storage); failure -> storage::kErrTransient (the file is locked: "busy, try again shortly"),
//      kErrSaveFailed or kErrReadOnly: memory, undo stack and listeners untouched. All pauses of one change together, backups
//      included, are at most kMaxSavePauseMs (phase 7: the save runs on the UI thread and a phone can trigger it);
//   4. only then: swap the config in memory, record undo, take today's backup if not yet taken, emit `changed` once with the diff.
// A slot connected to `changed` may call update() again: the outer change is complete when the signal fires.
//
// load() outcomes (LoadState), never an exception and never a silent reset after a transient error (old defect 9):
//   FirstRun              no config file: defaults in memory, nothing written until the first change (the legacy importer, 3C,
//                         keys on this state and calls replaceAll()).
//   Loaded                main file read (fields that broke a rule got their default and are listed in LoadReport::issues).
//   RestoredFromLastGood  main corrupt (copied aside by storage), the last-good copy was used.
//   RestoredFromBackup    main and last-good corrupt; the newest daily backup was used and saved as the main file.
//   ResetToDefaults       nothing readable anywhere: defaults (onboarding runs again); the corrupt file stays aside.
//   ReadOnlyNewerSchema   written by a newer app version: readable (known fields), every change refused (kErrReadOnly), the file
//                         is never written, migrated or backed up.
//   Degraded              phase 4-6 ruling 4: the main file exists but could not be read (transient past the retries, I/O or
//                         resource error such as Win32 8/1450/4/170/21) and an intact last-good copy exists: last-good is SHOWN
//                         (the wall keeps its prayer times) but every change is refused (kErrUnavailable) and nothing is written
//                         (no migration, no backup, no restore). retryIfDue() re-reads main with backoff; once main reads OK (or is
//                         proven missing/corrupt) the store leaves this state like a normal load(), without writing over main.
//   Unavailable           read failed with no usable copy (transient/I/O error and no intact last-good, or a failed migration):
//                         defaults shown, every change refused (kErrUnavailable) so the newer data on disk is never overwritten.
//                         A read error is retried by retryIfDue() as for Degraded; a failed migration needs load() again.
//
// Undo never restores onboardingCompleted or features.kioskLock (undo.h). Consequence: if onboarding finishes through update()
// in the same change as location/method, undoing that entry reverts location/method while onboarding stays completed.
//
// Not in this file and never in any signal: the PIN hash, device tokens (secrets.json, 3B). Undo is not PIN-gated here; the caller
// (settings screen / remote server) decides who may call undo().
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>

#include "common/clock.h"
#include "common/result.h"
#include "config/backups.h"
#include "config/diff.h"
#include "config/migrations.h"
#include "config/schema.h"
#include "config/undo.h"
#include "storage/atomic_file.h"

namespace mithnah::config {

/// The retry pauses of ONE save in total: main file, last-good, pre-migration and daily backup share it.
inline constexpr int kMaxSavePauseMs = 250;

enum class LoadState { NotLoaded, FirstRun, Loaded, RestoredFromLastGood, RestoredFromBackup, ResetToDefaults, ReadOnlyNewerSchema, Unavailable, Degraded };

struct LoadReport {
    LoadState state = LoadState::NotLoaded;
    /// Leaf keys repaired by parseConfig (see schema.h).
    QStringList issues;
    /// The storage / migration error code behind Unavailable, ResetToDefaults or a restore ("storage.corrupt", ...).
    QString errorCode;
    /// Where storage copied a corrupt main file (empty if none).
    QString corruptAside;
    /// The file's schema version when it was migrated on this load (0: no migration).
    int migratedFrom = 0;
};

struct ConfigStoreOptions {
    MigrationChain migrations = MigrationChain::production();
    /// Creates the data folder (before every save) and backups/ (before every backup). Production: QDir().mkpath.
    EnsureDir ensureDir = defaultEnsureDir();
    /// Ruling 4 backoff of retryIfDue() in Degraded / Unavailable-after-a-read-error: first retry after this many ms, x2 each
    /// failed retry, capped at retryMaxMs.
    int retryInitialMs = 2000;
    int retryMaxMs = 60000;
};

/// One entry of the undo list for the settings screen.
struct UndoListItem {
    common::UtcMs at;
    QStringList summariesAr;
};

class ConfigStore : public QObject {
    Q_OBJECT
public:
    /// `dataDir` holds config.json and backups/; it is created (options.ensureDir) before the first save. `files` and `clock` must
    /// outlive the store.
    ConfigStore(storage::DurableFiles& files, const QString& dataDir, const common::Clock& clock,
                ConfigStoreOptions options = ConfigStoreOptions(), QObject* parent = nullptr);

    LoadReport load();
    LoadState state() const { return state_; }
    const LoadReport& lastLoad() const { return report_; }
    const Config& config() const { return config_; }
    /// No config file exists yet (FirstRun until the first successful save).
    bool isFirstRun() const { return state_ == LoadState::FirstRun; }
    /// Changes are accepted in this state.
    bool isWritable() const;

    /// The one mutation entry for callers that change fields (wall settings, phone). See the file comment for the order.
    /// Success with an empty `fields` means "nothing changed".
    common::Result<ConfigChange> update(const std::function<void(Config&)>& edit, Origin origin = Origin::Wall);
    /// Replaces the whole config (legacy import on first run, config import from a backup file). Records no undo entry and clears
    /// the undo stack (older entries would mix the two configs). In FirstRun it always writes, even when equal to the defaults.
    common::Result<ConfigChange> replaceAll(const Config& config, Origin origin = Origin::Import);
    /// Restores the leaves of the newest undo entry (see undo.h). The entry is removed only when that save succeeded.
    common::Result<ConfigChange> undo();
    bool canUndo() const { return !undo_.isEmpty(); }
    /// Newest first.
    QVector<UndoListItem> undoList() const;

    QString configPath() const { return configPath_; }
    QString backupDir() const { return backupDir_; }

    /// True in Degraded, and in Unavailable caused by a read error: a re-read of the main file is pending.
    bool retryPending() const { return retryPending_; }
    /// Milliseconds until retryIfDue() will re-read (0 = due now; -1 = nothing pending). For the caller's single-shot timer: core
    /// does not own a timer here (it reads time only through the injected Clock); the app calls retryIfDue() when this elapses.
    std::int64_t retryDueInMs() const;
    /// Re-reads the main file when a retry is pending and due (clock rollback counts as due). Returns true when the store left
    /// Degraded/Unavailable. A failed retry changes nothing shown and doubles the wait. One try, no pause (UI thread).
    bool retryIfDue();
    /// The same, ignoring the backoff (the "try again" button of an error panel).
    bool retryNow();

signals:
    /// Emitted once per saved change that changed something; never for no-ops or failed saves. Also emitted (origin Import) when a
    /// retry leaves Degraded/Unavailable and the config read from the main file differs from the one shown.
    void changed(const mithnah::config::ConfigChange& change);
    /// The load state changed outside load() (a retry recovered, or Unavailable became Degraded because last-good became readable).
    void stateChanged();

private:
    enum class Mode { Normal, ForceWrite };
    /// The body of load() for one storage read result.
    LoadReport applyRead(const common::Result<storage::DurableRead>& r);
    void scheduleRetry(bool first);
    common::Result<ConfigChange> commit(Config next, Origin origin, Mode mode,
                                        const std::function<void(const ConfigChange&)>& afterSave);
    common::Status checkWritable() const;
    common::Status writeMain(const Config& config, const storage::RetryPolicy& retry);
    common::Status ensurePreMigrationBackup(const storage::RetryPolicy& retry);
    /// Skipped when the save's pause budget is used up (something is locking files): the next save tries again.
    void maybeDailyBackup(const storage::RetryPolicy& retry);
    storage::Validator validator() const;
    common::CivilDate today() const { return clock_.osWallFields().date; }

    storage::DurableFiles& files_;
    const common::Clock& clock_;
    ConfigStoreOptions options_;
    QString dataDir_;
    QString configPath_;
    QString backupDir_;
    ConfigBackups backups_;
    Config config_;
    LoadState state_ = LoadState::NotLoaded;
    LoadReport report_;
    UndoStack undo_;
    /// The original object of a file migrated on load whose pre-migration backup is not yet durable: every write tries it first.
    std::optional<QJsonObject> pendingMigrationOriginal_;
    int pendingMigrationFrom_ = 0;
    std::optional<common::CivilDate> dailyBackupDone_;
    bool retryPending_ = false;
    std::int64_t retryDelayMs_ = 0;
    std::int64_t lastReadAtMs_ = 0;
};

}  // namespace mithnah::config
