// Puts the parts of this folder into an AppRuntime (7-INT; README.md in this folder has the order and the reasons). main.cpp, in order:
//   prepareEnvironment() ... QApplication ... InstanceGuard::claim()
//   Integration integration(options);      before the AppRuntime: the wall uses the time source that lives here
//   integration.install(runtimeOptions);   adds the two hooks
//   AppRuntime runtime(runtimeOptions); runtime.start(); window.showWall()
//
// Commits 2 and 3 add their parts here: timeSource() for the server and the device store, window().quitNow(75 / 76) for update and restart.
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>
#include <memory>
#include <optional>

#include "integration/config_guard.h"
#include "integration/health_monitor.h"
#include "integration/launcher_link.h"
#include "integration/legacy_migration.h"
#include "integration/time_hub.h"
#include "integration/wall_host.h"
#include "shell/app_runtime.h"
#include "wall/wall_controller.h"

namespace mithnah::integration {

struct IntegrationOptions {
    QString contentDir;                             ///< empty: wall::resolveContentDir() (next to the exe, wherever it runs from)
    std::unique_ptr<LauncherSignals> launcher;      ///< null: systemLauncherSignals()
    int beatIntervalMs = LauncherLink::kBeatIntervalMs;
    std::optional<common::UtcMs> buildTime;         ///< empty: time::buildTimeFloor()
};

class Integration : public QObject {
    Q_OBJECT
public:
    explicit Integration(IntegrationOptions options, QObject* parent = nullptr);
    ~Integration() override;

    /// Sets onConfigLoaded and onFeaturesReady of `options`.
    void install(shell::RuntimeOptions& options);

    /// The one time source (null until the wall is built, and when the zone rules are missing).
    time::TimeSource* timeSource() { return time_ ? time_->source() : nullptr; }
    TimeHub* timeHub() { return time_.get(); }
    LauncherLink* launcher() { return launcher_.get(); }
    HealthMonitor* health() { return health_; }
    ConfigGuard* configGuard() { return guard_; }
    LegacyMigration* legacy() { return legacy_; }
    WallHost* wallHost() { return wallHost_; }

private:
    void onConfigLoaded(shell::AppRuntime& runtime);
    void onFeaturesReady(shell::FeatureHost& host);
    QWidget* buildWall(shell::FeatureHost& host, QWidget* parent);
    void afterFirstPaint(shell::FeatureHost& host);
    void tellAboutImport(shell::FeatureHost& host);
    void watchSettings(shell::FeatureHost& host);
    QStringList missingForHealth(shell::FeatureHost& host) const;

    IntegrationOptions options_;
    std::unique_ptr<TimeHub> time_;
    std::function<QWidget*(QWidget*)> wallFactory_;   // the wall feature's own
    std::unique_ptr<LauncherLink> launcher_;
    // children of the window or of the runtime; gone with them, hence QPointer
    QPointer<LegacyMigration> legacy_;
    QPointer<ConfigGuard> guard_;
    QPointer<HealthMonitor> health_;
    QPointer<WallHost> wallHost_;
    QPointer<wall::WallController> controller_;
    bool painted_ = false;
    bool contentChecked_ = false;
    QStringList wallProblems_;
    QStringList contentProblems_;
};

}  // namespace mithnah::integration
