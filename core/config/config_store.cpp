#include "config/config_store.h"

#include <QJsonDocument>
#include <QLoggingCategory>
#include <QThread>

#include <algorithm>
#include <string>

namespace mithnah::config {

namespace {

Q_LOGGING_CATEGORY(lcConfig, "mithnah.config")

QString code(const common::Error& e) { return QString::fromStdString(e.code); }

/// The default backoff, drawing on one save's budget.
storage::RetryPolicy within(storage::PauseBudget& budget) {
    storage::RetryPolicy p;
    p.budget = &budget;
    return p;
}

QJsonObject objectOf(const QByteArray& bytes) { return QJsonDocument::fromJson(bytes).object(); }

}  // namespace

ConfigStore::ConfigStore(storage::DurableFiles& files, const QString& dataDir, const common::Clock& clock,
                         ConfigStoreOptions options, QObject* parent)
    : QObject(parent),
      files_(files),
      clock_(clock),
      options_(std::move(options)),
      dataDir_(dataDir),
      configPath_(dataDir + QStringLiteral("/config.json")),
      backupDir_(dataDir + QStringLiteral("/backups")),
      backups_(files, backupDir_, options_.ensureDir),
      config_(defaultConfig()) {
    qRegisterMetaType<mithnah::config::ConfigChange>("mithnah::config::ConfigChange");
}

storage::Validator ConfigStore::validator() const {
    const int minVersion = options_.migrations.minReadableVersion();
    return [minVersion](const QByteArray& b) { return judgeConfigBytes(b, minVersion); };
}

bool ConfigStore::isWritable() const { return checkWritable().ok(); }

common::Status ConfigStore::checkWritable() const {
    switch (state_) {
        case LoadState::NotLoaded:
            return common::Status::failure(kErrNotLoaded, "load() has not run");
        case LoadState::ReadOnlyNewerSchema:
            return common::Status::failure(kErrReadOnly, "config.json was written by a newer version");
        case LoadState::Unavailable:
        case LoadState::Degraded:
            return common::Status::failure(kErrUnavailable, "config.json could not be read: " + report_.errorCode.toStdString());
        default:
            return common::Status();
    }
}

LoadReport ConfigStore::load() {
    retryPending_ = false;
    retryDelayMs_ = 0;
    storage::ReadOptions opts;
    opts.serveDegraded = true;  // ruling 4: an unreadable main shows last-good, read-only
    lastReadAtMs_ = clock_.nowUtc().ms;
    return applyRead(files_.readDurable(configPath_, validator(), opts));
}

void ConfigStore::scheduleRetry(bool first) {
    retryPending_ = true;
    const std::int64_t initial = std::max(1, options_.retryInitialMs);
    const std::int64_t cap = std::max<std::int64_t>(initial, options_.retryMaxMs);
    retryDelayMs_ = first ? initial : std::min(cap, retryDelayMs_ * 2);
}

std::int64_t ConfigStore::retryDueInMs() const {
    if (!retryPending_) return -1;
    const std::int64_t now = clock_.nowUtc().ms;
    if (now < lastReadAtMs_) return 0;  // the clock went back: do not wait for it to catch up
    return std::max<std::int64_t>(0, lastReadAtMs_ + retryDelayMs_ - now);
}

bool ConfigStore::retryIfDue() {
    if (retryDueInMs() != 0) return false;
    return retryNow();
}

bool ConfigStore::retryNow() {
    if (!retryPending_) return false;
    storage::ReadOptions opts;
    opts.serveDegraded = true;
    opts.retry = storage::RetryPolicy::noWait();  // UI thread, and repeated on schedule anyway: no pause here
    lastReadAtMs_ = clock_.nowUtc().ms;
    const common::Result<storage::DurableRead> r = files_.readDurable(configPath_, validator(), opts);
    const bool stillUnreadable = r ? r.value().degraded
                                   : (r.error().code != storage::kErrNotFound && r.error().code != storage::kErrCorrupt);
    if (stillUnreadable) {
        if (r && state_ == LoadState::Unavailable) {
            // Last-good became readable while main still is not: show it (still read-only).
            const LoadState before = state_;
            applyRead(r);
            if (state_ != before) emit stateChanged();
        } else {
            scheduleRetry(false);
            qCInfo(lcConfig) << "event=config.retry result=still_unreadable next_ms=" << retryDelayMs_;
        }
        return false;
    }
    // Main read OK, or proven missing/corrupt: leave the degraded mode exactly as a normal load would.
    const Config shown = config_;
    retryPending_ = false;
    retryDelayMs_ = 0;
    applyRead(r);
    qCInfo(lcConfig) << "event=config.retry result=recovered state=" << static_cast<int>(state_);
    emit stateChanged();
    ConfigChange change;
    change.origin = Origin::Import;
    change.fields = diffConfigs(shown, config_);
    if (!change.fields.isEmpty()) emit changed(change);
    return true;
}

LoadReport ConfigStore::applyRead(const common::Result<storage::DurableRead>& r) {
    report_ = LoadReport();
    config_ = defaultConfig();
    undo_.clear();
    pendingMigrationOriginal_.reset();
    dailyBackupDone_.reset();
    const int minVersion = options_.migrations.minReadableVersion();
    storage::PauseBudget budget{kMaxSavePauseMs};  // for what this load has to write (retryNow() runs it on the UI thread)
    const storage::RetryPolicy saveRetry = within(budget);

    if (!r) {
        const std::string& c = r.error().code;
        report_.errorCode = QString::fromStdString(c);
        if (c == storage::kErrNotFound) {
            state_ = LoadState::FirstRun;
        } else if (c == storage::kErrCorrupt) {
            const auto b = backups_.newestDaily(minVersion, kSchemaVersion);
            common::Result<QJsonObject> migrated =
                b ? options_.migrations.migrate(b->config, static_cast<int>(*schemaVersionOf(b->config)))
                  : common::Result<QJsonObject>(common::Error{kErrMigration, "no backup"});
            if (b && migrated) {
                ParseOutcome p = parseConfig(migrated.value());
                config_ = p.config;
                report_.issues = p.issues;
                state_ = LoadState::RestoredFromBackup;
                const common::Status s = writeMain(config_, saveRetry);
                if (!s) qCWarning(lcConfig) << "event=config.restore_save result=failed code=" << code(s.error());
                qCWarning(lcConfig) << "event=config.load result=restored_from_backup backup=" << b->path;
            } else {
                state_ = LoadState::ResetToDefaults;
                qCWarning(lcConfig) << "event=config.load result=reset_to_defaults";
            }
        } else {
            // Transient past the retries, I/O or resource error, and no intact last-good: nothing to show but defaults, nothing
            // may be written. Retried with backoff (retryIfDue).
            state_ = LoadState::Unavailable;
            scheduleRetry(true);
            qCWarning(lcConfig) << "event=config.load result=unavailable code=" << report_.errorCode;
        }
        report_.state = state_;
        if (state_ == LoadState::RestoredFromBackup) maybeDailyBackup(saveRetry);
        return report_;
    }

    if (r.value().degraded) {
        // Ruling 4: main exists but could not be read. Show last-good (migrated in memory only if it is older); write nothing:
        // no migration, no pre-migration or daily backup, no restore. Every change is refused until main reads again.
        const storage::DurableRead& read = r.value();
        report_.errorCode = read.mainIssue;
        const QJsonObject raw = objectOf(read.bytes);
        QJsonObject shown = raw;
        if (!read.readOnly) {
            common::Result<QJsonObject> migrated = options_.migrations.migrate(raw, static_cast<int>(*schemaVersionOf(raw)));
            if (migrated) shown = migrated.value();
        }
        ParseOutcome p = parseConfig(shown);
        config_ = p.config;
        report_.issues = p.issues;
        state_ = LoadState::Degraded;
        report_.state = state_;
        scheduleRetry(true);
        qCWarning(lcConfig) << "event=config.load result=degraded code=" << report_.errorCode;
        return report_;
    }

    const storage::DurableRead& read = r.value();
    report_.corruptAside = read.corruptAside;
    if (!read.mainIssue.isEmpty()) report_.errorCode = read.mainIssue;
    const QJsonObject raw = objectOf(read.bytes);

    if (read.readOnly) {
        // Show what this version understands; never write, migrate or back up.
        ParseOutcome p = parseConfig(raw);
        config_ = p.config;
        report_.issues = p.issues;
        state_ = LoadState::ReadOnlyNewerSchema;
        report_.state = state_;
        qCWarning(lcConfig) << "event=config.load result=read_only_newer_schema";
        return report_;
    }

    const int version = static_cast<int>(*schemaVersionOf(raw));  // the validator guaranteed a whole number in range
    common::Result<QJsonObject> migrated = options_.migrations.migrate(raw, version);
    if (!migrated) {
        state_ = LoadState::Unavailable;
        report_.errorCode = code(migrated.error());
        report_.state = state_;
        qCWarning(lcConfig) << "event=config.load result=migration_failed from=" << version;
        return report_;
    }
    ParseOutcome p = parseConfig(migrated.value());
    config_ = p.config;
    report_.issues = p.issues;
    state_ = read.source == storage::Copy::LastGood ? LoadState::RestoredFromLastGood : LoadState::Loaded;
    report_.state = state_;

    if (version < kSchemaVersion) {
        report_.migratedFrom = version;
        pendingMigrationOriginal_ = raw;
        pendingMigrationFrom_ = version;
        const common::Status s = writeMain(config_, saveRetry);  // takes the pre-migration backup first
        qCInfo(lcConfig) << "event=config.migrate from=" << version << "to=" << kSchemaVersion
                         << "result=" << (s ? "ok" : code(s.error()));
    }
    if (!report_.issues.isEmpty()) qCWarning(lcConfig) << "event=config.load repaired=" << report_.issues.join(QLatin1Char(','));
    maybeDailyBackup(saveRetry);
    return report_;
}

common::Status ConfigStore::ensurePreMigrationBackup(const storage::RetryPolicy& retry) {
    if (!pendingMigrationOriginal_) return common::Status();
    const common::Status s = backups_.writePreMigration(*pendingMigrationOriginal_, pendingMigrationFrom_, today(), retry);
    if (!s) return s;
    pendingMigrationOriginal_.reset();
    return common::Status();
}

common::Status ConfigStore::writeMain(const Config& config, const storage::RetryPolicy& retry) {
    // A fresh install has no data folder yet; storage needs the directory to exist.
    if (options_.ensureDir && !options_.ensureDir(dataDir_)) {
        return common::Status::failure(storage::kErrIo, "cannot create data directory " + dataDir_.toStdString());
    }
    // The pre-migration backup must be durable before the migrated file replaces the old one.
    const common::Status b = ensurePreMigrationBackup(retry);
    if (!b) return b;
    return files_.writeDurable(configPath_, serializeConfig(config), validator(), retry);
}

void ConfigStore::maybeDailyBackup(const storage::RetryPolicy& retry) {
    const common::CivilDate day = today();
    if (dailyBackupDone_ && *dailyBackupDone_ == day) return;
    if (retry.budget && retry.budget->remainingMs <= 0) return;
    if (backups_.hasDaily(day, retry)) {
        dailyBackupDone_ = day;
        return;
    }
    const common::Status s = backups_.writeDaily(configToJson(config_), day, retry);
    if (s) dailyBackupDone_ = day;
    else qCWarning(lcConfig) << "event=config.backup kind=daily result=failed code=" << code(s.error());
}

common::Result<ConfigChange> ConfigStore::commit(Config next, Origin origin, Mode mode,
                                                 const std::function<void(const ConfigChange&)>& afterSave) {
    if (QThread::currentThread() != thread()) {
        return common::Error{kErrWrongThread, "config changes run on the store's thread only"};
    }
    const common::Status w = checkWritable();
    if (!w) return w.error();

    normalizeConfig(next);
    const QStringList bad = validateConfig(next);
    if (!bad.isEmpty()) return common::Error{kErrInvalidValue, "invalid: " + bad.join(QLatin1Char(',')).toStdString()};

    ConfigChange change;
    change.origin = origin;
    change.fields = diffConfigs(config_, next);
    const bool mustWrite = mode == Mode::ForceWrite && state_ == LoadState::FirstRun;
    if (change.fields.isEmpty() && !mustWrite) {
        if (afterSave) afterSave(change);
        return change;
    }

    storage::PauseBudget budget{kMaxSavePauseMs};
    const common::Status s = writeMain(next, within(budget));
    if (!s) {
        qCWarning(lcConfig) << "event=config.write result=failed code=" << code(s.error());
        if (s.error().code == storage::kErrReadOnly) return common::Error{kErrReadOnly, s.error().message};
        // A lock passes by itself (antivirus, a backup program): its own code, so the wall and the phone say "busy", not "fault".
        if (s.error().code == storage::kErrTransient) return s.error();
        return common::Error{kErrSaveFailed, s.error().code + ": " + s.error().message};
    }

    config_ = next;
    if (state_ == LoadState::FirstRun) state_ = LoadState::Loaded;
    if (afterSave) afterSave(change);
    maybeDailyBackup(within(budget));
    qCInfo(lcConfig) << "event=config.write result=ok fields=" << change.fields.size();
    if (!change.fields.isEmpty()) emit changed(change);
    return change;
}

common::Result<ConfigChange> ConfigStore::update(const std::function<void(Config&)>& edit, Origin origin) {
    Config next = config_;
    if (edit) edit(next);
    return commit(next, origin, Mode::Normal, [this](const ConfigChange& c) { undo_.record(c.fields, clock_.nowUtc()); });
}

common::Result<ConfigChange> ConfigStore::replaceAll(const Config& config, Origin origin) {
    return commit(config, origin, Mode::ForceWrite, [this](const ConfigChange&) { undo_.clear(); });
}

common::Result<ConfigChange> ConfigStore::undo() {
    if (undo_.isEmpty()) return common::Error{kErrNothingToUndo, "undo stack is empty"};
    const std::optional<Config> next = withLeaves(config_, undo_.top().before);
    if (!next) {
        // Not reachable for entries this store recorded (their before-values were a valid config); never retried forever.
        undo_.pop();
        return common::Error{kErrInvalidValue, "undo entry no longer applies"};
    }
    return commit(*next, Origin::Undo, Mode::Normal, [this](const ConfigChange&) { undo_.pop(); });
}

QVector<UndoListItem> ConfigStore::undoList() const {
    QVector<UndoListItem> out;
    const QVector<UndoEntry>& e = undo_.entries();
    for (int i = e.size() - 1; i >= 0; --i) out.append(UndoListItem{e[i].at, summarizeChangesAr(e[i].changes())});
    return out;
}

}  // namespace mithnah::config
