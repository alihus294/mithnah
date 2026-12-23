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

ConfigStore::ConfigStore(storage::DurableFiles& files, const QString& dataDir, const common::Clock& osClock,
                         ConfigStoreOptions options, QObject* parent)
    : QObject(parent),
      files_(files),
      osClock_(osClock),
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

ConfigHealth ConfigStore::health() const {
    if (shown_ == Shown::Backup) return ConfigHealth::RestoredFromBackup;
    if (shown_ == Shown::Defaults) return ConfigHealth::Defaults;
    return isWritable() || state_ == LoadState::NotLoaded ? ConfigHealth::Normal : ConfigHealth::ReadOnly;
}

LoadReport ConfigStore::load() {
    retryPending_ = false;
    retryDelayMs_ = 0;
    waitedForCopiesMs_ = 0;
    lastGoodGivenUp_ = false;
    backups_.leaveAlone({});
    lastReadAtMs_ = osClock_.monotonicMs();
    storage::PauseBudget budget{kMaxSavePauseMs};
    return applyRead(readFiles(std::nullopt, within(budget)), false);
}

ConfigStore::Reading ConfigStore::readFiles(const std::optional<storage::RetryPolicy>& mainRetry, const storage::RetryPolicy& backupRetry) {
    QString mainIssue;
    storage::ReadOptions opts;
    opts.serveDegraded = true;  // ruling 4: an unreadable main shows last-good, read-only
    opts.retry = mainRetry;
    opts.mainIssue = &mainIssue;
    bool stale = false;
    opts.staleLastGood = &stale;  // ruling 75
    Reading x{files_.readDurable(configPath_, validator(), opts), Waiting::No, QString(), BackupScan(), std::nullopt};
    if (x.main) return x;
    x.backups = backups_.scanDaily(options_.migrations.minReadableVersion(), kSchemaVersion, backupRetry);
    if (stale && !x.backups.newest) {  // the marked copy is the best there is
        opts.staleLastGood = nullptr;
        common::Result<storage::DurableRead> r = files_.readDurable(configPath_, validator(), opts);
        if (r && r.value().source == storage::Copy::LastGood && !r.value().readOnly) {
            x.staleLastGood = objectOf(r.value().bytes);
        } else {
            x.main = r;  // main itself after all, a newer version's file, or no use either
            if (x.main) return x;
        }
    }
    const std::string c = x.main.error().code;
    x.errorCode = QString::fromStdString(c);
    if (mainIssue != QLatin1String(storage::kErrCorrupt) && mainIssue != QLatin1String(storage::kErrNotFound)) {
        x.waiting = Waiting::Main;
    } else if (c != storage::kErrCorrupt && c != storage::kErrNotFound && c != storage::kErrLastGoodStale) {
        x.waiting = Waiting::Copies;  // last-good exists and cannot be read
    } else if (x.backups.unreadable) {
        x.waiting = Waiting::Copies;
        x.errorCode = x.backups.errorCode;
    }
    return x;
}

void ConfigStore::scheduleRetry(bool first) {
    retryPending_ = true;
    const std::int64_t initial = std::max(1, options_.retryInitialMs);
    const std::int64_t cap = std::max<std::int64_t>(initial, options_.retryMaxMs);
    retryDelayMs_ = first ? initial : std::min(cap, retryDelayMs_ * 2);
    const std::int64_t left = options_.giveUpAfterMs - waitedForCopiesMs_;
    if (waiting_ == Waiting::Copies && left > 0) retryDelayMs_ = std::min(retryDelayMs_, left);  // decide on time, not a backoff later
}

std::int64_t ConfigStore::retryDueInMs() const {
    if (!retryPending_) return -1;
    return std::max<std::int64_t>(0, lastReadAtMs_ + retryDelayMs_ - osClock_.monotonicMs());
}

bool ConfigStore::retryIfDue() {
    if (retryDueInMs() != 0) return false;
    return retryNow();
}

bool ConfigStore::retryNow() {
    if (!retryPending_) return false;
    const std::int64_t now = osClock_.monotonicMs();
    if (state_ == LoadState::Unavailable && waiting_ == Waiting::Copies) {
        waitedForCopiesMs_ += std::max<std::int64_t>(0, std::min(now - lastReadAtMs_, retryDelayMs_));
    }
    lastReadAtMs_ = now;
    const storage::RetryPolicy noPause = storage::RetryPolicy::noWait();  // UI thread, and repeated on schedule anyway
    const Reading x = readFiles(noPause, noPause);
    const bool degraded = x.main && x.main.value().degraded;
    // In Degraded the wall shows last-good from memory, which is newer than any backup: it only waits, it never gives up.
    if (state_ != LoadState::Unavailable || x.waiting != Waiting::Copies) waitedForCopiesMs_ = 0;
    const bool giveUp = x.waiting == Waiting::Copies && state_ == LoadState::Unavailable && waitedForCopiesMs_ >= options_.giveUpAfterMs;
    waiting_ = x.waiting;
    const bool betterCopy = state_ == LoadState::Unavailable && (degraded || (shown_ == Shown::Defaults && (x.backups.newest || x.staleLastGood)));
    if ((degraded || x.waiting != Waiting::No) && !giveUp && !betterCopy) {
        scheduleRetry(false);
        qCInfo(lcConfig) << "event=config.retry result=still_unreadable next_ms=" << retryDelayMs_;
        return false;
    }
    // The files can be read, or the wait is over, or there is something better to show: go on exactly as a load would.
    const Config shown = config_;
    const LoadState stateBefore = state_;
    const ConfigHealth healthBefore = health();
    retryPending_ = false;
    retryDelayMs_ = 0;
    applyRead(x, giveUp);
    qCInfo(lcConfig) << "event=config.retry result=" << (giveUp ? "gave_up" : retryPending_ ? "better_copy" : "recovered")
                     << "state=" << static_cast<int>(state_);
    const bool done = !retryPending_;
    ConfigChange change;
    change.origin = Origin::Import;
    change.fields = diffConfigs(shown, config_);
    if (state_ != stateBefore || health() != healthBefore) emit stateChanged();
    if (!change.fields.isEmpty()) emit changed(change);
    return done;
}

bool ConfigStore::showBackup(const Reading& reading) {
    if (!reading.backups.newest && !reading.staleLastGood) return false;
    const QJsonObject raw = reading.backups.newest ? reading.backups.newest->config : *reading.staleLastGood;
    const common::Result<QJsonObject> migrated = options_.migrations.migrate(raw, static_cast<int>(*schemaVersionOf(raw)));
    if (!migrated) return false;
    const ParseOutcome p = parseConfig(migrated.value());
    config_ = p.config;
    report_.issues = p.issues;
    shown_ = Shown::Backup;
    return true;
}

LoadReport ConfigStore::applyRead(const Reading& reading, bool giveUp) {
    const common::Result<storage::DurableRead>& r = reading.main;
    report_ = LoadReport();
    config_ = defaultConfig();
    undo_.clear();
    pendingMigrationOriginal_.reset();
    dailyBackupDone_.reset();
    shown_ = Shown::Own;
    foreignUnsaved_ = false;
    waiting_ = reading.waiting;
    lastGoodIssue_ = files_.lastGoodProblem(configPath_);  // also next to a good main: the diagnostics must not need a save to see it
    if (!lastGoodIssue_.isEmpty()) qCWarning(lcConfig) << "event=config.last_good result=unreadable code=" << lastGoodIssue_;
    storage::PauseBudget budget{kMaxSavePauseMs};  // for what this load has to write (retryNow() runs it on the UI thread)
    const storage::RetryPolicy saveRetry = within(budget);

    if (!r) {
        report_.errorCode = reading.errorCode;
        if (r.error().code == storage::kErrNotFound && !reading.backups.found) {
            state_ = LoadState::FirstRun;
        } else if (reading.waiting != Waiting::No && !giveUp) {
            // Something that may hold newer settings cannot be read: show the best copy there is, write nothing. Retried with backoff
            // (retryIfDue).
            state_ = LoadState::Unavailable;
            if (!showBackup(reading)) shown_ = Shown::Defaults;
            scheduleRetry(true);
            qCWarning(lcConfig) << "event=config.load result=unavailable code=" << report_.errorCode
                                << "shown=" << (shown_ == Shown::Backup ? "backup" : "defaults");
        } else {
            lastGoodGivenUp_ = giveUp;
            backups_.leaveAlone(reading.backups.unreadableSlots);
            if (giveUp && !reading.backups.unreadableSlots.isEmpty()) {
                // Before main is written: from then on every start is an ordinary one, and its backup would go over the one of today.
                const common::Status s = backups_.keep(reading.backups.unreadableSlots, saveRetry);
                if (!s) qCWarning(lcConfig) << "event=config.backup kind=keep result=failed code=" << code(s.error());
            }
            waiting_ = Waiting::No;
            foreignUnsaved_ = true;
            if (showBackup(reading)) {
                state_ = LoadState::RestoredFromBackup;
                const common::Status s = writeMain(config_, saveRetry);
                if (!s) qCWarning(lcConfig) << "event=config.restore_save result=failed code=" << code(s.error());
                qCWarning(lcConfig) << "event=config.load result=restored_from_backup backup=" << (reading.backups.newest ? reading.backups.newest->path : QStringLiteral("stale last-good"))
                                    << "gave_up=" << giveUp;
            } else {
                state_ = LoadState::ResetToDefaults;
                shown_ = Shown::Defaults;
                const common::Status s = writeMain(config_, saveRetry);  // rulings 73 and 96: the next start is an ordinary one
                if (!s) qCWarning(lcConfig) << "event=config.reset_save result=failed code=" << code(s.error());
                qCWarning(lcConfig) << "event=config.load result=reset_to_defaults gave_up=" << giveUp;
            }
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
        shown_ = Shown::Defaults;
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
    // Skip is safe here: no write happens in a state where the files have not been read (checkWritable), so memory is the newest there is.
    const bool foreign = foreignUnsaved_;
    if (foreign && options_.beforeForeignSave) options_.beforeForeignSave();
    QString markIssue;
    const QByteArray bytes = serializeConfig(config);
    const common::Status s = files_.writeDurable(configPath_, bytes, validator(), retry,
                                                 lastGoodGivenUp_ ? storage::StuckLastGood::LeaveAndMark : storage::StuckLastGood::SkipAndMark,
                                                 &lastGoodIssue_, &markIssue);
    if (!markIssue.isEmpty()) qCWarning(lcConfig) << "event=config.last_good_mark result=failed code=" << markIssue;
    if (!lastGoodIssue_.isEmpty()) qCWarning(lcConfig) << "event=config.last_good result=stuck code=" << lastGoodIssue_;
    if (s) foreignUnsaved_ = false;
    if (foreign) foreignSaved_ = foreignSaved_ || s.ok() || mayHold(bytes);
    return s;
}

bool ConfigStore::mayHold(const QByteArray& bytes) {
    storage::ReadOptions once;
    once.retry = storage::RetryPolicy::noWait();
    QString mainIssue;
    once.mainIssue = &mainIssue;
    const common::Result<storage::DurableRead> r = files_.readDurable(configPath_, validator(), once);
    if (r && r.value().source == storage::Copy::Main) return r.value().bytes == bytes;
    return mainIssue != QLatin1String(storage::kErrNotFound) && mainIssue != QLatin1String(storage::kErrCorrupt);
}

void ConfigStore::maybeDailyBackup(const storage::RetryPolicy& retry) {
    if (config_ == defaultConfig()) return;  // nothing of the mosque's in it; after a reset it would pass for newer than the kept backups
    const common::CivilDate day = today();
    const bool onlyCopy = !lastGoodIssue_.isEmpty();  // last-good is stuck: today's backup stands in for it and follows every save
    if (!onlyCopy && dailyBackupDone_ && *dailyBackupDone_ == day) return;
    if (retry.budget && retry.budget->remainingMs <= 0) return;
    if (!onlyCopy && backups_.hasDaily(day, retry)) {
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
    const bool foreignBefore = foreignUnsaved_;
    if (mode == Mode::ForceWrite) foreignUnsaved_ = false;  // replaceAll(): nothing of the backup or the defaults is left in it
    const common::Status s = writeMain(next, within(budget));
    if (!s) foreignUnsaved_ = foreignBefore;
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
    return commit(next, origin, Mode::Normal, [this](const ConfigChange& c) { undo_.record(c.fields, osClock_.monotonicMs()); });
}

common::Result<ConfigChange> ConfigStore::replaceAll(const Config& config, Origin origin) {
    return commit(config, origin, Mode::ForceWrite, [this](const ConfigChange&) { undo_.clear(); });
}

common::Result<ConfigChange> ConfigStore::endAnnouncement(const QString& expectedText) {
    if (foreignUnsaved_ || config_.announcementText.trimmed() != expectedText.trimmed()) {
        ConfigChange nothing;
        nothing.origin = Origin::Timer;
        return nothing;
    }
    Config next = config_;
    next.features.announcementBanner = false;
    return commit(next, Origin::Timer, Mode::Normal, nullptr);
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
    for (int i = e.size() - 1; i >= 0; --i) out.append(UndoListItem{summarizeChangesAr(e[i].changes())});
    return out;
}

}  // namespace mithnah::config
