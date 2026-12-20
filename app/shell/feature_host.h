// What a feature module (app/<dir>/, built with `mithnah_add_app_module(<dir> ... FEATURE)`) is handed when the application starts: the core
// services and the shell parts, as references. A feature never builds services, never installs its own key listener and never talks to
// the OS clock: it registers overlay factories (OverlayManager::registerFactory), global keys (KeyRouter), the wall (setWallFactory) and
// connects to AppState / ConfigStore signals. See docs/rebuild/CONVENTIONS.md section 2b.
#pragma once

#include <QString>
#include <QWidget>

#include <functional>
#include <string>
#include <vector>

#include "appstate/app_state.h"
#include "common/clock.h"
#include "config/config_store.h"
#include "log/logger.h"
#include "security/secrets_store.h"
#include "session/session_store.h"
#include "shell/forwarding_paginator.h"
#include "shell/main_window.h"
#include "storage/atomic_file.h"
#include "theme/theme_controller.h"
#include "time/time_source.h"

namespace mithnah::shell {

class FeatureHost {
public:
    FeatureHost(const common::Clock& clock_, const common::Clock& osClock_, storage::DurableFiles& files_, log::Logger& logger_, config::ConfigStore& config_,
                security::SecretsStore& secrets_, session::SessionStore& session_, appstate::AppState& state_,
                ForwardingPaginator& paginator_, theme::ThemeController& theme_, MainWindow& window_, QString dataDir_)
        : clock(clock_), osClock(osClock_), files(files_), logger(logger_), config(config_), secrets(secrets_), session(session_), state(state_),
          paginator(paginator_), theme(theme_), window(window_), dataDir(std::move(dataDir_)) {}

    const common::Clock& clock;     ///< now, as the wall shows it (shell/wall_clock.h): what anything that asks for the time takes
    const common::Clock& osClock;   ///< the raw clock of this PC: what the time source reads, and the stamps nobody reads off the wall
    storage::DurableFiles& files;
    log::Logger& logger;
    config::ConfigStore& config;
    security::SecretsStore& secrets;
    session::SessionStore& session;
    appstate::AppState& state;
    ForwardingPaginator& paginator;
    theme::ThemeController& theme;
    MainWindow& window;
    QString dataDir;

    OverlayManager& overlays() { return *window.overlays(); }
    ToastHost& toasts() { return *window.toasts(); }
    ErrorPresenter& errors() { return *window.errors(); }
    KeyRouter& keys() { return *window.keys(); }
    IdleMonitor& idle() { return *window.idle(); }

    /// The feature that draws the wall (4-2) supplies it here; the last registration wins. The factory gets the window as parent.
    void setWallFactory(std::function<QWidget*(QWidget* parent)> factory) { wallFactory_ = std::move(factory); }
    const std::function<QWidget*(QWidget*)>& wallFactory() const { return wallFactory_; }

    /// The ONE time source of the application (the wall, the phone server, the device store and the settings' time confirmation share it).
    /// The integration installs it before the wall is built; until then the wall makes its own, as it always did (null).
    void setTimeSource(time::TimeSource* source) { timeSource_ = source; }
    time::TimeSource* timeSource() const { return timeSource_; }
    /// Makes the one time source for a zone, or gives null when its rules cannot be read. Set by the integration, so that a wall that starts without
    /// zone rules and gets them later shares its source with everybody else. Empty: nobody shares, and the wall makes its own.
    void setTimeSourceMaker(std::function<time::TimeSource*(const QString& zone)> maker) { timeSourceMaker_ = std::move(maker); }
    const std::function<time::TimeSource*(const QString& zone)>& timeSourceMaker() const { return timeSourceMaker_; }
    /// How far `clock` can be trusted at this moment. Without a time source there is nothing to compare with, and the wall says that in its own way.
    time::TimeTrust timeTrust() const { return timeSource_ ? time::trustOf(timeSource_->read().warnings) : time::TimeTrust::Trusted; }
    /// The earliest instant a real clock can show; the default is a floor until the integration passes the build's commit time.
    void setBuildTime(common::UtcMs buildTime) { buildTime_ = buildTime; }
    common::UtcMs buildTime() const { return buildTime_; }

    /// A key table that help lists while the screen of the feature is closed (its keys cannot be read from a screen that does not exist).
    /// Each feature registers its own at start; `overlayId` (optional) hides the entry while that screen is open, because the open screen
    /// shows its live table. `map` is called each time help opens and may return null.
    struct HelpKeySource {
        QString title;
        std::function<const KeyMap*()> map;
        QString overlayId;
    };
    void addHelpSource(const HelpKeySource& source) { helpSources_.push_back(source); }
    const std::vector<HelpKeySource>& helpSources() const { return helpSources_; }

private:
    std::function<QWidget*(QWidget*)> wallFactory_;
    time::TimeSource* timeSource_ = nullptr;
    std::function<time::TimeSource*(const QString& zone)> timeSourceMaker_;
    common::UtcMs buildTime_{1767225600000LL};   // 2026-01-01T00:00:00Z
    std::vector<HelpKeySource> helpSources_;
};

/// One feature module's entry point.
using FeatureFn = void (*)(FeatureHost&);
struct FeatureEntry {
    const char* name;   ///< the module's directory name
    FeatureFn fn;
};

}  // namespace mithnah::shell
