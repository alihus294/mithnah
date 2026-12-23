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
//   FirstRun              no config file, no last-good and no daily backup: defaults in memory, nothing written until the first change
//                         (the legacy importer, 3C, keys on this state and calls replaceAll()). With any daily backup in the folder it
//                         is a loss, not a first run (phase 7 ruling 61): RestoredFromBackup, or the states below when none is usable.
//                         Whoever wants to start over deletes the whole folder.
//   Loaded                main file read (fields that broke a rule got their default and are listed in LoadReport::issues).
//   RestoredFromLastGood  main corrupt (copied aside by storage), the last-good copy was used.
//   RestoredFromBackup    main and last-good corrupt or missing (or given up on, see below); the newest daily backup was used and saved
//                         as the main file.
//                         Also a last-good marked stale when no daily backup is usable (see "A stuck last-good").
//   ResetToDefaults       nothing usable is left of main, last-good and the daily backups: defaults, saved as the main file at once
//                         (ruling 96; onboarding runs again). What support could still use is kept: the damaged main and last-good are
//                         copied aside first (config.json.corrupt-N; without a copy of main nothing is written), damaged backups stay
//                         in their slots until a new backup takes the slot, and are then copied aside as well.
//   ReadOnlyNewerSchema   written by a newer app version: readable (known fields), every change refused (kErrReadOnly), the file
//                         is never written, migrated or backed up.
//   Degraded              phase 4-6 ruling 4: the main file exists but could not be read (transient past the retries, I/O or
//                         resource error such as Win32 8/1450/4/170/21) and an intact last-good copy exists: last-good is SHOWN
//                         (the wall keeps its prayer times) but every change is refused (kErrUnavailable) and nothing is written
//                         (no migration, no backup, no restore). retryIfDue() re-reads main with backoff; once main reads OK (or is
//                         proven missing/corrupt) the store leaves this state like a normal load(), without writing over main.
//   Unavailable           read failed with no usable copy (transient/I/O error and no intact last-good, or a failed migration):
//                         every change refused (kErrUnavailable) so the newer data on disk is never overwritten. The newest readable
//                         daily backup is shown, defaults when there is none (always after a failed migration). A read error is
//                         retried by retryIfDue() as for Degraded; a failed migration needs load() again.
//
// Giving up on unreadable copies (phase 7 rulings 13 and 30/N2). Main is missing or corrupt, and last-good or a daily backup exists but
// cannot be read: that file may hold the newest settings, so the store waits in Unavailable. After giveUpAfterMs of failed retries:
//   a daily backup is readable       RestoredFromBackup: saved as the main file, changes are accepted again;
//   none is (none exists, or ruling 45: all that exist are unreadable)
//                                    ResetToDefaults: the defaults are saved as the main file (ruling 73) and changes are accepted, so
//                                    that the operator can set the wall up again. The next start is an ordinary one; files that can be
//                                    read again by then are no longer restored by themselves.
// The unreadable last-good is not touched, then or by later saves of this run, while it cannot be read; the unreadable daily backups not
// at all in this run, and later runs keep the newest of them out of the rotation (backups.h). A main file that exists but cannot be read is never given up on: it is never replaced (ruling 4), and the best copy
// stays on the wall, read-only.
//
// A stuck last-good (ruling 60). When main can be written, a save succeeds. A last-good that cannot be read or replaced is passed over,
// logged (event=config.last_good) and reported by lastGoodIssue(); every later save tries it again; health() stays Normal, for what is on
// screen is what was saved. What protects the settings meanwhile:
//   - main is still replaced atomically: a power cut during a save leaves the old or the new file, complete;
//   - today's daily backup is written again after EVERY save (normally once a day), so a main damaged later loses no saved change when
//     last-good cannot be read;
//   - last-good is marked stale on the disk (ruling 75, atomic_file.h). When main is damaged later, a marked last-good is skipped without any
//     wait: RestoredFromBackup. Only when no daily backup is usable the marked copy is shown after all, also as RestoredFromBackup: old
//     settings with the warning are better than the defaults. A mark that cannot be written is logged (event=config.last_good_mark).
//
// health() is the question the wall asks: are these the mosque's own settings? (ruling 37)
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

/// What config() is worth, in one word, for the warning on the wall (ruling 37).
enum class ConfigHealth {
    Normal,              ///< the mosque's own settings, changes accepted (also: first run, and last-good after a damaged main file)
    RestoredFromBackup,  ///< an older daily backup is shown; while isWritable() is false the store still waits for the newer file
    Defaults,            ///< the settings could not be recovered and the built-in defaults are shown: wrong city, wrong times
    ReadOnly,            ///< the mosque's own settings, but no change can be saved (Degraded, ReadOnlyNewerSchema)
};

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
    /// Ruling 13: failed retries for this long end the wait for an unreadable last-good or daily backup (see the file comment).
    int giveUpAfterMs = 60000;
    /// Ruling 94. Called right before the main file is replaced with settings that are not the mosque's own newest ones: a daily backup, a
    /// last-good marked stale, or the defaults after a loss (RestoredFromBackup, ResetToDefaults), whether load(), a retry or a later
    /// update() or undo() writes them. Called again before every such write until one has succeeded; never for a first run, the mosque's own
    /// settings, or replaceAll(). Nothing of that write is on the disk yet (the data folder exists), so a warning saved here cannot be lost to a
    /// power cut. Must not call the store; runs on its thread. foreignSaved() tells afterwards whether it was needed.
    std::function<void()> beforeForeignSave;
};

/// One entry of the undo list for the settings screen.
struct UndoListItem {
    QStringList summariesAr;
};

class ConfigStore : public QObject {
    Q_OBJECT
public:
    /// `dataDir` holds config.json and backups/; it is created (options.ensureDir) before the first save. `files` and `osClock` must
    /// outlive the store.
    ConfigStore(storage::DurableFiles& files, const QString& dataDir, const common::Clock& osClock,
                ConfigStoreOptions options = ConfigStoreOptions(), QObject* parent = nullptr);

    LoadReport load();
    LoadState state() const { return state_; }
    /// Follows every retry (stateChanged). It describes this run's load and does not change with a later save; the next start finds a
    /// saved restore as an ordinary main file and reports Normal.
    ConfigHealth health() const;
    /// In this run the main file was replaced as described at ConfigStoreOptions::beforeForeignSave. Also true when such a write failed but
    /// may have reached the disk; false after a failure only when the old main is proven to be still there (or still missing).
    bool foreignSaved() const { return foreignSaved_; }
    const LoadReport& lastLoad() const { return report_; }
    const Config& config() const { return config_; }
    /// No config file exists yet (FirstRun until the first successful save).
    bool isFirstRun() const { return state_ == LoadState::FirstRun; }
    /// Changes are accepted in this state.
    bool isWritable() const;
    /// Why the second copy of the settings (config.json.last-good) is not up to date (a storage error code), for the diagnostics screen;
    /// empty when all is well. Set by load() and retries (it cannot be read, or is marked stale) and by every save (it cannot be read or replaced).
    QString lastGoodIssue() const { return lastGoodIssue_; }

    /// The one mutation entry for callers that change fields (wall settings, phone). See the file comment for the order.
    /// Success with an empty `fields` means "nothing changed".
    common::Result<ConfigChange> update(const std::function<void(Config&)>& edit, Origin origin = Origin::Wall);
    /// Replaces the whole config (legacy import on first run, config import from a backup file). Records no undo entry and clears
    /// the undo stack (older entries would mix the two configs). In FirstRun it always writes, even when equal to the defaults.
    common::Result<ConfigChange> replaceAll(const Config& config, Origin origin = Origin::Import);
    /// The time of the announcement `expectedText` is over (its auto-hide): features.announcementBanner goes off and is saved, so that a restart does not
    /// bring the notice back and every screen says what the wall shows; the text stays. Origin Timer. No undo entry: it is nobody's edit, and an undo
    /// would bring the notice back. Nothing happens (success, empty `fields`) when the text is another one by now, when it is off already, or while
    /// restored settings are shown that the disk does not hold yet: a timer must not be what saves those. Otherwise it fails as update() does.
    common::Result<ConfigChange> endAnnouncement(const QString& expectedText);
    /// Restores the leaves of the newest undo entry (see undo.h). The entry is removed only when that save succeeded.
    common::Result<ConfigChange> undo();
    bool canUndo() const { return !undo_.isEmpty(); }
    /// Newest first.
    QVector<UndoListItem> undoList() const;

    QString configPath() const { return configPath_; }
    QString backupDir() const { return backupDir_; }

    /// True in Degraded, and in Unavailable caused by a read error: a re-read of the files is pending.
    bool retryPending() const { return retryPending_; }
    /// Milliseconds until retryIfDue() will re-read (0 = due now; -1 = nothing pending). For the caller's single-shot timer: core
    /// does not own a timer here (it reads time only through the injected Clock); the app calls retryIfDue() when this elapses.
    std::int64_t retryDueInMs() const;
    /// Re-reads the files when a retry is pending and due. Returns true when the store left
    /// Degraded/Unavailable. A failed retry doubles the wait and changes nothing shown, unless a copy became readable that is better than
    /// the defaults. Reads: one try, no pause (UI thread). This call is also what gives up after giveUpAfterMs: without it the store
    /// waits for ever.
    ///
    /// Call it from a SINGLE-SHOT timer armed with retryDueInMs(), armed again after every call: do not poll. The wait is real time
    /// (Clock::monotonicMs()): setting the PC's clock neither shortens nor stretches it. A call that comes late counts as the one delay that
    /// was scheduled, so a PC that slept does not give up on files it had no chance to read.
    bool retryIfDue();
    /// The same, ignoring the backoff (the "try again" button of an error panel).
    bool retryNow();

signals:
    /// Emitted once per saved change that changed something; never for no-ops or failed saves. Also emitted (origin Import) when a
    /// retry replaced the config shown by a different one.
    void changed(const mithnah::config::ConfigChange& change);
    /// state() or health() changed outside load() (a retry recovered, gave up, or found a better copy to show).
    void stateChanged();

private:
    enum class Mode { Normal, ForceWrite };
    /// What cannot be read yet, when nothing may be decided: the main file, or (main missing or corrupt) last-good or a daily backup.
    enum class Waiting { No, Main, Copies };
    enum class Shown { Own, Backup, Defaults };
    struct Reading {
        common::Result<storage::DurableRead> main;  ///< readDurable of config.json
        Waiting waiting = Waiting::No;
        QString errorCode;   ///< when `main` failed: why
        BackupScan backups;  ///< when `main` failed
        std::optional<QJsonObject> staleLastGood;  ///< a last-good marked stale, when there is no usable backup
    };
    /// `mainRetry` empty: the retries of `files_`.
    Reading readFiles(const std::optional<storage::RetryPolicy>& mainRetry, const storage::RetryPolicy& backupRetry);
    /// The body of load() for one reading. `giveUp`: do not wait for the copies that cannot be read.
    LoadReport applyRead(const Reading& reading, bool giveUp);
    /// Puts the newest backup, else the stale last-good, into config_ (migrated in memory). False when there is neither.
    bool showBackup(const Reading& reading);
    void scheduleRetry(bool first);
    common::Result<ConfigChange> commit(Config next, Origin origin, Mode mode,
                                        const std::function<void(const ConfigChange&)>& afterSave);
    common::Status checkWritable() const;
    common::Status writeMain(const Config& config, const storage::RetryPolicy& retry);
    /// After a failed write: main holds `bytes`, or cannot be read to tell.
    bool mayHold(const QByteArray& bytes);
    common::Status ensurePreMigrationBackup(const storage::RetryPolicy& retry);
    /// Once a day, never the bare defaults; while last-good is stuck after every save (file comment). Skipped when the save's pause budget is used up (something is
    /// locking files): the next save tries again.
    void maybeDailyBackup(const storage::RetryPolicy& retry);
    storage::Validator validator() const;
    common::CivilDate today() const { return osClock_.osWallFields().date; }

    storage::DurableFiles& files_;
    const common::Clock& osClock_;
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
    std::int64_t lastReadAtMs_ = 0;  ///< Clock::monotonicMs()
    Shown shown_ = Shown::Own;
    bool foreignUnsaved_ = false;  ///< config_ derives from a backup or the defaults after a loss, and main does not hold it yet
    bool foreignSaved_ = false;
    Waiting waiting_ = Waiting::No;
    std::int64_t waitedForCopiesMs_ = 0;
    /// This run gave up on an unreadable last-good: saves leave it alone.
    bool lastGoodGivenUp_ = false;
    QString lastGoodIssue_;
};

}  // namespace mithnah::config
