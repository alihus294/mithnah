// The first start after the old (Electron) app: takes its settings over, then removes what it left lying around (PHASE3-ORDERS 3C, phase
// 4-6 ruling 9, PHASE7-RULINGS-1 ruling 16). The old app used the same data folder, so everything is found next to the new files:
//   prayer-config.json -> config.json       mosque-logo.png -> logo.png
//
// Import: importNow() runs right after ConfigStore::load() and before anything reads the config. (After, not before: the store's own
// "FirstRun" is the only reliable answer to "is there no newer config?", and it has written nothing at that point.) The only write that
// counts is ConfigStore::replaceAll(), one atomic save:
//   power cut before it    next start: still FirstRun, the import runs again from the untouched old file
//   power cut after it     next start: a config exists, the import never runs again
// Nor does it run while daily backups of a new config exist: those are newer than the old app's file.
// The old file locked or the save refused is not "nothing to import": it is tried again with a growing pause while this is still a first
// run (imported() then arrives late), and at the next start.
//
// Cleanup: the old PIN hash, the damaged copies and the temp files that may hold it. At every start once a new config is saved, after the
// first paint, one try per file and no pauses; what fails now is tried again at the next start. Nothing records "done": the disk says it.
//
// Cost: a normal start does one exists() before the first paint. The 2 MB city table is read only when there is something to import.
#pragma once

#include <QObject>
#include <QStringList>
#include <QTimer>

#include "config/config_store.h"
#include "log/logger.h"
#include "storage/file_ops.h"

namespace mithnah::integration {

class LegacyMigration : public QObject {
    Q_OBJECT
public:
    struct Deps {
        storage::FileOps* files = nullptr;
        config::ConfigStore* config = nullptr;
        log::Logger* logger = nullptr;
        QString dataDir;
        QString contentDir;
    };
    enum class Result {
        NotNeeded,  ///< not a first run, or there was no old app
        Imported,
        Retry,      ///< something passing is in the way; tried again by itself after scheduleRetries()
        Failed,     ///< the old file cannot be used: the operator sets the wall up anew (errorCode() says why)
    };
    static constexpr int kMaxPauseMs = 250;    ///< all waiting of importNow() together
    static constexpr int kRetryFirstMs = 2000;
    static constexpr int kRetryMaxMs = 60000;

    explicit LegacyMigration(Deps deps, QObject* parent = nullptr);

    Result importNow();
    Result result() const { return result_; }
    /// The catalogue code of Retry / Failed.
    QString errorCode() const { return errorCode_; }
    /// After Imported: the codes (legacy_import/errors.h) of what did not come over unchanged and the operator should know, most important
    /// first.
    QStringList noticeCodes() const { return notices_; }

    /// After Retry: keeps trying from the event loop. `firstMs` is for tests.
    void scheduleRetries(int firstMs = kRetryFirstMs);
    /// See "Cleanup" above. Returns false when something has to be tried again at the next start.
    bool cleanUp();

signals:
    /// A retry succeeded after the app was already running.
    void importedLate();

private:
    Result finish(Result r, const QString& code = QString());
    void copyLogo(storage::FileOps& files);

    Deps d_;
    QString legacyConfig_;
    Result result_ = Result::NotNeeded;
    QString errorCode_;
    QStringList notices_;
    QTimer retry_;
    int retryMs_ = kRetryFirstMs;
};

}  // namespace mithnah::integration
