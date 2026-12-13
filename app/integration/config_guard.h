// Watches the health of the configuration while the wall runs (config_store.h):
//   - the retry timer ConfigStore asks its owner for: without retryIfDue() a store that could not read its file waits for ever, and every
//     change is refused. One single-shot timer, armed only while a retry is pending;
//   - the restore warning (PHASE7-RULINGS-2 rulings 37 and 43). When an older backup or the built-in defaults are on the wall, the city and
//     the prayer times may be wrong and nobody would notice. The wall says so until the operator opens the settings, also after restarts:
//     the next start finds the restored file as an ordinary config, so the memory of it is the flag in session.json.
//
// While the store still waits for a locked file the warning shows but is not written down: if the mosque's own settings come back, nothing
// was lost and the warning goes by itself. A flag from an earlier restore stays in that case.
// The order on the disk (ruling 94): the flag first, then the settings that are not the mosque's own (beforeForeignSave, called by the
// store). A power cut in between leaves a warning too many, never a wall on foreign settings without one. If that write then fails, the
// flag of this run is taken back.
// "Opens the settings" means got past the PIN, not pressed F3: otherwise a passer-by could remove the warning.
#pragma once

#include <QObject>
#include <QTimer>

#include "config/config_store.h"
#include "log/logger.h"
#include "session/session_store.h"

namespace mithnah::integration {

class ConfigGuard : public QObject {
    Q_OBJECT
public:
    ConfigGuard(config::ConfigStore& config, session::SessionStore& session, log::Logger& logger, QObject* parent = nullptr);

    /// ConfigStoreOptions::beforeForeignSave; may come before start(). Does not call the config store.
    void beforeForeignSave();
    /// After ConfigStore::load() (and the legacy import). Writes the flag at once when this start was a restore: a power cut a moment later
    /// must not lose the warning. Otherwise it touches no file.
    void start();
    /// After the first paint: looks for the flag of an earlier run.
    void readSavedNotice();

    /// The warning belongs on the wall now.
    bool noticeVisible() const { return visible_; }
    /// The operator is in the settings (past the PIN).
    void settingsOpened();
    /// Milliseconds until the next retry, -1 when none is pending (tests).
    int retryTimerMs() const { return retry_.isActive() ? retry_.interval() : -1; }
    QTimer& saveAgainTimer() { return saveAgain_; }   // tests

signals:
    void noticeChanged(bool visible);

private:
    void onState();
    void armRetry();
    void remember(bool notice);
    /// The result of a write of the notice: a failed one is tried again.
    void noteSaved(const common::Status& s);
    void refresh();

    config::ConfigStore& config_;
    session::SessionStore& session_;
    log::Logger& logger_;
    QTimer retry_;
    QTimer saveAgain_;
    bool savedRead_ = false;
    bool flaggedNow_ = false; ///< beforeForeignSave() set the flag, and the result of that save has not been looked at yet
    bool looked_ = false;     ///< the operator opened the settings after these settings came on the wall
    bool waiting_ = false;    ///< at the last onState(): the store still waits for a file
    bool live_ = false;       ///< this run shows a backup or the defaults and the operator has not looked yet
    bool visible_ = false;
    int seen_ = -1;           ///< the last (health, waiting) pair acted on
    bool saveFailed_ = false; ///< logged; the notice has not reached the disk since
};

}  // namespace mithnah::integration
