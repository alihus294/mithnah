#include "integration/integration.h"

#include <QCoreApplication>
#include <QDir>
#include <QTimer>

#include "integration/content_check.h"
#include "integration/install_info.h"
#include "integration/strings_ar.h"
#include "library/library_service.h"
#include "pairing/backend.h"
#include "settings/settings_overlay.h"
#include "shell/platform.h"
#include "time/build_time.h"
#include "wall/wall_data.h"

namespace mithnah::integration {

Integration::Integration(IntegrationOptions options, QObject* parent) : QObject(parent), options_(std::move(options)) {
    if (options_.contentDir.isEmpty()) options_.contentDir = wall::resolveContentDir();
    if (!options_.launcher) options_.launcher = systemLauncherSignals();
    if (options_.installInfo.isEmpty()) options_.installInfo = installInfoPath();
    if (!options_.setCrashLog) options_.setCrashLog = [](const std::string& path) { shell::platform::setCrashLogFile(path); };
    launcher_ = std::make_unique<LauncherLink>(std::move(options_.launcher));
}

Integration::~Integration() = default;

void Integration::install(shell::RuntimeOptions& options) {
    // during ConfigStore::load(), too: the guard is made by whichever comes first
    options.beforeForeignSave = [this](shell::AppRuntime& runtime) { guardOf(runtime).beforeForeignSave(); };
    options.onConfigLoaded = [this](shell::AppRuntime& runtime) { onConfigLoaded(runtime); };
    options.onFeaturesReady = [this](shell::FeatureHost& host) { onFeaturesReady(host); };
    options.onShutdown = [this] {
        phone_.reset();
        todaysDua_.reset();
    };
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
    guardOf(runtime).start();
}

ConfigGuard& Integration::guardOf(shell::AppRuntime& runtime) {
    if (!guard_) guard_ = new ConfigGuard(runtime.config(), runtime.session(), runtime.logger(), &runtime);
    return *guard_;
}

void Integration::onFeaturesReady(shell::FeatureHost& host) {
    shell::FeatureHost* h = &host;
    shell::MainWindow* window = &host.window;
    // the one time source, before the wall is built: the wall feature takes it from the host
    const common::UtcMs buildTime = options_.buildTime.value_or(time::buildTimeFloor());
    time_ = std::make_unique<TimeHub>(host.files, host.clock, host.logger, host.dataDir, buildTime);
    host.setBuildTime(buildTime);
    host.setTimeSource(time_->create(options_.contentDir + QStringLiteral("/tz"), host.config.config().zone));
    // around the feature's own wall: what depends on its controller
    if (host.wallFactory()) {
        wallFactory_ = host.wallFactory();
        host.setWallFactory([this](QWidget* parent) { return buildWall(parent); });
    }

    health_ = new HealthMonitor([this, h] { return missingForHealth(*h); }, window);
    connect(health_, &HealthMonitor::healthy, launcher_.get(), &LauncherLink::reportHealthy);
    connect(health_, &HealthMonitor::overdue, window, [h](const QStringList& missing) {
        h->logger.warning(QStringLiteral("health"), QStringLiteral("not healthy, missing: %1").arg(missing.join(QLatin1Char(' '))));
    });
    connect(&host.config, &config::ConfigStore::stateChanged, health_, &HealthMonitor::recheck);
    connect(&host.config, &config::ConfigStore::changed, health_, [this](const config::ConfigChange&) { health_->recheck(); });

    connect(window, &shell::MainWindow::firstPaint, window, [this, h] { afterFirstPaint(*h); });
    if (auto* library = library::LibraryService::find(window)) {
        connect(library, &library::LibraryService::loaded, health_, &HealthMonitor::recheck);
        // Today's dua turns with the wall's day: at the wall's maghrib and by the wall's (confirmed) time. Before the library loads, or it
        // makes a source of its own.
        wallClock_ = std::make_unique<WallClock>(host.clock, [this] { return timeSource(); });
        todaysDua_ = std::make_unique<library::TodayDuaSource>(*wallClock_, host.config, library->paths());
        todaysDua_->setMaghribProvider([this] { return controller_ ? controller_->computation().maghribToday : std::nullopt; });
        library->setTodayProvider([this] { return todaysDua_ ? todaysDua_->pick() : std::nullopt; });
    }

    connect(guard_, &ConfigGuard::noticeChanged, window, [this](bool on) {
        if (controller_) controller_->setRestoreWarning(on);
    });
    watchSettings(host);

    connect(launcher_.get(), &LauncherLink::quitRequested, window, [window] { window->quitNow(0); });
    connect(window, &shell::MainWindow::quitRequested, time_.get(), [this](int) {
        if (phone_) phone_->stop();   // the phones hear that the wall goes, instead of waiting for a timeout
        time_->save();
    });
    connect(qApp, &QCoreApplication::aboutToQuit, time_.get(), &TimeHub::save);   // Windows is shutting down
    launcher_->start(options_.beatIntervalMs);
}

QWidget* Integration::buildWall(QWidget* parent) {
    QWidget* wall = wallFactory_(parent);
    controller_ = parent->findChild<wall::WallController*>();
    if (controller_) {
        wallProblems_ = controller_->data().problems;
        connect(controller_, &wall::WallController::changed, health_, [this](unsigned) { health_->recheck(); });
        controller_->setRestoreWarning(guard_->noticeVisible());
    }
    return wall;
}

void Integration::startPhone(shell::FeatureHost& host) {
    if (phone_ || options_.besideAnotherWall) return;
    auto* library = library::LibraryService::find(&host.window);
    // without zone rules the wall shows Windows' own clock and is never healthy; there are no times to send either
    if (!library || !controller_ || !timeSource()) return;
    PhoneRemote::Deps d;
    d.host = &host;
    d.controller = controller_;
    d.library = &library->index();
    d.time = timeSource();
    d.contentDir = options_.contentDir;
    phone_ = std::make_unique<PhoneRemote>(d, options_.remote);
    phone_->start();
}

void Integration::prepareCrashLog(shell::FeatureHost& host) {
    const QString logs = host.dataDir + QStringLiteral("/logs");
    // A clean start writes no log, so the folder may not exist when the first crash comes. A PC that has saved nothing yet stays untouched
    // until its first saved setting (the end of the first-run screen).
    if (!options_.besideAnotherWall) {
        if (!QDir(host.dataDir).isEmpty()) QDir().mkpath(logs);
        else connect(&host.config, &config::ConfigStore::changed, &host.window, [logs](const config::ConfigChange&) { QDir().mkpath(logs); });
    }
    options_.setCrashLog(QDir::toNativeSeparators(logs + QStringLiteral("/mithnah.crash.log")).toStdString());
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
        prepareCrashLog(*h);
        if (auto* hub = h->window.findChild<pairing::PairingHub*>()) hub->setFirewallStatus(firewallStatus(options_.installInfo));
        // The phone remote last, and after the library: until then the wall has better things to do than to answer phones.
        if (auto* library = library::LibraryService::find(&h->window)) {
            const auto later = [this, h] { QTimer::singleShot(0, &h->window, [this, h] { startPhone(*h); }); };
            if (library->isLoaded()) later();
            else connect(library, &library::LibraryService::loaded, &h->window, later);
        }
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
        *open = qobject_cast<settings::SettingsOverlay*>(h->overlays().find(id));   // not findChild: a closed one may still wait for its deletion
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
