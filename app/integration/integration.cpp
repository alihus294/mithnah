#include "integration/integration.h"

#include <QCoreApplication>
#include <QTimer>

#include "integration/content_check.h"
#include "integration/strings_ar.h"
#include "library/library_service.h"
#include "settings/settings_overlay.h"
#include "time/build_time.h"
#include "wall/wall_data.h"

namespace mithnah::integration {

Integration::Integration(IntegrationOptions options, QObject* parent) : QObject(parent), options_(std::move(options)) {
    if (options_.contentDir.isEmpty()) options_.contentDir = wall::resolveContentDir();
    if (!options_.launcher) options_.launcher = systemLauncherSignals();
    launcher_ = std::make_unique<LauncherLink>(std::move(options_.launcher));
}

Integration::~Integration() = default;

void Integration::install(shell::RuntimeOptions& options) {
    options.onConfigLoaded = [this](shell::AppRuntime& runtime) { onConfigLoaded(runtime); };
    options.onFeaturesReady = [this](shell::FeatureHost& host) { onFeaturesReady(host); };
}

void Integration::onConfigLoaded(shell::AppRuntime& runtime) {
    LegacyMigration::Deps d;
    d.files = &runtime.fileOps();
    d.config = &runtime.config();
    d.logger = &runtime.logger();
    d.dataDir = runtime.dataDir();
    d.contentDir = options_.contentDir;
    legacy_ = new LegacyMigration(d, &runtime);
    legacy_->importNow();
    guard_ = new ConfigGuard(runtime.config(), runtime.session(), runtime.logger(), &runtime);
    guard_->start();
}

void Integration::onFeaturesReady(shell::FeatureHost& host) {
    shell::FeatureHost* h = &host;
    shell::MainWindow* window = &host.window;
    // the one time source, before the wall is built: the wall feature takes it from the host
    const common::UtcMs buildTime = options_.buildTime.value_or(time::buildTimeFloor());
    time_ = std::make_unique<TimeHub>(host.files, host.clock, host.logger, host.dataDir, buildTime);
    host.setBuildTime(buildTime);
    host.setTimeSource(time_->create(options_.contentDir + QStringLiteral("/tz"), host.config.config().zone));
    // the feature's own wall, inside the host that can show the restore warning above it
    if (host.wallFactory()) {
        wallFactory_ = host.wallFactory();
        host.setWallFactory([this, h](QWidget* parent) { return buildWall(*h, parent); });
    }

    health_ = new HealthMonitor([this, h] { return missingForHealth(*h); }, window);
    connect(health_, &HealthMonitor::healthy, launcher_.get(), &LauncherLink::reportHealthy);
    connect(health_, &HealthMonitor::overdue, window, [h](const QStringList& missing) {
        h->logger.warning(QStringLiteral("health"), QStringLiteral("not healthy, missing: %1").arg(missing.join(QLatin1Char(' '))));
    });
    connect(&host.config, &config::ConfigStore::stateChanged, health_, &HealthMonitor::recheck);
    connect(&host.config, &config::ConfigStore::changed, health_, [this](const config::ConfigChange&) { health_->recheck(); });

    connect(window, &shell::MainWindow::firstPaint, window, [this, h] { afterFirstPaint(*h); });
    if (auto* library = library::LibraryService::find(window))
        connect(library, &library::LibraryService::loaded, health_, &HealthMonitor::recheck);

    connect(guard_, &ConfigGuard::noticeChanged, window, [this](bool on) {
        if (wallHost_) wallHost_->setNotice(on ? strings::restoreNotice() : QString());
    });
    watchSettings(host);

    connect(launcher_.get(), &LauncherLink::quitRequested, window, [window] { window->quitNow(0); });
    connect(window, &shell::MainWindow::quitRequested, time_.get(), [this](int) { time_->save(); });
    connect(qApp, &QCoreApplication::aboutToQuit, time_.get(), &TimeHub::save);   // Windows is shutting down
    launcher_->start(options_.beatIntervalMs);
}

QWidget* Integration::buildWall(shell::FeatureHost& host, QWidget* parent) {
    wallHost_ = new WallHost(&host.theme, parent);
    QWidget* wall = wallFactory_(wallHost_);
    if (wall) wallHost_->setWall(wall);
    controller_ = wallHost_->findChild<wall::WallController*>();
    if (controller_) {
        wallProblems_ = controller_->data().problems;
        connect(controller_, &wall::WallController::changed, health_, [this](unsigned) { health_->recheck(); });
    }
    wallHost_->setNotice(guard_->noticeVisible() ? strings::restoreNotice() : QString());
    return wallHost_;
}

void Integration::afterFirstPaint(shell::FeatureHost& host) {
    painted_ = true;
    shell::FeatureHost* h = &host;
    // one event-loop turn later: the first frame, the first heartbeat and any key press come before this work
    QTimer::singleShot(0, &host.window, [this, h] {
        guard_->readSavedNotice();
        contentProblems_ = contentProblems(options_.contentDir, h->config.config().zone);
        contentChecked_ = true;
        health_->recheck();

        switch (legacy_->result()) {
            case LegacyMigration::Result::Imported: tellAboutImport(*h); break;
            case LegacyMigration::Result::Failed: h->errors().show(legacy_->errorCode().toStdString()); break;
            case LegacyMigration::Result::Retry:
                connect(legacy_, &LegacyMigration::importedLate, &h->window, [this, h] {
                    // the first-run screen was opened because there were no settings; now there are
                    if (h->config.config().onboardingCompleted) h->overlays().forceClose(QString::fromLatin1(shell::ids::kOnboarding));
                    tellAboutImport(*h);
                    legacy_->cleanUp();
                });
                legacy_->scheduleRetries();
                break;
            case LegacyMigration::Result::NotNeeded: break;
        }
        legacy_->cleanUp();
    });
}

void Integration::tellAboutImport(shell::FeatureHost& host) {
    shell::ToastSpec t;
    t.key = QStringLiteral("legacy-import");
    t.title = strings::importedTitle();
    const QStringList codes = legacy_->noticeCodes();
    if (codes.isEmpty()) {
        t.hint = strings::importedHintAllFine();
    } else {
        const shell::ToastSpec first = shell::ErrorPresenter::specFor(codes.first().toStdString());
        t.hint = first.title + QStringLiteral(". ") + first.hint;
    }
    t.durationMs = 30000;   // one time only, and the reader may be slow
    host.toasts().post(t);
}

void Integration::watchSettings(shell::FeatureHost& host) {
    shell::FeatureHost* h = &host;
    auto open = std::make_shared<QPointer<settings::SettingsOverlay>>();
    const auto passed = [open] { return *open && (*open)->gateStatus().open(); };
    connect(&host.overlays(), &shell::OverlayManager::opened, &host.window, [this, h, open, passed](const QString& id) {
        if (id != QLatin1String(shell::ids::kSettings)) return;
        *open = h->window.findChild<settings::SettingsOverlay*>();
        if (passed()) guard_->settingsOpened();
    });
    // A wall with a PIN opens the gate later, without a signal. Whoever closes the screen either got past it or did not.
    connect(&host.overlays(), &shell::OverlayManager::closed, &host.window, [this, open, passed](const QString& id) {
        if (id == QLatin1String(shell::ids::kSettings) && passed()) guard_->settingsOpened();
    });
}

QStringList Integration::missingForHealth(shell::FeatureHost& host) const {
    QStringList out;
    if (!painted_) out << QStringLiteral("first_paint");
    if (!contentChecked_) out << QStringLiteral("content_check");
    out << wallProblems_ << contentProblems_;
    const auto* library = library::LibraryService::find(&host.window);
    if (!library || !library->isLoaded()) out << QStringLiteral("library");
    else out << packProblems(library->loadProblems());
    using S = config::LoadState;
    const S state = host.config.state();
    // Also when a backup or the defaults took the place of a file that could not be read: an update on trial that does that to the mosque's
    // settings must roll back, which brings the launcher's snapshot of them back. The next start reads an ordinary file again.
    if (state == S::NotLoaded || state == S::Unavailable || state == S::Degraded || state == S::RestoredFromBackup || state == S::ResetToDefaults)
        out << QStringLiteral("config");
    if (!controller_ || controller_->state().prayers == wall::PrayerAvailability::NoData) out << QStringLiteral("prayers");
    return out;
}

}  // namespace mithnah::integration
