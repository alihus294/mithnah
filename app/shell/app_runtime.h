// The composition of the application, below main(): builds the services in the order the design requires and wires them together, then
// hands the shell to the feature modules. main.cpp only parses the command line, creates the QApplication and calls AppRuntime; tests
// build the same runtime with in-memory files, a fake clock and an offscreen platform.
//
// Order (phase 4-6 ruling 2, only what the first frame needs comes first):
//   files -> logger (lazy: a clean start writes nothing) -> config -> secrets -> session -> onConfigLoaded -> AppState -> theme (from
//   config) -> UI font -> window (+ shell) -> features -> onFeaturesReady -> wall -> show   ...first frame...   -> reading font
// A store that cannot be read does not stop the app: the wall starts with defaults, the PIN gate fails closed, and a friendly toast
// (core/errors catalogue) tells the caretaker.
#pragma once

#include <QObject>
#include <QString>

#include <functional>
#include <memory>
#include <vector>

#include "appstate/app_state.h"
#include "common/clock.h"
#include "config/config_store.h"
#include "log/logger.h"
#include "security/random_source.h"
#include "security/secrets_store.h"
#include "session/session_store.h"
#include "shell/feature_host.h"
#include "shell/forwarding_paginator.h"
#include "shell/main_window.h"
#include "shell/wall_clock.h"
#include "storage/atomic_file.h"
#include "theme/theme_controller.h"

namespace mithnah::shell {

class AppRuntime;

struct RuntimeOptions {
    QString dataDir;                            ///< see resolveDataDir(); must be set
    const common::Clock* osClock = nullptr;     ///< the raw clock of this PC; default: common::systemClock()
    storage::FileOps* fileOps = nullptr;        ///< default: platformFileOps()
    security::RandomSource* random = nullptr;   ///< default: systemRandom()
    security::SecretsOptions secrets;
    std::vector<FeatureEntry> features;
    bool installQtMessageHandler = false;       ///< route qWarning and above into the log (the real run; tests keep Qt's console output)
    bool keepDisplayOn = false;                 ///< SetThreadExecutionState (Windows); the real run turns it on
    log::Level logLevel = log::Level::Warning;
    /// 7-INT (app/integration). ConfigStoreOptions::beforeForeignSave, also during load(): only logger(), config() and session() exist then, and
    /// config() must not be called.
    std::function<void(AppRuntime&)> beforeForeignSave;
    /// 7-INT (app/integration). After ConfigStore::load() and before anything reads the config: the import of the old app's settings.
    std::function<void(AppRuntime&)> onConfigLoaded;
    /// After every feature registered itself and before the wall is built: may replace the wall factory.
    std::function<void(FeatureHost&)> onFeaturesReady;
    /// First thing in the destructor, while the window and every store still exist: what works on them from outside goes here.
    std::function<void()> onShutdown;
};

/// --data-dir, else MITHNAH_DATA_DIR, else the user's AppData folder for application name "Mithnah" (%APPDATA%\Mithnah on Windows).
QString resolveDataDir(const QString& cliValue);

class AppRuntime : public QObject {
    Q_OBJECT
public:
    explicit AppRuntime(RuntimeOptions options, QObject* parent = nullptr);
    ~AppRuntime() override;

    /// Loads the stores, builds the window and runs the features. The window is not shown yet.
    void start();
    MainWindow& window() { return *window_; }
    FeatureHost& host() { return *host_; }
    config::ConfigStore& config() { return *config_; }
    security::SecretsStore& secrets() { return *secrets_; }
    session::SessionStore& session() { return *session_; }
    appstate::AppState& state() { return *state_; }
    theme::ThemeController& theme() { return theme_; }
    log::Logger& logger() { return *logger_; }
    storage::FileOps& fileOps();
    const QString& dataDir() const { return options_.dataDir; }

private:
    void applyConfig();
    void reportLoadProblems(const config::LoadReport& report, const common::Status& secretsStatus);

    RuntimeOptions options_;
    const common::Clock* osClock_;
    WallClock clock_;   ///< over osClock_ and the host's time source; before every service that holds a reference to it
    std::unique_ptr<storage::DurableFiles> files_;
    std::unique_ptr<log::Logger> logger_;
    std::unique_ptr<config::ConfigStore> config_;
    std::unique_ptr<security::SecretsStore> secrets_;
    std::unique_ptr<session::SessionStore> session_;
    theme::ThemeController theme_;
    ForwardingPaginator paginator_;
    std::unique_ptr<appstate::AppState> state_;
    std::unique_ptr<MainWindow> window_;
    std::unique_ptr<FeatureHost> host_;
    std::vector<std::string> startupProblems_;
};

}  // namespace mithnah::shell
