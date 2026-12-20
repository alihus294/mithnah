// Drives the wall's content: computes a WallState at the injected clock's instant and arms ONE single-shot timer for the next instant at
// which anything shown can change (the next second of a countdown under an hour, the next minute, the prayer instant, maghrib, the next
// of several events); never a polling interval. It also keeps what other parts of the app need from the same computation: the theme's
// automatic occasion and the tracker's prayer schedule (AppState::setPrayerSchedule).
//
// Services it does not own: the config store, theme, AppState and (optionally) a shared time source. Without a shared time source it
// builds its own from the config's zone (bundled TZif) and an in-memory last-seen store, and without a loadable zone it falls back to
// the OS clock's own fields (no time warnings then). Phase 7 hands it the one TimeSource the remote server and the settings also use.
#pragma once

#include <QObject>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>

#include "appstate/app_state.h"
#include "common/clock.h"
#include "config/config_store.h"
#include "hijri/hijri_calendar.h"
#include "theme/theme_controller.h"
#include "time/time_source.h"
#include "wall/wall_data.h"
#include "wall/wall_model.h"

namespace mithnah::wall {

struct WallControllerOptions {
    const common::Clock* osClock = nullptr;   ///< required: the raw clock, the input of the time source it may have to make
    config::ConfigStore* config = nullptr;    ///< required
    WallData data;
    theme::ThemeController* theme = nullptr;
    appstate::AppState* state = nullptr;
    time::TimeSource* timeSource = nullptr;   ///< shared; null: `makeTimeSource` is asked
    /// Gives the shared source for a zone once its rules can be read, or null (asked again at the next change of the settings); the wall then says that it
    /// has none. Empty: the controller makes its own, for a wall nobody shares a time with.
    std::function<time::TimeSource*(const QString& zone)> makeTimeSource;
    /// The earliest instant a real clock can show (a PC older than this has a dead CMOS battery). A floor until build metadata exists;
    /// Phase 7 passes the build time.
    common::UtcMs buildTime = common::UtcMs{1767225600000LL};   // 2026-01-01T00:00:00Z
};

class WallController : public QObject {
    Q_OBJECT
public:
    explicit WallController(WallControllerOptions options, QObject* parent = nullptr);

    /// First computation and the first timer. Call once, after the connections to `changed` exist.
    void start();
    /// Recomputes at the clock's instant and re-arms the timer. The timer calls this; tests call it after moving a fake clock.
    void tick();

    const WallState& state() const { return last_.state; }
    const WallComputation& computation() const { return last_; }
    const WallContext& context() const { return ctx_; }
    /// The armed timer's delay in ms, or -1 when none is armed.
    qint64 armedDelayMs() const { return timer_.isActive() ? timer_.interval() : -1; }
    /// Number of tick() calls, for tests that count wake-ups.
    int tickCount() const { return ticks_; }
    const WallData& data() const { return data_; }
    /// The warning row "the settings were restored from a backup or the defaults": on or off at once (a tick when it changed). Off by default;
    /// whoever knows about the restore (the integration) calls this, the wall only paints it.
    void setRestoreWarning(bool on);
    bool restoreWarning() const { return ctx_.restoreWarning; }
    /// Ruling 110: the last backup restore did not finish. Shown in the same row as the restore warning, with its own text (strings::restoreIncomplete());
    /// when both are on only this one shows: it is the one with something to do, and until the restore is run again "older backup" means nothing.
    void setRestoreIncomplete(bool on);
    bool restoreIncomplete() const { return ctx_.restoreIncomplete; }
    /// UX-B6 (ruling 817): the security file cannot be read and the quiet re-reads did not mend it: the shared notice row says so (strings::securityFile()), second
    /// in its order, until the store reads again. The integration decides when; the wall only paints it.
    void setSecurityFile(bool on);
    bool securityFile() const { return ctx_.securityFile; }
    /// D8: what the wall says about the last update, in the shared notice row (below both restore warnings). The integration sets it from the update ledger;
    /// the wall only paints it. State::updateNote is what is shown: None while the time or the prayer times are in doubt, whatever is set here.
    void setUpdateNote(UpdateNote note);
    UpdateNote updateNote() const { return ctx_.updateNote; }

signals:
    /// Something shown changed: the field groups (wall_state.h). The first tick reports every group.
    void changed(unsigned groups);
    /// The config changed (the widget re-reads the logo file, for one).
    void configApplied();

private:
    void onConfig();
    void rebuildCalendar();
    void applyZone();
    Moment moment();

    WallControllerOptions options_;
    WallData data_;
    WallContext ctx_;
    const common::Clock& osClock_;
    time::MemoryTimeStore store_;
    std::unique_ptr<time::TimeSource> ownTime_;
    time::TimeSource* time_ = nullptr;
    std::optional<hijri::HijriCalendar> calendar_;
    QString calendarKey_;
    QString zoneName_;
    QTimer timer_;
    WallComputation last_;
    bool started_ = false;
    int ticks_ = 0;
};

}  // namespace mithnah::wall
