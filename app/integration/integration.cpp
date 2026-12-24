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

#include <algorithm>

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
#include "pairing/pairing_overlay.h"
#include "place_confirm/confirm_overlay.h"
#include "settings/dialogs.h"
#include "settings/hub.h"
#include "settings/settings_overlay.h"
#include "shell/error_presenter.h"
#include "shell/platform.h"
#include "shell/quit_dialog.h"
#include "time/build_time.h"
#include "update/crypto.h"
#include "wall/prayer_instants.h"
#include "wall/wall_data.h"
#include "wall/wall_widget.h"
#ifdef Q_OS_WIN
#include "update/wininet_http_client.h"
#endif

namespace mithnah::integration {

namespace {

/// D8: the update controller's notice in the wall's own words (the wall does not know the ledger).
wall::UpdateNote wallNoteFor(UpdateNotice notice) {
    switch (notice) {
        case UpdateNotice::Updated: return wall::UpdateNote::Updated;
        case UpdateNotice::RolledBack: return wall::UpdateNote::RolledBack;
        case UpdateNotice::None: break;
    }
    return wall::UpdateNote::None;
}

/// Seconds after the stick was noticed at which a busy security file is read again (rulings 665, 670).
constexpr int kPinRereadAtSeconds[] = {1, 3, 6, 10};
constexpr int kPinRereads = 4;

/// Whether the root of a drive asks for the forgotten PIN to be removed (ruling 634): the name on a folder or a file, also with the «.txt» of the
/// file that 1.0.2 asks for and the second one that Windows hides. Only the name counts: nothing is opened. Runs on a worker.
bool hasPinMarker(const QString& root) {
    const QString name = QString::fromLatin1(settings::kPinResetName);
    for (const char* ending : {"", ".txt", ".txt.txt"})
        if (QFileInfo::exists(QDir(root).filePath(name + QLatin1String(ending)))) return true;
    return false;
}

}  // namespace

Integration::Integration(IntegrationOptions options, QObject* parent) : QObject(parent), options_(std::move(options)) {
    if (options_.contentDir.isEmpty()) options_.contentDir = wall::resolveContentDir();
    if (!options_.launcher) options_.launcher = systemLauncherSignals();
    if (options_.installInfo.isEmpty()) options_.installInfo = installInfoPath();
    if (!options_.setCrashLog) options_.setCrashLog = [](const std::string& path) { shell::platform::setCrashLogFile(path); };
    launcher_ = std::make_unique<LauncherLink>(std::move(options_.launcher));
    pinWaitTimer_.setSingleShot(true);
    pinWaitTimer_.setTimerType(Qt::PreciseTimer);
    connect(&pinWaitTimer_, &QTimer::timeout, this, [this] { rereadForPinQuestion(); });
    securityTimer_.setSingleShot(true);
    securityTimer_.setTimerType(Qt::PreciseTimer);
    connect(&securityTimer_, &QTimer::timeout, this, [this] { lookAtSecurityFile(); });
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
        pinWaitTimer_.stop();
        securityTimer_.stop();
        host_ = nullptr;    // a firewall step or USB scan still running answers into nothing
        power_.reset();     // its destructor takes the filter out of the application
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
    // Windows' sleep and wake hold the judgement of a set clock (M-J plan 2.3); before a time source exists there is no pair to hold. One line
    // each in the log, beside the jump line of TimeHub, so that support reads what the wall knew.
    power_ = std::make_unique<shell::PowerEvents>([this, h](shell::PowerEvents::Event e) {
        const bool resume = e == shell::PowerEvents::Event::Resume;
        h->logger.warning(QStringLiteral("time"), resume ? QStringLiteral("event=power.resume") : QStringLiteral("event=power.suspend"));
        if (time::TimeSource* source = timeSource()) source->powerEvent(resume ? time::TimeSource::PowerEvent::Resume : time::TimeSource::PowerEvent::Suspend);
    });
    qApp->installNativeEventFilter(power_.get());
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
    // A notice whose time is over is switched off in the settings, so that the next start does not show it again. When it cannot be saved (the store logs
    // why) it stays hidden in this run.
    if (auto* widget = qobject_cast<wall::WallWidget*>(wall))
        connect(widget, &wall::WallWidget::announcementEnded, this, [this](const QString& shown) {
            if (!host_) return;
            // The wall reports the text it draws, with marks around a telephone number (wall_model.cpp): compared in that form, ended by the saved one.
            const QString saved = host_->config.config().announcementText;
            if (text::keepPhoneNumbers(saved).trimmed() == shown) (void)host_->config.endAnnouncement(saved);
        });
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

bool updateBusy(settings::UpdateStatus::Phase p) {
    return p == settings::UpdateStatus::Phase::Checking || p == settings::UpdateStatus::Phase::Downloading;
}

storage::Verdict judgeUsbMarks(const QByteArray& bytes) {
    if (update::isLaterUsbMarks(bytes)) return storage::Verdict::KeepUntouched;
    return update::parseUsbMarks(bytes) ? storage::Verdict::Intact : storage::Verdict::Corrupt;
}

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
    d.ops = u.ops;
    d.autoEnabled = [h] { return h->config.config().updateAuto; };
    d.activity = activity_.get();
    d.buildTime = host.buildTime();
    d.graceNow = [this]() -> std::optional<common::UtcMs> {
        time::TimeSource* source = timeSource();
        if (!source) return std::nullopt;
        const time::TimeReading now = source->read();
        const time::TimeTrust trust = time::trustOf(now.warnings);
        if (trust == time::TimeTrust::Doubt || trust == time::TimeTrust::Unset) return std::nullopt;   // the zone warning alone counts (ruling 655)
        return now.utc;
    };
    d.quietNow = [this, h]() -> std::optional<update::QuietInputs> {
        time::TimeSource* source = timeSource();
        if (!source) return std::nullopt;
        const time::TimeReading now = source->read();
        update::QuietInputs in;
        in.now = now.utc;
        in.localNow = now.wall;
        if (time::trustOf(now.warnings) == time::TimeTrust::Unset) {
            // and no prayer times: those of a wrong date would only hold a person's own request back (R9, ruling 567)
            in.clock = update::ClockHold::Unset;
            return in;
        }
        if (now.lostAtRestart) in.clock = update::ClockHold::LostAtRestart;   // after Unset, which is what must be mended first (rulings 567, 724)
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
    const auto wallUncovered = [this, h] { return !asking_ && !askingFirewall_ && h->overlays().count() == 0 && !h->state.slideshow().active(); };
    d.mayExit = [this, wallUncovered] { return launcher_->underLauncher() && !options_.besideAnotherWall && wallUncovered(); };
    // Ruling 815: the note after an update counts its day only while its row is drawn: the wall's shared row says the update's words (not another warning's, and
    // not hidden while the time or the prayer times are in doubt: the model knows, noticeRowFor) and nothing covers the wall. A screen switched off by hand
    // cannot be seen from here and counts as drawn. Beside the default place the row is drawn in its turns (visibleNotice): the day counts through them; the app itself keeps the display awake (ES_DISPLAY_REQUIRED).
    d.noteDrawn = [this, wallUncovered] {
        if (!controller_ || !wallUncovered()) return false;
        const wall::NoticeRow row = wall::noticeRowFor(controller_->state());
        return row == wall::NoticeRow::Updated || row == wall::NoticeRow::RolledBack;
    };
    d.screenHolder = [this, h]() -> QString {   // ruling 432: for the log line only
        if (!launcher_->underLauncher() || options_.besideAnotherWall) return QString();   // then the screen is not the reason
        if (asking_) return QStringLiteral("usb_question");
        if (askingFirewall_) return QStringLiteral("consent_prompt");
        if (shell::Overlay* top = h->overlays().top()) return top->overlayId();
        if (h->state.slideshow().active()) return QStringLiteral("slideshow");
        return QString();
    };
    d.installsHere = [this] { return launcher_->underLauncher() && !options_.besideAnotherWall; };
    d.onlySettingsHold = [this, h] {
        if (asking_ || askingFirewall_ || h->state.slideshow().active()) return false;
        const QString settings = QString::fromLatin1(shell::ids::kSettings);
        const QStringList open = h->overlays().openIds();
        return open.contains(settings) && std::all_of(open.begin(), open.end(), [&](const QString& id) {
                   return id == settings || id.startsWith(settings + QLatin1Char('.'));   // "settings.confirm" and the like: the settings' own dialogs
               });
    };
    d.exit = [h](int code) { h->window.quitNow(code); };
    updates_ = std::make_unique<UpdateController>(std::move(d));
    if (auto* hub = host.window.findChild<settings::SettingsHub*>()) hub->setUpdateBackend(updates_.get());
    // D8: before start(), which reads the ledger and may announce at once; and once after it, whatever the signal did or did not say
    connect(updates_.get(), &UpdateController::noticeChanged, &host.window, [this] { syncUpdateNote(); });
    updates_->start();
    connect(qApp, &QCoreApplication::aboutToQuit, updates_.get(), &UpdateController::saveShownTime);   // a PC used less than an hour a day still ends the note
    syncUpdateNote();
    connect(updates_.get(), &settings::UpdateBackend::changed, &host.window, [this] { onUpdateChanged(); });
    connect(&host.config, &config::ConfigStore::changed, updates_.get(), [this](const config::ConfigChange& c) {
        if (updates_ && c.touches(QStringLiteral("update.auto"))) updates_->autoEnabledChanged();
    });
    // The wall reads the time source: at every change of its clock or of its warnings, and at once when a phone's time is confirmed (PhoneTime).
    if (controller_)
        connect(controller_, &wall::WallController::changed, updates_.get(), [this](unsigned groups) {
            if (updates_ && (groups & (wall::kGroupClock | wall::kGroupMasthead))) updates_->timeChanged();
        });
    connect(updates_.get(), &UpdateController::usbStagingEnded, &host.window, [this](const UsbStagingEnd& end) { onUsbStagingEnded(end); });
    // the drives already in: now also for their packages
    if (usb_) onUsb(usb_->present(), /*marker=*/false);
}

void Integration::syncUpdateNote() {
    if (controller_ && updates_) controller_->setUpdateNote(wallNoteFor(updates_->notice()));
}

// UX-B6 (ruling 817). The store is asked on this thread, as its rule says; pinState() reads only when the last read could not (busy: one try, no pause), and a
// damaged or newer file is read again here by load(), once per look. The row waits for the same four re-reads as the forgotten-PIN question (kPinRereadAtSeconds),
// so a file that is busy at the start never flashes it; a file that is not busy is said at once after one more read (ruling 665).
void Integration::lookAtSecurityFile(bool external) {
    shell::FeatureHost* h = host_;
    if (!h || !controller_) return;
    ++securityLooks_;
    if (external && securityReads_ >= 0 && securityReads_ < kPinRereads) return;   // the quiet re-reads of a busy file run their own course: this is not one of them
    const auto readable = [h] { return h->secrets.pinState() != security::PinState::Unavailable; };
    bool ok = readable();
    const bool busy = !ok && h->secrets.unavailableCode() == storage::kErrTransient;
    if (!ok && !busy) {
        (void)h->secrets.load();
        ok = readable();
    }
    int nextMs = options_.securityWatchMs;
    if (ok) {
        securityReads_ = -1;
        if (controller_->securityFile()) h->logger.warning(QStringLiteral("security"), QStringLiteral("security file: readable again, the row is gone"));
        controller_->setSecurityFile(false);
    } else {
        securityReads_ = busy ? (securityReads_ < 0 ? 0 : securityReads_ + 1) : kPinRereads;
        if (securityReads_ >= kPinRereads) {
            if (!controller_->securityFile()) h->logger.warning(QStringLiteral("security"), QStringLiteral("security file: unreadable, said on the wall"));
            controller_->setSecurityFile(true);
            if (nextMs > 0) nextMs = options_.securityRowWatchMs;   // every failed read is a line in the log: slow while the row shows (0: no periodic look at all)
        } else {
            const int before = securityReads_ > 0 ? kPinRereadAtSeconds[securityReads_ - 1] : 0;
            nextMs = (kPinRereadAtSeconds[securityReads_] - before) * options_.pinRereadSecondMs;
        }
    }
    if (nextMs > 0) securityTimer_.start(nextMs);
}

void Integration::watchUsb() {
    // USB: at the start and whenever a drive is put in (decision 1). From features-ready, not from "healthy": a forgotten PIN must be
    // resettable on a wall that is not healthy; packages wait for the update path (startUpdates looks again).
    usb_ = std::make_unique<UsbWatch>(options_.usbRoots, options_.usbPollMs);
    connect(usb_.get(), &UsbWatch::arrived, this, [this](const QStringList& roots, bool atStart) {
        // Remembered also before the update path exists: a drive put in during the first seconds is answered like any other then.
        if (!atStart)
            for (const QString& r : roots)
                if (!usbPutIn_.contains(r)) usbPutIn_ << r;
        onUsb(roots, true);
        lookForPinStick();
    });
    connect(usb_.get(), &UsbWatch::left, this, [this](const QStringList& roots) {
        if (usbRefusal_ && roots.contains(usbRefusal_->root)) usbRefusal_.reset();   // still waiting, and its stick is gone
        if (pinWait_) {   // ruling 665: a stick taken out during the wait asks nothing
            for (const QString& r : roots) pinWait_->roots.removeAll(r);
            if (pinWait_->roots.isEmpty()) {
                pinWait_.reset();
                pinWaitTimer_.stop();
            }
        }
        lookForPinStick();
    });
    // a refusal that waited for another toast (sayUsbRefusal)
    if (host_) {
        connect(&host_->toasts(), &shell::ToastHost::dismissed, this, [this] { QTimer::singleShot(0, this, [this] { askNext(); }); });
        // the card of the forgotten PIN says whether the stick has the name: looked at only while the card is open
        const auto onCard = [this](const QString& id) {
            if (id == QLatin1String(shell::ids::kPinHelp)) lookForPinStick();
        };
        connect(&host_->overlays(), &shell::OverlayManager::opened, this, onCard);
        connect(&host_->overlays(), &shell::OverlayManager::closed, this, onCard);
    }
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
    if (wantMarker) ++markerLooks_;
    const auto scan = [this, roots, wantMarker, ctx, putIn = usbPutIn_] {
        UsbFindings found;
        found.lookedForMarker = wantMarker;
        if (wantMarker)
            for (const QString& r : roots)
                if (hasPinMarker(r)) found.markerRoots << r;
        if (ctx) {
            const update::UsbScanResult r = update::scanForPackages(roots, *ctx);
            if (r.best >= 0) {
                const update::UsbCandidate& c = r.candidates[static_cast<size_t>(r.best)];
                found.package = c.path;
                found.version = QString::fromStdString(versionToString(c.result.value().manifest.version));
            }
            for (const update::UsbCandidate& c : r.candidates) {
                if (!c.result.ok()) found.refused.push_back(update::usbRefusalOf(c.root, c.path, c.result.error().code, !putIn.contains(c.root)));
            }
            found.capped = r.capped;
        }
        QMetaObject::invokeMethod(this, [this, found] { askAboutUsb(found); }, Qt::QueuedConnection);
    };
    if (options_.update.runAsync) options_.update.runAsync(scan);
    else workers_.start(scan);
}

void Integration::askAboutUsb(UsbFindings found) {
    shell::FeatureHost* h = host_;
    if (!h) return;
    if (found.lookedForMarker) {
        --markerLooks_;
        // warning, like every line of the way back from a forgotten PIN: the app's log keeps nothing below, and support reads it there
        h->logger.warning(QStringLiteral("security"), QStringLiteral("usb pin marker: %1").arg(found.markerRoots.isEmpty() ? QStringLiteral("not found") : QStringLiteral("found")));
    }
    // UX-D7: why each package was refused. The code only: the name and the verifier's detail come from a file nobody has vouched for.
    if (found.capped)
        h->logger.warning(QStringLiteral("update"), QStringLiteral("usb scan stopped at %1 packages on one drive").arg(int(update::kMaxCandidatesPerRoot)));
    bool fromStart = false;
    for (update::UsbRefusal& r : found.refused) {
        if (!usb_ || !usb_->present().contains(r.root)) r.ours = false;   // the drive went while it was looked at
        h->logger.warning(QStringLiteral("update"), QStringLiteral("usb package refused: %1").arg(QString::fromStdString(r.code)));
        fromStart = fromStart || (r.ours && r.atStart);
    }
    if (!found.package.isEmpty()) {   // a good package is the answer to whatever was wrong with the one before it
        usbRefusal_.reset();
        if (!usbRefusalToast_.isEmpty()) h->toasts().dismiss(usbRefusalToast_);
        usbRefusalToast_.clear();
    }
    if (fromStart) {
        const QByteArrayList known = usbMarks();
        for (update::UsbRefusal& r : found.refused) r.announced = known.contains(r.mark);
    }
    const int say = update::refusalToAnnounce(found.refused, !found.package.isEmpty(), found.capped);
    if (say >= 0) {
        const update::UsbRefusal& chosen = found.refused[static_cast<size_t>(say)];
        UsbRefusalToSay next{chosen.code, {}, chosen.atStart, chosen.root};
        // one message speaks for every refused file of this look, so the others do not take turns at the next starts
        for (const update::UsbRefusal& r : found.refused)
            if (r.ours) next.marks << r.mark;
        usbRefusal_ = next;
    }
    const QString package = found.package, version = found.version;
    if (!found.markerRoots.isEmpty()) askAboutPin(found.markerRoots);
    if (!package.isEmpty() && updates_) {
        // ruling 231b: inside a prayer window the update waits until after the prayer, and the question says so
        const auto told = std::make_shared<update::ClockHold>(update::ClockHold::None);   // ruling 700: «نعم» answers the text that was shown
        const auto body = [this, told] {
            if (!updates_) return strings::usbUpdateBody();
            *told = updates_->clockHold();
            return strings::usbUpdateBody(updates_->insidePrayerWindowNow(), *told, launcher_->underLauncher());   // ruling 725 (855 Q8)
        };
        questions_ << Question{strings::usbUpdateTitle(text::ltrIsolate(version)), body, [this, package, version, told] { stageUsb({package, version, *told}); },
                               [told] { return *told == update::ClockHold::Unset; }, false};
    }
    askNext();
    lookForPinStick();
}

// Rulings 635 b, 665, 670. The question says what «نعم» removes, and that depends on whether the security file can be read. A file that is only busy
// is not asked about yet: it is read again at 1, 3, 6 and 10 seconds, one try each, on this thread (the store's rule) and from a timer, so nothing
// waits for it. A file that is damaged or newer is read once more and asked about at once.
void Integration::askAboutPin(const QStringList& roots) {
    shell::FeatureHost* h = host_;
    QStringList present;   // a wait is for sticks that are in: one may have been taken out while it was looked at
    for (const QString& r : roots)
        if (usb_ && usb_->present().contains(r)) present << r;
    if (pinWait_) {   // one question for all of them when the wait ends
        for (const QString& r : qAsConst(present))
            if (!pinWait_->roots.contains(r)) pinWait_->roots << r;
        return;
    }
    if (h->secrets.pinState() == security::PinState::Unavailable) {
        if (h->secrets.unavailableCode() != storage::kErrTransient) (void)h->secrets.load();
        if (h->secrets.unavailableCode() == storage::kErrTransient) {
            if (present.isEmpty()) return;
            pinWait_ = PinWait{present, 0};
            armPinWait();
            return;
        }
    }
    queuePinQuestion();
}

void Integration::armPinWait() {
    const int before = pinWait_->reads > 0 ? kPinRereadAtSeconds[pinWait_->reads - 1] : 0;
    pinWaitTimer_.start((kPinRereadAtSeconds[pinWait_->reads] - before) * options_.pinRereadSecondMs);
}

void Integration::rereadForPinQuestion() {
    shell::FeatureHost* h = host_;
    if (!h || !pinWait_) return;
    ++pinWait_->reads;
    const bool usable = h->secrets.pinState() != security::PinState::Unavailable;   // the one try
    if (!usable && h->secrets.unavailableCode() == storage::kErrTransient && pinWait_->reads < kPinRereads) {
        armPinWait();
        return;
    }
    pinWait_.reset();
    queuePinQuestion();
    askNext();
    lookForPinStick();
}

void Integration::queuePinQuestion(bool first) {
    shell::FeatureHost* h = host_;
    if (h->secrets.pinState() == security::PinState::NotSet) return;
    // ruling 635(a): read when the question comes on the screen; with a store that cannot be used, «نعم» removes the pairings too
    const auto shownUsable = std::make_shared<bool>(false);
    const auto body = [h, shownUsable] {
        *shownUsable = h->secrets.pinState() != security::PinState::Unavailable;
        return strings::usbResetBody(*shownUsable);
    };
    // ruling 759 (row 27 of 1.0.4, seen in 797): the body that says every phone's pairing goes warns, so that question opens on «لا»; read right after the
    // body (askNext), so the text and the focus are of one reading of the store (as ruling 763 for the clock)
    const auto opensOnNo = [shownUsable] { return !*shownUsable; };
    const Question q{strings::usbResetTitle(), body, [this, shownUsable] { resetPinFromUsb(*shownUsable); }, opensOnNo, true};
    if (first) questions_.prepend(q);
    else questions_.append(q);
}

bool Integration::pinQuestionOnItsWay() const {
    return markerLooks_ > 0 || pinWait_ || askingPin_ || std::any_of(questions_.begin(), questions_.end(), [](const Question& q) { return q.pin; });
}

// The open card says whether the stick in the PC has the name (ruling 635 c). A look at the names only, on a worker; it raises no question: only
// putting a stick in does. While that question is still coming, or is on the screen, the card says nothing about the stick.
void Integration::lookForPinStick() {
    ++pinStickLook_;   // whatever a look under way finds is about an earlier moment
    shell::FeatureHost* h = host_;
    auto* hub = h ? h->window.findChild<settings::SettingsHub*>() : nullptr;
    if (!hub) return;
    hub->setPinStick(settings::PinStick::None);
    if (!usb_ || options_.besideAnotherWall || !h->overlays().isOpen(QString::fromLatin1(shell::ids::kPinHelp)) || pinQuestionOnItsWay()) return;
    const QStringList roots = usb_->present();
    if (roots.isEmpty()) return;
    const auto look = [this, roots, number = pinStickLook_, hub = QPointer<settings::SettingsHub>(hub)] {
        const bool found = std::any_of(roots.begin(), roots.end(), [](const QString& r) { return hasPinMarker(r); });
        QMetaObject::invokeMethod(this, [this, found, number, hub] {
            if (!host_ || !hub || number != pinStickLook_) return;
            host_->logger.warning(QStringLiteral("security"), QStringLiteral("pin help: name on the stick %1").arg(found ? QStringLiteral("found") : QStringLiteral("not found")));
            hub->setPinStick(found ? settings::PinStick::Found : settings::PinStick::NoName);
        }, Qt::QueuedConnection);
    };
    if (options_.update.runAsync) options_.update.runAsync(look);
    else workers_.start(look);
}

// The toast of a refused package: after the questions, and not on top of a toast that has its own news (the PIN reset; at the start, any).
void Integration::sayUsbRefusal() {
    shell::FeatureHost* h = host_;
    if (!h || !usbRefusal_) return;
    const shell::ToastHost& t = h->toasts();
    if (t.remainingMs() >= 0 && (usbRefusal_->atStart || t.currentKey() == QLatin1String("pin-reset"))) return;   // dismissed() asks again
    const UsbRefusalToSay say = *usbRefusal_;
    usbRefusal_.reset();
    showUpdateRefusal(say.code);
    rememberUsbMarks(say.marks);
}

shell::ToastSpec updateRefusalToast(const std::string& code, const QString& supportContact) {
    shell::ToastSpec t = shell::ErrorPresenter::specFor(code, -1, supportContact);
    if (code == update::errors::kNotNewer) {   // good news, not a fault: no support number
        t.kind = shell::ToastSpec::Kind::Info;
        t.footer.clear();
        t.durationMs = shell::ErrorPresenter::readingTimeMs(t.title, t.hint, t.footer);
    }
    return t;
}

void Integration::showUpdateRefusal(const std::string& code) {
    if (!host_) return;
    host_->toasts().post(updateRefusalToast(code, host_->config.config().supportContact));
    usbRefusalToast_ = QString::fromStdString(code);
}

// Ruling 569: a refused file on a drive left in is announced once, not after every power cut. <data>/usb-refused.txt holds one hash a file
// (update::usbFileMark: name, size and date). A memory that cannot be read or written costs a repeated message, nothing else.
QByteArrayList Integration::usbMarks() const {
    const auto r = host_->files.readDurable(dataDir_ + QStringLiteral("/usb-refused.txt"), &judgeUsbMarks);
    return r.ok() ? update::parseUsbMarks(r.value().bytes).value_or(QByteArrayList()) : QByteArrayList();
}

void Integration::rememberUsbMarks(const QByteArrayList& marks) {
    const QByteArrayList known = usbMarks();
    const QByteArrayList next = update::withUsbMarks(known, marks);
    if (next == known) return;
    const common::Status s = host_->files.writeDurable(dataDir_ + QStringLiteral("/usb-refused.txt"), update::renderUsbMarks(next), &judgeUsbMarks,
                                                       std::nullopt, storage::StuckLastGood::Skip);
    if (!s.ok()) host_->logger.warning(QStringLiteral("update"), QStringLiteral("usb refusal not remembered: %1").arg(QString::fromStdString(s.error().code)));
}

void Integration::stageUsb(const UsbPackage& package) {
    if (!updates_) return;
    usbStaging_ = package;   // first: the answer "busy" comes inside the call
    updates_->stageFromUsb(package.path, package.version, package.toldUnder);
}

/// A «نعم» that waited for the update path: carried out when that is free.
void Integration::onUpdateChanged() {
    if (!host_ || !updates_ || !usbWaiting_ || updateBusy(updates_->status().phase)) return;
    QTimer::singleShot(0, this, [this] {
        if (!usbWaiting_) return;
        const UsbPackage p = *usbWaiting_;
        usbWaiting_.reset();
        stageUsb(p);
    });
}

void Integration::onUsbStagingEnded(const UsbStagingEnd& end) {
    shell::FeatureHost* h = host_;
    if (!h) return;
    if (end.busy) {   // not a fault, and no message: the «نعم» is kept, with its version
        usbWaiting_ = usbStaging_;
        usbStaging_.reset();
        return;
    }
    const update::ClockHold told = usbStaging_ ? usbStaging_->toldUnder : update::ClockHold::None;
    usbStaging_.reset();
    if (!end.code.empty()) {
        h->logger.warning(QStringLiteral("update"), QStringLiteral("usb package not staged: %1").arg(QString::fromStdString(end.code)));
        showUpdateRefusal(end.code);
        return;
    }
    shell::ToastSpec t;
    t.key = QStringLiteral("usb-update");
    t.title = strings::usbStagedTitle();
    // R9: under an unset clock it goes at the next minute, but only where an update can be installed and nothing holds the screen: no question that is
    // open or comes next, no firewall prompt, no other screen (the question that was just answered may still be closing)
    const QStringList open = h->overlays().openIds();
    const bool free = launcher_->underLauncher() && !options_.besideAnotherWall && !asking_ && questions_.isEmpty() && !askingFirewall_ &&
                      !h->state.slideshow().active() && !h->state.tracker().isOpen() &&
                      std::all_of(open.begin(), open.end(), [](const QString& id) { return id == QLatin1String(UsbPrompt::kId); });
    const update::ClockHold now = updates_ ? updates_->clockHold() : update::ClockHold::None;
    const bool unset = now == update::ClockHold::Unset;
    strings::UsbStaged then = unset && free ? strings::UsbStaged::AtOnce : strings::UsbStaged::Quiet;
    if (!requestStands(told, now)) then = unset ? strings::UsbStaged::ClockLost : strings::UsbStaged::TimeNotKept;   // the «نعم» has been dropped
    if (!launcher_->underLauncher()) then = strings::UsbStaged::NotHere;   // ruling 725 (855 Q8): nothing installs in this process
    t.hint = strings::usbStagedHint(then);
    t.durationMs = 15000;
    h->toasts().post(t);
}

// `shownUsable`: the body the person said «نعم» to kept the phones. What that body promised is done, or nothing (ruling 635 b); a file that has become
// readable since costs less than was said, and that is right (ruling 666).
void Integration::resetPinFromUsb(bool shownUsable) {
    shell::FeatureHost* h = host_;
    if (!h) return;
    const bool usable = h->secrets.pinState() != security::PinState::Unavailable;
    if (shownUsable && !usable) {
        h->logger.warning(QStringLiteral("security"), QStringLiteral("usb pin reset: not done, the security file can no longer be read; asked again"));
        queuePinQuestion(/*first=*/true);
        return;
    }
    const common::Status s = security::UsbPinReset::run(h->secrets);
    const bool phonesKept = usable || !h->secrets.devices().isEmpty();   // the reset reads once more itself
    h->logger.warning(QStringLiteral("security"), QStringLiteral("usb pin reset: %1").arg(!s.ok() ? QString::fromStdString(s.error().code)
                                                                                          : phonesKept ? QStringLiteral("ok, phones kept") : QStringLiteral("ok, phones removed")));
    if (!s.ok()) {
        h->errors().show(s.error().code, h->config.config().supportContact);
        return;
    }
    closePinPrompts();
    lookAtSecurityFile(true);   // the store reads now: the row goes with the toast, not at the next look
    shell::ToastSpec t;
    t.key = QStringLiteral("pin-reset");
    t.title = strings::resetDoneTitle();
    t.hint = strings::resetDoneHint(phonesKept);
    t.durationMs = 20000;
    h->toasts().post(t);
}

// Whatever was asking for the old PIN goes away; opened again it needs none.
void Integration::closePinPrompts() {
    shell::OverlayManager& ov = host_->overlays();
    ov.forceClose(QString::fromLatin1(shell::ids::kPinHelp));
    (void)ov.close(QString::fromLatin1(settings::dialog_ids::kPin));
    const QString quitId = QString::fromLatin1(shell::ids::kQuit), pairingId = QString::fromLatin1(shell::ids::kPairing);
    if (const auto* quit = qobject_cast<shell::QuitDialog*>(ov.find(quitId)); quit && quit->mode() != shell::QuitDialog::Mode::Confirm) (void)ov.close(quitId);
    if (const auto* gate = qobject_cast<pairing::PairingOverlay*>(ov.find(pairingId)); gate && gate->isLocked()) (void)ov.close(pairingId);
    (void)ov.close(QString::fromLatin1(shell::ids::kSettings));
}

void Integration::askNext() {
    shell::FeatureHost* h = host_;
    if (asking_ || !h) return;
    while (!questions_.isEmpty() && questions_.first().pin && h->secrets.pinState() == security::PinState::NotSet)
        questions_.removeFirst();   // a second stick's question, after the first one's «نعم»
    if (questions_.isEmpty()) {
        sayUsbRefusal();
        return;
    }
    const Question q = questions_.takeFirst();
    if (options_.answerUsbQuestionsYes) {
        h->logger.warning(QStringLiteral("app"), QStringLiteral("usb question answered yes without a person: %1").arg(q.title));
        q.yes();
        QTimer::singleShot(0, this, [this] { askNext(); });
        return;
    }
    const QString body = q.body ? q.body() : QString();
    const UsbPrompt::Focus opensOn = q.opensOnNo && q.opensOnNo() ? UsbPrompt::Focus::No : UsbPrompt::Focus::Yes;
    auto* prompt = new UsbPrompt(&h->theme, q.title, body, opensOn, &h->window);
    asking_ = true;
    askingPin_ = q.pin;
    const auto byItself = std::make_shared<bool>(false);   // the idle close answers "no" first and says so right after
    connect(&h->overlays(), &shell::OverlayManager::idleClosed, prompt, [byItself](const QString& id) { *byItself = *byItself || id == QLatin1String(UsbPrompt::kId); });
    connect(prompt, &UsbPrompt::answered, this, [this, yes = q.yes, pin = q.pin, byItself](bool ok) {
        asking_ = false;
        askingPin_ = false;
        if (ok) yes();
        QTimer::singleShot(0, this, [this, ok, pin, byItself] {
            if (pin && host_)
                host_->logger.warning(QStringLiteral("security"), QStringLiteral("usb pin question: %1").arg(ok ? QStringLiteral("yes") : *byItself ? QStringLiteral("closed by itself") : QStringLiteral("no")));
            askNext();
            lookForPinStick();
        });
    });
    if (!h->overlays().open(prompt)) {   // another overlay refused to give way: asked again at the next drive
        asking_ = false;
        askingPin_ = false;
        questions_.clear();
        sayUsbRefusal();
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
        lookAtSecurityFile();   // UX-B6
        // whatever made the store read again (a prompt's retry, the reset, a card that closed) may have mended it: the row goes without waiting for the slow look
        connect(&h->overlays(), &shell::OverlayManager::closed, this, [this](const QString&) { lookAtSecurityFile(true); });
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
