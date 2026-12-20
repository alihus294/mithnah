#include "integration/integration.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QMetaObject>
#include <QMutexLocker>
#include <QSaveFile>
#include <QThread>
#include <QThreadPool>
#include <QTimer>

#include "integration/content_check.h"
#include "integration/firewall_step.h"
#include "integration/install_info.h"
#include "integration/strings_ar.h"
#include "integration/usb_prompt.h"
#include "settings/restore_marker.h"
#include "security/usb_pin_reset.h"
#include "text/arabic_digits.h"
#include "update/usb_scan.h"
#include <QFileInfo>
#include "launcher/client/heartbeat_client.h"
#include "library/library_service.h"
#include "pairing/backend.h"
#include "place_confirm/confirm_overlay.h"
#include "settings/hub.h"
#include "settings/settings_overlay.h"
#include "shell/platform.h"
#include "time/build_time.h"
#include "update/crypto.h"
#include "wall/prayer_instants.h"
#include "wall/wall_data.h"
#ifdef Q_OS_WIN
#include "update/wininet_http_client.h"
#endif

namespace mithnah::integration {

Integration::Integration(IntegrationOptions options, QObject* parent) : QObject(parent), options_(std::move(options)) {
    if (options_.contentDir.isEmpty()) options_.contentDir = wall::resolveContentDir();
    if (!options_.launcher) options_.launcher = systemLauncherSignals();
    if (options_.installInfo.isEmpty()) options_.installInfo = installInfoPath();
    if (!options_.setCrashLog) options_.setCrashLog = [](const std::string& path) { shell::platform::setCrashLogFile(path); };
    launcher_ = std::make_unique<LauncherLink>(std::move(options_.launcher));
}

Integration::~Integration() {
    QMutexLocker lock(&detached_->m);
    detached_->owner = nullptr;   // a detached job still running answers into nothing (ruling 144)
}

void Integration::install(shell::RuntimeOptions& options) {
    // during ConfigStore::load(), too: the guard is made by whichever comes first
    options.beforeForeignSave = [this](shell::AppRuntime& runtime) { guardOf(runtime).beforeForeignSave(); };
    options.onConfigLoaded = [this](shell::AppRuntime& runtime) { onConfigLoaded(runtime); };
    options.onFeaturesReady = [this](shell::FeatureHost& host) { onFeaturesReady(host); };
    options.onShutdown = [this] {
        updates_.reset();   // cancels and waits for its worker
        usb_.reset();
        host_ = nullptr;    // a firewall step or USB scan still running answers into nothing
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
    dataDir_ = runtime.dataDir();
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
    host_ = h;
    shell::MainWindow* window = &host.window;
    // Ruling 146: nothing at the wall closes for lack of input while a Windows consent prompt runs (the operator is answering something).
    // Phone input for the idle close: phone_remote.cpp (the slideshow and tracker commands only). The same for the wall's confirmation of a
    // location a phone sent (rulings 193, 202): it counts like a consent prompt for its 60 s. A USB question no longer blocks (rulings 373,
    // 374 amend 146 for it): it closes by itself as "no" after UsbPrompt::kCloseAfterMs without input, through this same idle close.
    host.overlays().setIdleBlocker([d = detached_, ov = &host.overlays()] {
        if (ov->isOpen(QString::fromLatin1(place_confirm::ids::kPlaceConfirm))) return true;
        QMutexLocker lock(&d->m);
        return d->owner && d->owner->askingFirewall_;
    });
    // A USB question whose five minutes ran out while the place confirmation held it answers "no" at the manager's first retry after the
    // confirmation goes (within a minute). Its close is not counted as input: that would let a phone proposing again and again keep the
    // question, and the panels under it, open (ruling 146: phone input never does).
    // the one time source, before the wall is built: the wall feature takes it from the host
    const common::UtcMs buildTime = options_.buildTime.value_or(time::buildTimeFloor());
    time_ = std::make_unique<TimeHub>(host.files, host.osClock, host.logger, host.dataDir, buildTime);
    host.setBuildTime(buildTime);
    makeTimeSource(host.config.config().zone);
    host.setTimeSourceMaker([this](const QString& zone) { return makeTimeSource(zone); });
    // around the feature's own wall: what depends on its controller
    if (host.wallFactory()) {
        wallFactory_ = host.wallFactory();
        host.setWallFactory([this](QWidget* parent) { return buildWall(parent); });
    }

    health_ = new HealthMonitor([this, h] { return missingForHealth(*h); }, window);
    connect(health_, &HealthMonitor::healthy, launcher_.get(), &LauncherLink::reportHealthy);
    // staging\ belongs to the launcher until the healthy signal (launcher/README.md sections 1 and 3)
    connect(health_, &HealthMonitor::healthy, window, [this, h] { startUpdates(*h); });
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
        todaysDua_ = std::make_unique<library::TodayDuaSource>(host.clock, host.config, library->paths());
        todaysDua_->setMaghribProvider([this] { return controller_ ? controller_->computation().maghribToday : std::nullopt; });
        library->setTodayProvider([this, h]() -> std::optional<events::DeckRef> {
            if (!todaysDua_ || h->timeTrust() == time::TimeTrust::Unset) return std::nullopt;   // no date, no dua of the day (ruling 682)
            return todaysDua_->pick();
        });
    }

    if (auto* hub = window->findChild<settings::SettingsHub*>()) {
        // the settings correct the Hijri month the wall shows, which turns at the wall's maghrib (COH-R3)
        hub->services.maghribOn = [this, h](const common::CivilDate& date) -> std::optional<common::UtcMs> {
            if (!controller_) return std::nullopt;
            const auto day = wall::prayerDayFor(h->config.config(), controller_->data(), date).day;
            return day ? std::optional<common::UtcMs>(day->maghrib) : std::nullopt;
        };
        hub->services.timeConfirmed = [this] {
            if (controller_) controller_->tick();
        };
    }

    connect(guard_, &ConfigGuard::noticeChanged, window, [this](bool on) {
        if (controller_) controller_->setRestoreWarning(on);
    });
    watchSettings(host);

    connect(launcher_.get(), &LauncherLink::quitRequested, window, [window] { window->quitNow(0); });
    connect(window, &shell::MainWindow::quitRequested, time_.get(), [this](int) {
        quitting_ = true;   // ruling 142: from here the phone is told the screen is restarting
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
        controller_->setRestoreIncomplete(settings::restoreMarkerPresent(dataDir_));   // ruling 110: at the start
    }
    return wall;
}

// At the start, and again from the wall when the settings change while there is none (the settings named a zone without rules): the phone server could
// not start without it, so it starts now.
time::TimeSource* Integration::makeTimeSource(const QString& zone) {
    shell::FeatureHost* h = host_;
    if (!h || !time_) return nullptr;
    if (h->timeSource()) return h->timeSource();
    h->setTimeSource(time_->create(options_.contentDir + QStringLiteral("/tz"), zone));
    if (h->timeSource() && painted_) {
        QTimer::singleShot(0, &h->window, [this, h] {
            const auto* library = library::LibraryService::find(&h->window);
            if (library && library->isLoaded() && !quitting_) startPhone(*h);   // not loaded yet: startPhone follows the loading by itself
        });
    }
    return h->timeSource();
}

void Integration::startPhone(shell::FeatureHost& host) {
    if (phone_ || options_.besideAnotherWall) return;
    auto* library = library::LibraryService::find(&host.window);
    // without zone rules the wall shows Windows' own clock and is never healthy; there are no times to send either
    if (!library || !controller_ || !timeSource()) return;
    // ruling 120: nothing listens without the firewall rule, so Windows never shows its prompt over the wall
    if (!firewallOk_) return;
    PhoneRemote::Deps d;
    d.host = &host;
    d.controller = controller_;
    d.library = &library->index();
    d.time = timeSource();
    d.contentDir = options_.contentDir;
    d.restarting = [this] { return quitting_ || (updates_ && updates_->exiting()); };
    phone_ = std::make_unique<PhoneRemote>(d, options_.remote);
    phone_->start();
    if (options_.testHooks) {
        if (auto* hub = host.window.findChild<pairing::PairingHub*>()) {
            connect(hub->backend(), &pairing::PairingBackend::changed, phone_.get(), [this] { writePairingCode(); });
            writePairingCode();
        }
    }
}

// Ruling 116, only under --test-hooks: an acceptance script reads the code the wall shows. Whoever can pass the switch and read the data folder
// can read the secrets store already.
void Integration::writePairingCode() {
    if (!options_.testHooks || !phone_) return;
    shell::FeatureHost* h = host_;
    auto* hub = h ? h->window.findChild<pairing::PairingHub*>() : nullptr;
    if (!hub) return;
    const pairing::PairingState s = hub->backend()->state();
    // the name and shape of tests/acceptance/contract.json "pairing_file"
    const QString file = h->dataDir + QStringLiteral("/test-pairing.json");
    if (!s.open || s.code.isEmpty()) {
        QFile::remove(file);
        return;
    }
    const QByteArray json = QByteArrayLiteral("{\"code\": \"") + s.code.toLatin1() + QByteArrayLiteral("\", \"host\": \"127.0.0.1\", \"port\": ") +
                            QByteArray::number(phone_->server().port()) + QByteArrayLiteral("}\n");
    QSaveFile f(file);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(json);
        (void)f.commit();
    }
}

// Ruling 144: work that may block for minutes (the consent prompt, netsh) runs on a thread nobody joins. Its answer is posted to this object
// only while it exists: the destructor clears the owner under the same lock, and Qt drops what was already posted with the object.
void Integration::runDetached(std::function<bool()> work, std::function<void(bool)> done) {
    // a QThread of our own, not QThread::create (it needs std::future, which MinGW's win32 thread model lacks)
    class Job final : public QThread {
    public:
        Job(std::shared_ptr<Detached> d, std::function<bool()> work, std::function<void(bool)> done)
            : d_(std::move(d)), work_(std::move(work)), done_(std::move(done)) {}

    private:
        void run() override {
            const bool r = work_();
            QMutexLocker lock(&d_->m);
            if (d_->owner) QMetaObject::invokeMethod(d_->owner, [done = done_, r] { done(r); }, Qt::QueuedConnection);
        }
        std::shared_ptr<Detached> d_;
        std::function<bool()> work_;
        std::function<void(bool)> done_;
    };
    auto* t = new Job(detached_, std::move(work), std::move(done));
    QObject::connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start();
}

void Integration::watchFirewall(shell::FeatureHost& host) {
    auto* hub = host.window.findChild<pairing::PairingHub*>();
    using S = pairing::FirewallStatus;
    const S recorded = firewallStatus(options_.installInfo);
    // the installer's record says the rule is there; no record at all is "no rule" except under --test-hooks (ruling 128)
    firewallOk_ = recorded == S::Allowed || (recorded == S::Unknown && options_.testHooks);
    if (options_.testHooks && recorded == S::Unknown) host.logger.warning(QStringLiteral("app"), QStringLiteral("test hooks: no install record, taken as firewall ok"));
    if (!hub) return;
    hub->setFirewallStatus(firewallOk_ ? S::Allowed : S::Missing);
    if (firewallOk_) return;
    QPointer<pairing::PairingHub> guard(hub);
    // a rule made in an earlier run whose answer never came back (the app quit during the prompt, ruling 144): the real state first
    std::function<bool()> present = options_.firewallRulePresent;
    if (!present) present = [] { return firewallRulePresentNow(installDirOfThisApp()); };
    runDetached(present, [this, guard](bool yes) {
        if (yes && !firewallOk_) firewallRuleMade(guard);
    });
    connect(hub, &pairing::PairingHub::firewallRuleRequested, &host.window, [this, guard] {
        if (askingFirewall_ || firewallOk_) return;
        askingFirewall_ = true;
        std::function<bool()> step = options_.addFirewallRule;
        if (!step) step = [] { return addFirewallRuleNow(firewallCommands(systemDir(), installDirOfThisApp())); };
        // the prompt waits for the operator: never on the UI thread, and never joined (ruling 144)
        runDetached(step, [this, guard](bool ok) {
            askingFirewall_ = false;
            shell::FeatureHost* h = host_;
            if (!guard || !h) return;
            if (!ok) {
                h->logger.warning(QStringLiteral("app"), QStringLiteral("firewall rule not made"));
                guard->setFirewallStatus(pairing::FirewallStatus::Missing);
                return;
            }
            firewallRuleMade(guard);
        });
    });
}

void Integration::firewallRuleMade(QPointer<pairing::PairingHub> hub) {
    shell::FeatureHost* h = host_;
    if (!hub || !h) return;
    if (!recordFirewallOk(options_.installInfo)) h->logger.warning(QStringLiteral("app"), QStringLiteral("install-info.ini not written"));
    firewallOk_ = true;
    startPhone(*h);   // the server first, then the screen opens pairing by itself
    hub->setFirewallStatus(pairing::FirewallStatus::Ok);
}

namespace {

/// What the wall is doing, for the quiet-time policy.
class WallActivity final : public update::ActivityView {
public:
    explicit WallActivity(const appstate::AppState& state) : state_(state) {}
    bool slideshowOpen() const override { return state_.slideshow().active(); }
    bool trackerOpen() const override { return state_.tracker().isOpen(); }

private:
    const appstate::AppState& state_;
};

}  // namespace

void Integration::startUpdates(shell::FeatureHost& host) {
    if (updates_ || options_.besideAnotherWall) return;
    shell::FeatureHost* h = &host;
    const IntegrationOptions::Update& u = options_.update;
    const QString root = !u.installRoot.isEmpty() ? u.installRoot : QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/..")).absolutePath();
    activity_ = std::make_unique<WallActivity>(host.state);
    UpdateDeps d;
    d.updateDir = root + QStringLiteral("/update");
    d.appDir = QCoreApplication::applicationDirPath();
    d.stateFile = host.dataDir + QStringLiteral("/update-state.json");
    d.downloadDir = d.updateDir + QStringLiteral("/downloads");
    d.installed = u.installed.value_or(currentVersion());
    d.trusted = u.trusted.value_or(update::productionTrustedKeys());
    d.feedUrl = u.feedUrl.value_or(QStringLiteral(MITHNAH_UPDATE_FEED_URL));
    d.allowLoopbackHttp = u.allowLoopbackHttp;
    d.http = u.http;
#ifdef Q_OS_WIN
    if (!d.http) d.http = [] { return std::unique_ptr<update::HttpClient>(new update::WinInetHttpClient()); };
#endif
    d.files = &host.files;
    d.logger = &host.logger;
    d.osClock = u.osClock ? u.osClock : &common::systemClock();
    d.uptimeMs = u.uptimeMs ? u.uptimeMs : [] { return launcher::LauncherClient::uptimeMs(); };
    d.monotonicMs = u.monotonicMs;
    d.runAsync = u.runAsync;
    d.autoEnabled = [h] { return h->config.config().updateAuto; };
    d.activity = activity_.get();
    d.quietNow = [this, h]() -> std::optional<update::QuietInputs> {
        time::TimeSource* source = timeSource();
        if (!source) return std::nullopt;
        const time::TimeReading now = source->read();
        update::QuietInputs in;
        in.now = now.utc;
        in.localNow = now.wall;
        // the wall's own prayer times (ruling 125): yesterday's isha to tomorrow's fajr all count
        if (controller_) {
            for (int day = -1; day <= 1; ++day) {
                const auto p = wall::prayerDayFor(h->config.config(), controller_->data(), common::addDays(now.wall.date, day)).day;
                if (p) in.prayers.insert(in.prayers.end(), {p->fajr, p->dhuhr, p->asr, p->maghrib, p->isha});
            }
        }
        return in;
    };
    // Ruling 141 (CR-2 B2): never while the operator is at the wall in anything: an overlay or dialog of any kind (settings, PIN pad, time
    // confirmation, quit dialog, library, pairing, help, a USB question), the slideshow, or the firewall prompt. Arming and the weekly
    // restart simply wait for the next quiet moment in the same window.
    d.mayExit = [this, h] {
        return launcher_->underLauncher() && !options_.besideAnotherWall && !asking_ && !askingFirewall_ && h->overlays().count() == 0 &&
               !h->state.slideshow().active();
    };
    d.screenHolder = [this, h]() -> QString {   // ruling 432: for the log line only
        if (!launcher_->underLauncher() || options_.besideAnotherWall) return QString();   // then the screen is not the reason
        if (asking_) return QStringLiteral("usb_question");
        if (askingFirewall_) return QStringLiteral("consent_prompt");
        if (shell::Overlay* top = h->overlays().top()) return top->overlayId();
        if (h->state.slideshow().active()) return QStringLiteral("slideshow");
        return QString();
    };
    d.exit = [h](int code) { h->window.quitNow(code); };
    updates_ = std::make_unique<UpdateController>(std::move(d));
    if (auto* hub = host.window.findChild<settings::SettingsHub*>()) hub->setUpdateBackend(updates_.get());
    updates_->start();
    connect(updates_.get(), &settings::UpdateBackend::changed, &host.window, [this, h] {
        if (!usbStaging_ || !updates_ || updates_->status().phase == settings::UpdateStatus::Phase::Checking) return;
        usbStaging_ = false;
        if (updates_->status().phase != settings::UpdateStatus::Phase::Ready) return;   // a refusal is in the settings panel and the log
        shell::ToastSpec t;
        t.key = QStringLiteral("usb-update");
        t.title = strings::usbStagedTitle();
        t.hint = strings::usbStagedHint();
        t.durationMs = 15000;
        h->toasts().post(t);
    });
    // the drives already in: now also for their packages
    if (usb_) onUsb(usb_->present(), /*marker=*/false);
}

void Integration::watchUsb() {
    // USB: at the start and whenever a drive is put in (decision 1). From features-ready, not from "healthy": a forgotten PIN must be
    // resettable on a wall that is not healthy; packages wait for the update path (startUpdates looks again).
    usb_ = std::make_unique<UsbWatch>(options_.usbRoots, options_.usbPollMs);
    connect(usb_.get(), &UsbWatch::arrived, this, [this](const QStringList& roots) { onUsb(roots, true); });
    usb_->start();
}

// Decision 1 and rulings 76, 132: the forgotten-PIN marker in a drive's root, only when a PIN is set or the store cannot be read; then any
// update package on it. Each is a question on the wall, answered by its keyboard or mouse only (after 5 minutes without input: "no", rulings
// 373, 374); nothing is ever written to the drive. Looking at a drive (it may have no medium, or be slow) and verifying a package happen on
// a worker.
void Integration::onUsb(const QStringList& roots, bool marker) {
    shell::FeatureHost* h = host_;
    if (!h || options_.besideAnotherWall || roots.isEmpty()) return;
    const bool wantMarker = marker && h->secrets.pinState() != security::PinState::NotSet;
    std::optional<update::VerifyContext> ctx;
    if (updates_) ctx = updates_->verifyContext();
    if (!wantMarker && !ctx) return;
    const auto scan = [this, roots, wantMarker, ctx] {
        bool found = false;
        if (wantMarker)
            for (const QString& r : roots) found = found || QFileInfo(QDir(r).filePath(QStringLiteral("mithnah-reset-pin.txt"))).isFile();
        QString path, version;
        if (ctx) {
            const update::UsbScanResult r = update::scanForPackages(roots, *ctx);
            if (r.best >= 0) {
                const update::UsbCandidate& c = r.candidates[static_cast<size_t>(r.best)];
                path = c.path;
                version = QString::fromStdString(versionToString(c.result.value().manifest.version));
            }
        }
        QMetaObject::invokeMethod(this, [this, found, path, version] { askAboutUsb(found, path, version); }, Qt::QueuedConnection);
    };
    if (options_.update.runAsync) options_.update.runAsync(scan);
    else workers_.start(scan);
}

void Integration::askAboutUsb(bool marker, const QString& package, const QString& version) {
    shell::FeatureHost* h = host_;
    if (!h) return;
    if (marker && h->secrets.pinState() != security::PinState::NotSet) {
        questions_ << Question{strings::usbResetTitle(), [] { return strings::usbResetBody(); }, [this] { resetPinFromUsb(); }};
    }
    if (!package.isEmpty() && updates_) {
        // ruling 231b: inside a prayer window the update waits until after the prayer, and the question says so
        const auto body = [this] { return strings::usbUpdateBody(updates_ && updates_->insidePrayerWindowNow()); };
        questions_ << Question{strings::usbUpdateTitle(text::ltrIsolate(version)), body, [this, package] {
                                   if (!updates_) return;
                                   usbStaging_ = true;
                                   updates_->stageFromUsb(package);
                               }};
    }
    askNext();
}

void Integration::resetPinFromUsb() {
    shell::FeatureHost* h = host_;
    if (!h) return;
    const common::Status s = security::UsbPinReset::run(h->secrets);
    h->logger.warning(QStringLiteral("security"), QStringLiteral("usb pin reset: %1").arg(s.ok() ? QStringLiteral("ok") : QString::fromStdString(s.error().code)));
    if (!s.ok()) {
        h->errors().show(s.error().code, h->config.config().supportContact);
        return;
    }
    // a settings gate that was asking for the old PIN goes away; opened again it needs none
    if (h->overlays().isOpen(QString::fromLatin1(shell::ids::kSettings))) (void)h->overlays().close(QString::fromLatin1(shell::ids::kSettings));
    shell::ToastSpec t;
    t.key = QStringLiteral("pin-reset");
    t.title = strings::resetDoneTitle();
    t.hint = strings::resetDoneHint();
    t.durationMs = 20000;
    h->toasts().post(t);
}

void Integration::askNext() {
    shell::FeatureHost* h = host_;
    if (asking_ || questions_.isEmpty() || !h) return;
    const Question q = questions_.takeFirst();
    if (options_.answerUsbQuestionsYes) {
        h->logger.warning(QStringLiteral("app"), QStringLiteral("usb question answered yes without a person: %1").arg(q.title));
        q.yes();
        QTimer::singleShot(0, this, [this] { askNext(); });
        return;
    }
    auto* prompt = new UsbPrompt(&h->theme, q.title, q.body ? q.body() : QString(), &h->window);
    asking_ = true;
    connect(prompt, &UsbPrompt::answered, this, [this, yes = q.yes](bool ok) {
        asking_ = false;
        if (ok) yes();
        QTimer::singleShot(0, this, [this] { askNext(); });
    });
    if (!h->overlays().open(prompt)) {   // another overlay refused to give way: asked again at the next drive
        asking_ = false;
        questions_.clear();
    }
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
            case LegacyMigration::Result::Failed: h->errors().show(legacy_->errorCode().toStdString(), h->config.config().supportContact); break;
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
        watchFirewall(*h);
        watchUsb();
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
        const shell::ToastSpec first = shell::ErrorPresenter::specFor(codes.first().toStdString(), -1, QString());   // only the title and the hint are used here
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
    connect(&host.overlays(), &shell::OverlayManager::closed, &host.window, [this, h, open, passed](const QString& id) {
        if (id != QLatin1String(shell::ids::kSettings)) return;
        if (passed()) guard_->settingsOpened();
        // ruling 110: a restore run from the settings may have finished (or been cut off) meanwhile
        if (controller_) controller_->setRestoreIncomplete(settings::restoreMarkerPresent(h->dataDir));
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
    // a broken install (ruling 105): the wall says so, and an update that causes it rolls back
    if (!host.timeSource()) out << QStringLiteral("time_source");
    return out;
}

}  // namespace mithnah::integration
