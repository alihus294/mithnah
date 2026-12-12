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

namespace mithnah::shell {

class FeatureHost {
public:
    FeatureHost(const common::Clock& clock_, storage::DurableFiles& files_, log::Logger& logger_, config::ConfigStore& config_,
                security::SecretsStore& secrets_, session::SessionStore& session_, appstate::AppState& state_,
                ForwardingPaginator& paginator_, theme::ThemeController& theme_, MainWindow& window_, QString dataDir_)
        : clock(clock_), files(files_), logger(logger_), config(config_), secrets(secrets_), session(session_), state(state_),
          paginator(paginator_), theme(theme_), window(window_), dataDir(std::move(dataDir_)) {}

    const common::Clock& clock;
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

private:
    std::function<QWidget*(QWidget*)> wallFactory_;
};

/// One feature module's entry point.
using FeatureFn = void (*)(FeatureHost&);
struct FeatureEntry {
    const char* name;   ///< the module's directory name
    FeatureFn fn;
};

}  // namespace mithnah::shell
