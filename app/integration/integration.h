// Puts the parts of this folder into an AppRuntime (7-INT; README.md in this folder has the order and the reasons). main.cpp, in order:
//   prepareEnvironment() ... QApplication ... InstanceGuard::claim()
//   Integration integration(options);      before the AppRuntime: the wall uses the time source that lives here
//   integration.install(runtimeOptions);   adds the two hooks
//   AppRuntime runtime(runtimeOptions); runtime.start(); window.showWall()
//
// Commit 3 adds its parts here: window().quitNow(75 / 76) for update and restart.
#pragma once

#include <QByteArrayList>
#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QThreadPool>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "integration/config_guard.h"
#include "integration/health_monitor.h"
#include "integration/launcher_link.h"
#include "integration/legacy_migration.h"
#include "integration/phone_remote.h"
#include "integration/time_hub.h"
#include "integration/update_controller.h"
#include "integration/usb_watch.h"
#include "library/today_dua.h"
#include "shell/app_runtime.h"
#include "shell/power_events.h"
#include "update/usb_verdict.h"
#include "wall/wall_controller.h"

namespace mithnah::integration {

/// UX-D7: the toast of an update.* code a USB package was refused with (the catalogue's words; "not newer" is no fault and has no support
/// number).
shell::ToastSpec updateRefusalToast(const std::string& code, const QString& supportContact);

struct IntegrationOptions {
    QString contentDir;                             ///< empty: wall::resolveContentDir() (next to the exe, wherever it runs from)
    std::unique_ptr<LauncherSignals> launcher;      ///< null: systemLauncherSignals()
    int beatIntervalMs = LauncherLink::kBeatIntervalMs;
    std::optional<common::UtcMs> buildTime;         ///< empty: time::buildTimeFloor()
    /// Another wall on the same data folder could be neither asked nor made to go (ruling 82): no phone remote, and nothing is written. The
    /// stores are read-only because main.cpp also gives the runtime a ReadOnlyFileOps.
    bool besideAnotherWall = false;
    remote::RemoteOptions remote;                   ///< tests: a free port, fixed addresses
    QString installInfo;                            ///< empty: installInfoPath()
    std::function<void(const std::string&)> setCrashLog;   ///< empty: shell::platform::setCrashLogFile
    /// --test-hooks (ruling 128; main.cpp, command line only): the current pairing code and the server address go to <data>/test-pairing.json (ruling 116), and a
    /// missing install record counts as "firewall rule present" (ruling 120). Nothing else may read it (test_int_firewall checks the sources).
    bool testHooks = false;
    /// The elevated firewall step of ruling 130 (blocking; run off the UI thread). Empty: firewall_step.h addFirewallRuleNow.
    std::function<bool()> addFirewallRule;
    /// Whether the rule exists now, asked at the start when the record does not say ok (ruling 144). Empty: firewallRulePresentNow.
    std::function<bool()> firewallRulePresent;
    /// The removable drives now (usb_watch.h); empty: update::removableDriveRoots. `usbPollMs`: how often they are looked at.
    std::function<QStringList()> usbRoots;
    int usbPollMs = 3000;
    /// One second of the wait for a security file that is only busy (rulings 665, 670); tests make it short.
    int pinRereadSecondMs = 1000;
    /// UX-B6 (ruling 817): how often the wall looks whether the security file can be read while it reads (the store reads no file then). 0: no periodic look;
    /// the look at the start and the re-reads of a file that turns out busy still happen (tests that count the store's own reads).
    int securityWatchMs = 15000;
    /// How often it looks once the row is shown: every failed read of the store writes a warning to the log, so this is slow (5 minutes), and the row goes sooner
    /// when something makes the store read again (the forgotten-PIN reset, an overlay closing: lookAtSecurityFile(true)).
    int securityRowWatchMs = 300000;
    /// The USB questions are answered "yes" without a person (acceptance build only, acceptance_switches.h; never set in the shipped exe).
    /// The question is not shown, so its text is never read: an update's «نعم» counts as given under a usable clock, and while the clock is unset that
    /// request is dropped (ruling 700). An acceptance step there presses "install now" instead.
    bool answerUsbQuestionsYes = false;
    /// The update path (update_controller.h). Empty fields: the real ones (the install folder above applicationDirPath(), the compiled-in
    /// feed and keys, WinINet on Windows, the PC clock, GetTickCount64, a worker thread).
    struct Update {
        QString installRoot;                  ///< R, the folder of launcher.exe
        std::optional<QString> feedUrl;
        std::optional<update::TrustedKeys> trusted;
        std::optional<Version> installed;
        bool allowLoopbackHttp = false;
        std::function<std::unique_ptr<update::HttpClient>()> http;
        const common::Clock* osClock = nullptr;
        std::function<std::int64_t()> uptimeMs;
        std::function<std::int64_t()> monotonicMs;
        std::function<void(std::function<void()>)> runAsync;
        storage::FileOps* ops = nullptr;     ///< what a package is staged through; null: the platform's
    } update;
};

class Integration : public QObject {
    Q_OBJECT
public:
    explicit Integration(IntegrationOptions options, QObject* parent = nullptr);
    ~Integration() override;

    /// Sets onConfigLoaded, onFeaturesReady and onShutdown of `options`.
    void install(shell::RuntimeOptions& options);

    /// The one time source (null until the wall is built, and when the zone rules are missing).
    time::TimeSource* timeSource() { return time_ ? time_->source() : nullptr; }
    TimeHub* timeHub() { return time_.get(); }
    /// Windows' sleep and wake, to the time source (M-J plan Phase 2): installed with the time source, gone at shutdown.
    shell::PowerEvents* powerEvents() { return power_.get(); }
    LauncherLink* launcher() { return launcher_.get(); }
    HealthMonitor* health() { return health_; }
    /// How many times the wall has looked at the security file (lookAtSecurityFile), by the timer or when asked to: for a test that the timer keeps ONE chain.
    int securityLooks() const { return securityLooks_; }
    ConfigGuard* configGuard() { return guard_; }
    LegacyMigration* legacy() { return legacy_; }
    /// Null until the library is loaded (after the first paint), without zone rules, beside another wall, and after the shutdown began.
    PhoneRemote* phone() { return phone_.get(); }
    /// Null until the healthy signal, and beside another wall.
    UpdateController* updates() { return updates_.get(); }

private:
    ConfigGuard& guardOf(shell::AppRuntime& runtime);
    void onConfigLoaded(shell::AppRuntime& runtime);
    void onFeaturesReady(shell::FeatureHost& host);
    QWidget* buildWall(QWidget* parent);
    void afterFirstPaint(shell::FeatureHost& host);
    void startPhone(shell::FeatureHost& host);
    time::TimeSource* makeTimeSource(const QString& zone);
    void startUpdates(shell::FeatureHost& host);
    /// D8: the wall's row for the last update, from the controller's notice (also the one that ended, or could not be saved: then None).
    void syncUpdateNote();
    void watchFirewall(shell::FeatureHost& host);
    void firewallRuleMade(QPointer<pairing::PairingHub> hub);
    void runDetached(std::function<bool()> work, std::function<void(bool)> done);
    void watchUsb();
    /// UX-B6 (rulings 817, 665): the wall's row for a security file that cannot be read. One look now and one every securityWatchMs; a file that is only busy is read
    /// again at 1, 3, 6 and 10 seconds first (the wait of the forgotten-PIN question), so a file busy at the start never flashes the row; a damaged or newer one is
    /// read once more and said at once. The row goes when the store reads again, with no countdown.
    /// `external`: asked by something that made the store read (not by the timer): it never counts as one of the quiet re-reads, and the timer chain is the same one.
    void lookAtSecurityFile(bool external = false);
    /// What one look at the drives found (made on the worker, read on the UI thread).
    struct UsbFindings {
        bool lookedForMarker = false;
        QStringList markerRoots;                   ///< the drives whose root has a forgotten-PIN name
        QString package, version;                  ///< the package to offer, empty: none
        std::vector<update::UsbRefusal> refused;   ///< `announced` is filled on the UI thread
        bool capped = false;                       ///< a drive held more packages than are looked at
    };
    void onUsb(const QStringList& roots, bool marker);
    void askAboutUsb(UsbFindings found);
    void sayUsbRefusal();
    void showUpdateRefusal(const std::string& code);
    QByteArrayList usbMarks() const;
    void rememberUsbMarks(const QByteArrayList& marks);
    struct UsbPackage { QString path, version; update::ClockHold toldUnder = update::ClockHold::None; };   ///< toldUnder: what the question said
    void stageUsb(const UsbPackage& package);
    void onUpdateChanged();
    void onUsbStagingEnded(const UsbStagingEnd& end);
    void askAboutPin(const QStringList& roots);
    void queuePinQuestion(bool first = false);
    void armPinWait();
    void rereadForPinQuestion();
    void resetPinFromUsb(bool shownUsable);
    void closePinPrompts();
    bool pinQuestionOnItsWay() const;
    void lookForPinStick();
    void askNext();
    void writePairingCode();
    void prepareCrashLog(shell::FeatureHost& host);
    void tellAboutImport(shell::FeatureHost& host);
    void watchSettings(shell::FeatureHost& host);
    QStringList missingForHealth(shell::FeatureHost& host) const;

    IntegrationOptions options_;
    std::unique_ptr<TimeHub> time_;
    std::unique_ptr<shell::PowerEvents> power_;       // after time_: removed from the application before the time source goes
    std::function<QWidget*(QWidget*)> wallFactory_;   // the wall feature's own
    std::unique_ptr<LauncherLink> launcher_;
    std::unique_ptr<library::TodayDuaSource> todaysDua_;
    std::unique_ptr<PhoneRemote> phone_;              // over the runtime's stores: reset by onShutdown, before they go
    std::unique_ptr<UpdateController> updates_;       // the same
    std::unique_ptr<update::ActivityView> activity_;
    std::unique_ptr<UsbWatch> usb_;
    /// `body` is read when the question comes on the screen (ruling 231b: the update text depends on the prayer window at that moment).
    /// `opensOnNo` is read right after it, so the text and the focus are of one reading (of the clock, ruling 763; of the security file for the PIN
    /// question, ruling 759); none: it opens on «نعم».
    struct Question { QString title; std::function<QString()> body; std::function<void()> yes; std::function<bool()> opensOnNo; bool pin; };
    QList<Question> questions_;    ///< USB questions waiting for the one on screen
    bool asking_ = false;
    bool askingPin_ = false;       ///< the question on the screen is the one of the forgotten PIN
    int markerLooks_ = 0;          ///< looks for the marker whose answer is not back yet
    /// Sticks with the marker while the security file is only busy: read again at 1, 3, 6 and 10 seconds, then asked about (rulings 665, 670).
    struct PinWait { QStringList roots; int reads; };
    std::optional<PinWait> pinWait_;
    QTimer pinWaitTimer_;
    QTimer securityTimer_;         ///< the next look at the security file (lookAtSecurityFile)
    int securityLooks_ = 0;        ///< how many looks have been made (a test counts them to see that the timer keeps one chain)
    int securityReads_ = -1;       ///< -1: the file reads; n >= 0: re-reads done since it was first found unreadable (the row waits for kPinRereads of them)
    int pinStickLook_ = 0;         ///< counts the looks for the open card: an answer of an earlier one is dropped
    std::optional<UsbPackage> usbStaging_;   ///< the last package handed to the controller: kept in usbWaiting_ when the answer is "busy"
    std::optional<UsbPackage> usbWaiting_;   ///< confirmed while the update path was busy with something else: staged after it
    QStringList usbPutIn_;                   ///< the roots that arrived while the app was running (the others were in at the start)
    struct UsbRefusalToSay { std::string code; QByteArrayList marks; bool atStart = false; QString root; };
    std::optional<UsbRefusalToSay> usbRefusal_;   ///< waits until no question and no toast that must be read is in its way; dropped when its drive goes
    QString usbRefusalToast_;                     ///< key of the last refusal shown: a good package takes it away
    // children of the window or of the runtime; gone with them, hence QPointer
    QPointer<LegacyMigration> legacy_;
    QPointer<ConfigGuard> guard_;
    QPointer<HealthMonitor> health_;
    QPointer<wall::WallController> controller_;
    QString dataDir_;                      // from onConfigLoaded
    shell::FeatureHost* host_ = nullptr;   // the runtime's; lives as long as the window
    bool painted_ = false;
    bool firewallOk_ = false;      ///< the rule is recorded (or --test-hooks without a record): the phone server may listen
    bool askingFirewall_ = false;
    bool quitting_ = false;        ///< the window is quitting (any exit code)
    bool contentChecked_ = false;
    QStringList wallProblems_;
    QStringList contentProblems_;
    struct Detached {
        explicit Detached(Integration* o) : owner(o) {}
        QMutex m;   // not std::mutex: MinGW's win32 thread model has none
        Integration* owner;
    };
    std::shared_ptr<Detached> detached_ = std::make_shared<Detached>(this);
    /// The USB scan. Last member: destroyed first, it waits for them while every other member still exists, and what
    /// they post to this object is dropped with it.
    QThreadPool workers_;
};

}  // namespace mithnah::integration
