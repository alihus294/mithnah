// The update path of the running app (PHASE7-ORDERS wave 4, commit 3; core/update/README.md "Notes for the Phase 7 wiring"; launcher/README.md
// sections 3, 3b and 7). Also the backend of the settings panel's update rows (settings::UpdateBackend).
//
//   after the healthy signal   read last-result.txt, act on it (update_ledger.h), save, delete it; then look at what is staged
//   online check               only with a feed URL compiled in (MITHNAH_UPDATE_FEED_URL, ruling 129; empty = no request ever) and update.auto on:
//                              at the start and every 24 h. Feed -> package (delta, or the full one after a base-mismatch) -> download -> stage
//   USB                        a verified package on a removable drive is staged after the operator says yes on the wall (usb_prompt in
//                              integration.cpp); it lifts the back-off
//   arming                     once a minute: something staged, not stopped, update.auto on (or the operator asked), at most once per night
//                              (update_ledger.h nightOf), and core/update/quiet_time.h says ApplyNow -> the night is saved, armStagedUpdate,
//                              exit 75. Never without a launcher to apply it, never beside another wall. Why it waits is logged, one line
//                              each time the reason changes (rulings 231c, 432, 433)
//   the last update            (D8) the first start of a newer version, and a rollback, leave one notice in the ledger for a day of the time in which the
//                              wall DRAWS its row (notice(), UpdateDeps::noteDrawn, ruling 815); the settings name a version that failed here
//   weekly restart             after 7 days of uptime (monotonic), in the same quiet window, once per night: exit 76 (decision 4)
//   unset clock                (rulings 567, 641) neither of the two goes by itself while QuietInputs::clock holds; "install now" and «نعم» to a
//                              stick do
//
// Everything that reads or writes the package files (download, verification, staging, the USB scan) runs on one worker thread; the UI thread
// only decides. The worker is cancelled and waited for in the destructor.
//
// What a phone can do here: nothing. No message of remote/server reaches this object (tests: test_int_remote noMessageReaches...).
#pragma once

#include <QElapsedTimer>
#include <QPointer>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "integration/update_ledger.h"
#include "log/logger.h"
#include "mithnah/version.h"
#include "settings/backends.h"
#include "storage/atomic_file.h"
#include "update/crypto.h"
#include "update/http_client.h"
#include "update/package.h"
#include "update/quiet_time.h"

namespace mithnah::integration {

/// The one error code the panel shows for a stopped version (ruling 133): "needs attention"; "check now" lifts it.
constexpr const char* kErrUpdateNeedsAttention = "update.needs_attention";

struct UpdateDeps {
    QString updateDir;        ///< R\update (R: the folder of launcher.exe)
    QString appDir;           ///< the running app's folder: delta base files are hashed here (app\, or app.old\ during a blocked rollback)
    QString stateFile;        ///< <data>\update-state.json
    QString downloadDir;      ///< R\update\downloads: the .mup being fetched, and the last staged one until it is confirmed
    Version installed;
    update::TrustedKeys trusted;
    QString feedUrl;          ///< empty: no online check, ever
    bool allowLoopbackHttp = false;   ///< tests only
    std::function<std::unique_ptr<update::HttpClient>()> http;   ///< null: no online check
    storage::DurableFiles* files = nullptr;
    storage::FileOps* ops = nullptr;
    log::Logger* logger = nullptr;
    const common::Clock* osClock = nullptr;   ///< the raw PC clock, for armStagedUpdate's marker only (the launcher compares with it)
    std::function<std::int64_t()> uptimeMs;    ///< time since Windows started (launcher::LauncherClient::uptimeMs)
    std::function<std::int64_t()> monotonicMs; ///< time since this app started; null: a QElapsedTimer
    std::function<bool()> autoEnabled;         ///< config update.auto
    common::UtcMs buildTime{0};                ///< this app's own build: a staging stamp before it cannot be true (ruling 626)
    /// The time of quietNow (the wall's, correction included), but nothing while it is in Doubt or Unset (ruling 655). It stamps a staging for the 48 h
    /// grace, which is judged by quietNow and only while this has a value too (rulings 626, 642): never `osClock`, which can be years from it.
    /// Null: no stamp and no grace, only the night window.
    std::function<std::optional<common::UtcMs>()> graceNow;
    /// The wall's time and prayer instants now (trigger and stagedAt are filled in here). Nothing: no time source, nothing is armed.
    std::function<std::optional<update::QuietInputs>()> quietNow;
    const update::ActivityView* activity = nullptr;
    /// Ruling 815: the wall draws the update's row now. That is: the row of the shared notice line is the update's (not a restore, security-file or time
    /// warning that takes its place, and not hidden by the time or the prayer times being in doubt), and no overlay (settings, slideshow, a dialog) is open.
    /// The notice's day counts only while this says yes. A screen switched off by hand cannot be seen from here and counts as drawn. Null: always drawn.
    std::function<bool()> noteDrawn;
    std::function<bool()> mayExit;            ///< a launcher supervises this app and it is not beside another wall
    /// What holds the screen when mayExit() says no (an overlay's id, "slideshow", "consent_prompt"); empty when nothing does (no launcher,
    /// beside another wall). Only for the log line of ruling 432; null: no such line.
    std::function<QString()> screenHolder;
    /// For the settings' line about a requested update (UpdateStatus::Wait): can an update be installed here at all (a launcher, not beside
    /// another wall), and are the settings, their own dialogs included, the only thing mayExit() says no for. Null: no such line.
    std::function<bool()> installsHere;
    std::function<bool()> onlySettingsHold;
    std::function<void(int)> exit;            ///< MainWindow::quitNow
    /// Runs `work` off the UI thread; null: one worker thread of this object. Tests run it inline.
    std::function<void(std::function<void()> work)> runAsync;
};

/// How one stageFromUsb() ended (ruling 611): the staging's own answer, which status() cannot give (an older prepared update, or a stopped
/// version, hides it there).
struct UsbStagingEnd {
    bool busy = false;    ///< not a fault: the controller was doing something else and did nothing; ask again when it is free
    std::string code;     ///< why it was refused; empty: prepared (or busy)
    QString asked;        ///< the version the person confirmed
    QString prepared;     ///< the version now prepared, from the signed manifest; empty when refused or busy
};

/// Ruling 231b: `in.now` lies inside a prayer window: update::nearPrayer, the one rule decideQuiet waits by (from kBeforePrayerMs before to
/// kAfterPrayerMs after any prayer in `in.prayers`, both bounds included). Unknown times (an empty list): false, as that rule is skipped then.
bool insidePrayerWindow(const update::QuietInputs& in);

/// The one rule of rulings 700, 750 and 751: a request to install is valid for the hold that was on the screen when it was made (`told`), and for no
/// worse one. No hold at all is better than any; each of the two holds is something else that he was not told.
constexpr bool requestStands(update::ClockHold told, update::ClockHold now) { return now == update::ClockHold::None || now == told; }

class UpdateController final : public settings::UpdateBackend {
    Q_OBJECT
public:
    static constexpr int kTickMs = 60 * 1000;
    static constexpr std::int64_t kCheckEveryMs = 24LL * 3600 * 1000;
    static constexpr std::int64_t kWeeklyRestartMs = 7LL * 24 * 3600 * 1000;
    static constexpr std::int64_t kNoticeSaveMs = 3600LL * 1000;   ///< how much shown time is gathered before it is saved: a quit or a power cut repeats at most that
    /// One look at the notice counts at most this much shown time: a PC that slept, or an app that stalled, between two looks has not shown the row.
    static constexpr std::int64_t kNoticeLookMaxMs = 2 * kTickMs;

    explicit UpdateController(UpdateDeps deps, QObject* parent = nullptr);
    ~UpdateController() override;

    /// A clean quit: saves the shown time of the note that has not been saved yet (one write; nothing when there is no note or under a minute of it).
    void saveShownTime();
    /// After the healthy signal (staging\ belongs to the launcher until then).
    void start();
    /// One look: arm or restart when it is time (the timer calls it every minute; tests call it).
    void tick();
    /// `autoEnabled` answers differently now: the settings' line follows at once (ruling 716), and a check that is due is made
    /// now and not at the next minute (rulings 729, 731).
    void autoEnabledChanged();
    /// The wall's time, or how far it is trusted, may have changed: the settings' line follows at once (ruling 750), and a
    /// request that was made under another hold ends (ruling 751). Nothing is armed here.
    void timeChanged();

    // settings::UpdateBackend
    settings::UpdateStatus status() const override { return status_; }
    void checkNow() override;
    void installNow() override;

    /// A USB package the operator confirmed as `confirmedVersion`: verify and stage it, lifting the back-off; armed at the next quiet moment as
    /// an operator request. A good package of another version is refused (errors::kNotConfirmed) and changes nothing (ruling 617).
    /// Ends in exactly one usbStagingEnded(); "busy" is said inside this call. `toldUnder`: the clock as the question gave it (ruling 700).
    void stageFromUsb(const QString& mupPath, const QString& confirmedVersion, update::ClockHold toldUnder = update::ClockHold::None);

    const UpdateLedger& ledger() const { return ledger_; }
    /// An update was armed (exit 75) or the weekly restart began (exit 76): nothing may change any more in this run.
    bool exiting() const { return exiting_; }
    /// What a package must pass here (for the USB scan): the trusted keys, the installed version, the delta base, bad-versions.txt.
    update::VerifyContext verifyContext() const;
    /// Something is staged and waits for a quiet moment.
    bool staged() const { return stagedVersion_.has_value(); }
    /// Ruling 231b: the wall's time now is inside a prayer window (insidePrayerWindow); an update confirmed now waits until after the prayer.
    /// False without a time source.
    bool insidePrayerWindowNow() const;
    /// QuietInputs::clock now; None without a time source.
    update::ClockHold clockHold() const;

    /// What the wall says about the last update now (D8). Nothing while it could not be saved: it would come back at every start.
    UpdateNotice notice() const { return noticeSaved_ ? ledger_.notice : UpdateNotice::None; }

signals:
    void noticeChanged();
    /// After the status and the ledger are up to date, and before the look online that a wrong base asks for.
    void usbStagingEnded(const UsbStagingEnd& end);

private:
    /// What the worker found; handled on the UI thread.
    struct Outcome {
        enum class Kind { UpToDate, Staged, WrongBase, BadPackage, NotConfirmed, Failed } kind = Kind::Failed;
        QString version;
        std::string code;
        std::optional<QString> confirmed;   ///< from USB: the version the person confirmed. Never written to the ledger.
        // for the log line of a feed check (support and the acceptance steps read it): what the feed offered and what was done
        bool fromFeed = false;
        QString offered;        ///< the feed's version; empty when the feed was not read
        QString package;        ///< "delta" / "full" when one was downloaded
        std::string detail;     ///< the developer message of a skip or an error (never a URL with a secret: the feed URL is public)
        bool verifiedAgain = false;   ///< rulings 668, 659: the version was already staged and staging\ was found intact (update::checkStaged): not rewritten
        std::string damaged;          ///< ... or it was not intact: the check that failed, and the package was staged afresh
    };
    void logCheck(const Outcome& out, bool byOperator) const;
    void check(bool byOperator);
    void checkIfDue();
    void stageFile(const QString& mupPath, const QString& version, bool byOperator, const std::optional<QString>& confirmed = std::nullopt);
    Outcome stageWorker(const QString& mupPath, const QString& version, const std::optional<QString>& confirmed = std::nullopt) const;
    void onOutcome(const Outcome& out, bool byOperator);
    void armIfQuiet(update::ApplyTrigger trigger);
    /// The operator asked for the installation, and the screen told him of this hold.
    void takeArm(update::ClockHold told);
    /// Ends a request that does not stand any more (requestStands); the settings then say why, and the operator asks again.
    void dropOutlivedArm();
    /// Ruling 752: ends a request given for another version than the one staged now, with a log line; the button is offered again.
    void dropArmOfAnotherVersion();
    /// Ends the request, in memory and in the ledger (row 56), with a save when the ledger held one.
    void endRequest();
    settings::UpdateStatus::Wait waitNow() const;
    /// Puts waitNow() into the status; changed() when it is another one.
    void refreshWait();
    /// Ruling 626: the ledger's staging stamp is known, not before this build and not after `now`.
    bool stampCanBeTrue(common::UtcMs now) const;
    void restartIfDue();
    void countNotice();
    /// Takes the whole minutes of shown time into the ledger's noticeMinutes (save() does it, so every write carries them). True when that ended the notice.
    bool takeShownTime();
    void logWait(bool byOperator, const QString& reason);
    std::optional<std::int64_t> tonight() const;
    void readStaged();
    void setPhase(settings::UpdateStatus::Phase phase, const std::string& error = std::string());
    void save();
    void run(std::function<void()> work);
    void post(std::function<void()> fn);
    std::int64_t uptime() const;

    UpdateDeps d_;
    UpdateLedger ledger_;
    settings::UpdateStatus status_;
    std::optional<QString> stagedVersion_;
    settings::UpdateStatus::Phase phaseBefore_ = settings::UpdateStatus::Phase::Idle;   ///< what stageFile wrote "checking" over: a refusal that
    std::string codeBefore_;                                                            ///< changes nothing puts both back (ruling 617)
    QTimer tick_;
    QElapsedTimer started_;
    std::int64_t lastCheckMs_ = -1;
    bool busy_ = false;
    bool operatorArm_ = false;    ///< installNow (or a USB package) waits for a quiet moment
    update::ClockHold armToldUnder_ = update::ClockHold::None;   ///< ... and this is the hold he was told of
    QString armVersion_;          ///< ... and the version it was given for (ruling 752): it arms that version only
    update::ClockHold yesToldUnder_ = update::ClockHold::None;   ///< stageFromUsb's, until its outcome
    bool started__ = false;
    bool exiting_ = false;
    bool lastSaveOk_ = false;
    bool wrongBaseRetried_ = false;
    bool noticeSaved_ = true;
    std::int64_t noticeSeenMs_ = 0;   ///< uptime() of the last look at the notice (countNotice)
    std::int64_t shownMs_ = 0;        ///< shown time not yet taken into the ledger: under an hour, never saved by itself
    bool drawnBefore_ = false;        ///< the row was drawn at the last look: an interval counts only when it was drawn at both ends
    update::ClockHold restartHold_ = update::ClockHold::None;   ///< the weekly restart's last logged hold; apart from lastWait_, which would alternate
    QString lastWait_;            ///< rulings 231c, 433: the last "waiting" line written; a repeat is not written again
    QString refusedLogged_;       ///< ruling 689: the last "not offered" line written; a repeat is not written again
    bool autoOffLogged_ = false;  ///< ruling 432: "auto-update off" once per start
    std::int64_t armedNightLogged_ = -1;   ///< ruling 432: "already armed tonight" once per night
    std::atomic<bool> cancel_{false};
    QThreadPool pool_;
};

}  // namespace mithnah::integration
