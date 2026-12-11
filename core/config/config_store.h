// ConfigStore (work order 3A): the one owner of config.json. Lives on the main thread (CONVENTIONS section 6); every change goes
// through ONE entry (commit) in this order:
//   1. edit a copy, normalise, validate STRICTLY (a broken rule refuses the whole change: kErrInvalidValue, nothing else happens);
//   2. diff with the current config; no difference -> success with an empty change: no write, no undo entry, no signal;
//   3. write durably (core/storage); failure -> kErrSaveFailed / kErrReadOnly: memory, undo stack and listeners untouched;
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
//   Unavailable           read failed (transient error past the retries, I/O error, failed migration): defaults shown, every
//                         change refused (kErrUnavailable) so the newer data on disk is never overwritten; call load() again.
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

enum class LoadState { NotLoaded, FirstRun, Loaded, RestoredFromLastGood, RestoredFromBackup, ResetToDefaults, ReadOnlyNewerSchema, Unavailable };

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

signals:
    /// Emitted once per saved change that changed something; never for no-ops or failed saves.
    void changed(const mithnah::config::ConfigChange& change);

private:
    enum class Mode { Normal, ForceWrite };
    common::Result<ConfigChange> commit(Config next, Origin origin, Mode mode,
                                        const std::function<void(const ConfigChange&)>& afterSave);
    common::Status checkWritable() const;
    common::Status writeMain(const Config& config);
    common::Status ensurePreMigrationBackup();
    void maybeDailyBackup();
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
};

}  // namespace mithnah::config
