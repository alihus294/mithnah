#include "integration/update_controller.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QRegularExpression>

#include <algorithm>

#include "launcher/client/exit_codes.h"
#include "update/arming.h"
#include "update/feed.h"
#include "update/package.h"
#include "update/resumable_download.h"
#include "update/staging.h"
#include "update/update_errors.h"

namespace mithnah::integration {

namespace {

using Phase = settings::UpdateStatus::Phase;
namespace E = update::errors;

constexpr const char* kKeptPackage = "staged.mup";   ///< the last package staged, kept until its version is confirmed (to stage it again)

QString versionText(const Version& v) { return QString::fromStdString(versionToString(v)); }

/// The launcher's word for a result, as last-result.txt writes it (core/update/staging.cpp, readApplyResult).
QString resultWord(update::ApplyResult::Kind k) {
    using K = update::ApplyResult::Kind;
    switch (k) {
        case K::Confirmed: return QStringLiteral("confirmed");
        case K::RolledBack: return QStringLiteral("rolled-back");
        case K::Rejected: return QStringLiteral("rejected");
        case K::BaseMismatch: return QStringLiteral("base-mismatch");
        case K::Postponed: return QStringLiteral("postponed");
    }
    return QStringLiteral("-");
}

/// An error of the package itself (not of this PC, the network or the version policy): the file is deleted and counted.
bool isBadPackage(const std::string& code) {
    return code != E::kIo && code != E::kCancelled && code != E::kNotNewer && code != E::kBadVersion && code != E::kWrongBase && code != E::kNoTrustedKey &&
           code != E::kOpenFailed && code != E::kTransport && code != E::kHttpStatus && code != E::kUrlRefused && code != E::kBadFeed &&
           code != E::kNoPackage && code != E::kNotConfirmed;
}

/// Ruling 673: the finished downloads (<version>-full.mup, <version>-delta.mup) of versions that are not newer than `installed`. Any other name stays.
void removeInstalledPackages(const QString& dir, const Version& installed) {
    static const QRegularExpression ours(QStringLiteral("\\A([0-9.]+)-(?:full|delta)\\.mup\\z"));
    for (const QString& name : QDir(dir).entryList(QDir::Files)) {
        const QRegularExpressionMatch m = ours.match(name);
        Version v;
        if (m.hasMatch() && parseVersion(m.captured(1).toStdString(), &v) && compareVersions(v, installed) <= 0) QFile::remove(QDir(dir).filePath(name));
    }
}

storage::Verdict anyJson(const QByteArray& b) { return parseLedger(b) ? storage::Verdict::Intact : storage::Verdict::Corrupt; }

}  // namespace

UpdateController::UpdateController(UpdateDeps deps, QObject* parent) : UpdateBackend(parent), d_(std::move(deps)) {
    started_.start();
    pool_.setMaxThreadCount(1);
    tick_.setInterval(kTickMs);
    connect(&tick_, &QTimer::timeout, this, [this] { tick(); });
    status_.currentVersion = versionText(d_.installed);
    status_.phase = Phase::Idle;
}

UpdateController::~UpdateController() {
    cancel_ = true;
    pool_.waitForDone();
}

std::int64_t UpdateController::uptime() const { return d_.monotonicMs ? d_.monotonicMs() : started_.elapsed(); }

void UpdateController::run(std::function<void()> work) {
    busy_ = true;
    if (d_.runAsync) d_.runAsync(std::move(work));
    else pool_.start(std::move(work));
}

void UpdateController::post(std::function<void()> fn) {
    QPointer<UpdateController> self(this);
    QMetaObject::invokeMethod(this, [self, fn = std::move(fn)] {
        if (self) fn();
    }, Qt::QueuedConnection);
}

void UpdateController::setPhase(Phase phase, const std::string& error) {
    status_.failedVersion = ledger_.failedVersion;
    // CR-2 B1: while the version is stopped (arming or staging), every resting state says so: after a restart, after a failed or offline
    // check, with a package still staged. Only work in progress shows itself; "check now" and a confirmed USB package clear the counts.
    if (ledger_.needsAttention() && phase != Phase::Checking && phase != Phase::Downloading) {
        phase = Phase::Failed;
        status_.phase = phase;
        status_.errorCode = kErrUpdateNeedsAttention;
        status_.version = stagedVersion_ ? *stagedVersion_ : QString();
        status_.wait = waitNow();
        emit changed();
        return;
    }
    status_.phase = phase;
    status_.errorCode = error;
    status_.version = stagedVersion_ ? *stagedVersion_ : QString();
    status_.wait = waitNow();
    emit changed();
}

// D12: the line that takes the button's place once the operator has asked. It must be true: "close the settings, within a minute" only when they are
// the one thing in the way. The prayer window and the tracker come first, as closing the settings does not end those.
settings::UpdateStatus::Wait UpdateController::waitNow() const {
    using Wait = settings::UpdateStatus::Wait;
    if (status_.phase != Phase::Ready || exiting_) return Wait::None;
    // Ruling 725: a process that cannot install (no launcher) says so before every other reason, asked for or not; no hook wired: no such line
    if (d_.installsHere && !d_.installsHere()) return Wait::NotHere;
    if (!d_.installsHere || !d_.quietNow || !d_.activity) return Wait::None;
    const auto in = d_.quietNow();
    if (!in) return Wait::None;
    if (!operatorArm_) {   // R9: nobody has asked yet, and it does not go by itself
        if (in->clock == update::ClockHold::Unset) return Wait::ClockUnset;
        if (in->clock == update::ClockHold::LostAtRestart) return Wait::ClockLostAtRestart;
        return d_.autoEnabled && d_.autoEnabled() ? Wait::None : Wait::AutoOff;   // ruling 716: armIfQuiet never goes by itself then
    }
    if (insidePrayerWindow(*in) || d_.activity->trackerOpen()) return Wait::AfterPrayer;
    return d_.onlySettingsHold && d_.onlySettingsHold() ? Wait::CloseSettings : Wait::None;
}

void UpdateController::refreshWait() {
    const settings::UpdateStatus::Wait now = waitNow();
    if (now == status_.wait) return;
    status_.wait = now;
    emit changed();
}

void UpdateController::save() {
    const bool ended = takeShownTime();   // also without a file to write: the ledger in memory is what notice() reads
    if (d_.files) {
        const common::Status s = d_.files->writeDurable(d_.stateFile, renderLedger(ledger_), anyJson);
        if (!s.ok() && d_.logger) d_.logger->warning(QStringLiteral("update"), QStringLiteral("state not saved: %1").arg(QString::fromStdString(s.error().code)));
        lastSaveOk_ = s.ok();
        if (lastSaveOk_ && !noticeSaved_) {
            noticeSaved_ = true;
            emit noticeChanged();
        }
    }
    if (ended) emit noticeChanged();
}

// A clean quit (the app's aboutToQuit): the shown time not yet saved goes to disk, so that a PC used less than an hour a day still ends the note. One write, and
// only when there is a note and at least a whole minute of unsaved shown time; a power cut still repeats up to an hour.
void UpdateController::saveShownTime() {
    if (notice() == UpdateNotice::None || shownMs_ < 60000) return;
    save();
}

void UpdateController::readStaged() {
    const std::optional<QString> before = stagedVersion_;
    // Ruling 689: a staged version the launcher would refuse (not newer than this one, or barred) is not offered and not armed; staging\ stays as it
    // is (ruling 855 Q3), the launcher throws it away at its next start. Said once per run and version.
    std::string refused;
    const auto r = update::readStagedFor(d_.updateDir, d_.installed, &refused);
    stagedVersion_.reset();
    if (r.ok() && r.value()) stagedVersion_ = versionText(r.value()->version);
    if (!refused.empty()) {
        const auto raw = update::readStaged(d_.updateDir);
        const QString line = QStringLiteral("staged %1 not offered: %2")
                                 .arg(raw.ok() && raw.value() ? versionText(raw.value()->version) : QStringLiteral("-"), QString::fromStdString(refused));
        if (line != refusedLogged_ && d_.logger) d_.logger->warning(QStringLiteral("update"), line);
        refusedLogged_ = line;
    }
    if (stagedVersion_ != before) lastWait_.clear();   // ruling 433: a package staged or discarded: its wait is logged afresh
    dropArmOfAnotherVersion();
}

void UpdateController::dropArmOfAnotherVersion() {
    if (!operatorArm_ || !stagedVersion_ || *stagedVersion_ == armVersion_) return;
    if (d_.logger)
        d_.logger->warning(QStringLiteral("update"),
                           QStringLiteral("operator request dropped %1: another version staged (%2)").arg(armVersion_.isEmpty() ? QStringLiteral("-") : armVersion_, *stagedVersion_));
    endRequest();
}

void UpdateController::endRequest() {
    operatorArm_ = false;
    armVersion_.clear();
    if (ledger_.requestVersion.isEmpty()) return;
    ledger_.forgetRequest();
    save();
}

// Rulings 231c, 432, 433: support must see why a staged update has not gone yet. armIfQuiet runs every minute, so a line is written only when
// it differs from the previous one (warning: the app log keeps warnings and above only).
void UpdateController::logWait(bool byOperator, const QString& reason) {
    const QString line = QStringLiteral("waiting %1 (%2): %3")
                             .arg(stagedVersion_.value_or(QString()), byOperator ? QStringLiteral("operator") : QStringLiteral("scheduled"), reason);
    if (line == lastWait_) return;
    lastWait_ = line;
    if (d_.logger) d_.logger->warning(QStringLiteral("update"), line);
}

void UpdateController::start() {
    if (started__) return;
    started__ = true;
    bool known = false;
    if (d_.files) {
        const auto r = d_.files->readDurable(d_.stateFile, anyJson);
        if (r.ok()) {
            if (auto l = parseLedger(r.value().bytes)) {
                ledger_ = *l;
                known = true;
            }
        }
    }
    const UpdateLedger onDisk = ledger_;
    readStaged();
    // Ruling 672 for a ledger of 1.0.3 or older, whose stamp names no version: it was taken with `version` (update_controller.cpp of 1.0.3, the Staged
    // outcome writes both in one save), so it is that version's only while that version is the one staged now. Anything else, a newer version renamed
    // onto staging\ before the ledger was saved included, drops the stamp: the reading errs only towards "no grace" (ruling 855).
    if (ledger_.stampVersionMissing) {
        ledger_.stampVersionMissing = false;
        if (ledger_.stagedAtMs >= 0 && stagedVersion_ && *stagedVersion_ == ledger_.version) ledger_.stagedVersion = ledger_.version;
        else ledger_.stagedAtMs = -1;
    }
    noteRunning(ledger_, d_.installed, known);   // before the result: a rollback has the last word
    ResultAction action = ResultAction::None;
    bool trialOver = false;   // the launcher has confirmed this very version
    const auto result = update::readApplyResult(d_.updateDir);
    if (result) {
        const QString asked = ledger_.requestVersion;
        const update::ClockHold askedUnder = ledger_.requestHold;
        // A file that could not be deleted is read again at every start: already applied, it does not end a request saved after it (row 56)
        const bool readBefore = resultAlreadyApplied(onDisk, *result);
        action = applyResult(ledger_, *result, d_.installed);
        if (readBefore) {
            ledger_.requestVersion = asked;
            ledger_.requestHold = askedUnder;
        } else if (!asked.isEmpty() && d_.logger) {
            // Ruling 861: a request the result ends says so, so that support can tell why an asked install did not come
            d_.logger->warning(QStringLiteral("update"), QStringLiteral("operator request ended result=%1").arg(resultWord(result->kind)));
        }
        trialOver = action == ResultAction::Updated && result->version == versionText(d_.installed);
        if (d_.logger)
            // the launcher's verdict on the last update, for support: warning, the app log keeps warnings and above only
            d_.logger->warning(QStringLiteral("update"), QStringLiteral("last result %1 %2 count=%3 -> %4")
                                                          .arg(result->version, result->reason)
                                                          .arg(result->count)
                                                          .arg(static_cast<int>(action)));
    }
    // Row 56 (rulings 717, 855 Q1): a request saved by an earlier run stands again for its version only (applyResult has ended it if the launcher
    // answered). Its hold is judged at the first tick (dropOutlivedArm), its quiet moment as a fresh one's.
    // Ruling 862: a process that cannot install leaves a saved request untouched (not restored, so neither dropped nor rewritten).
    const bool here = !d_.installsHere || d_.installsHere();
    if (here && !ledger_.requestVersion.isEmpty()) {
        if (stagedVersion_ && *stagedVersion_ == ledger_.requestVersion) {
            operatorArm_ = true;
            armVersion_ = ledger_.requestVersion;
            armToldUnder_ = ledger_.requestHold;
        } else {
            // what is there, as the launcher would take it: another version, one it would refuse (barred, not newer: "not offered"), or nothing
            std::string refused;
            (void)update::readStagedFor(d_.updateDir, d_.installed, &refused);
            const QString why = stagedVersion_    ? QStringLiteral("another version staged (%1)").arg(*stagedVersion_)
                                : !refused.empty() ? QStringLiteral("not offered (%1)").arg(QString::fromStdString(refused))
                                                   : QStringLiteral("nothing staged");
            if (d_.logger) d_.logger->warning(QStringLiteral("update"), QStringLiteral("operator request dropped %1: %2").arg(ledger_.requestVersion, why));
            ledger_.forgetRequest();
        }
    }
    noticeSaved_ = ledger_.notice == onDisk.notice && ledger_.noticeMinutes == onDisk.noticeMinutes;
    // a first run writes nothing (the ledger comes with the first update, and names this version then)
    if (result || (known && !(ledger_ == onDisk))) save();
    // only once the decision is on disk: the file is the launcher's only record of it
    if (result && lastSaveOk_) QFile::remove(QDir(d_.updateDir).filePath(QString::fromLatin1(update::kLastResultFile)));
    noticeSeenMs_ = uptime();
    readStaged();
    const QString kept = QDir(d_.downloadDir).filePath(QLatin1String(kKeptPackage));
    switch (action) {
        case ResultAction::Updated:
            if (!stagedVersion_) QFile::remove(kept);   // else it is the copy of the next update, staged before this result was read
            if (trialOver) removeInstalledPackages(d_.downloadDir, d_.installed);
            setPhase(stagedVersion_ ? Phase::Ready : Phase::UpToDate);
            break;
        case ResultAction::NeedsAttention: setPhase(Phase::Failed, kErrUpdateNeedsAttention); break;
        case ResultAction::StageAgain:
            if (QFileInfo::exists(kept)) stageFile(kept, ledger_.version, false);
            else check(false);
            break;
        case ResultAction::TakeFull: check(false); break;
        default: setPhase(stagedVersion_ ? Phase::Ready : Phase::Idle); break;
    }
    tick_.start();
    checkIfDue();
}

void UpdateController::tick() {
    if (exiting_) return;
    countNotice();
    dropOutlivedArm();
    armIfQuiet(operatorArm_ ? update::ApplyTrigger::OperatorRequest : update::ApplyTrigger::Scheduled);
    if (exiting_) return;
    refreshWait();
    restartIfDue();
    checkIfDue();
}

// Ruling 731: the one decision to look online without being asked, at the start, every minute and when the switch is turned on. check() notes the
// time as it begins, so a try that fails (no network) counts for the day like any other.
void UpdateController::checkIfDue() {
    if (exiting_ || busy_ || !d_.autoEnabled || !d_.autoEnabled()) return;
    if (lastCheckMs_ < 0 || uptime() - lastCheckMs_ >= kCheckEveryMs) check(false);
}

void UpdateController::autoEnabledChanged() {
    if (exiting_) return;
    refreshWait();
    checkIfDue();   // only this step of tick(): a change in the settings must not arm or restart
}

void UpdateController::timeChanged() {
    if (exiting_) return;
    dropOutlivedArm();
    refreshWait();
}

void UpdateController::checkNow() {
    operatorRetry(ledger_);
    save();
    if (busy_) return;
    const QString kept = QDir(d_.downloadDir).filePath(QLatin1String(kKeptPackage));
    // staged packages thrown away by the launcher are staged again from the kept copy
    if (!stagedVersion_ && !ledger_.version.isEmpty() && ledger_.discards == 0 && QFileInfo::exists(kept) && !ledger_.fullOnly && d_.feedUrl.isEmpty()) {
        stageFile(kept, ledger_.version, true);
        return;
    }
    if (!d_.feedUrl.isEmpty() && d_.http) {
        check(true);
        return;
    }
    setPhase(stagedVersion_ ? Phase::Ready : Phase::Idle);
}

void UpdateController::installNow() {
    // Rulings 703, 750: the press counts for the reason the settings showed. If the clock's hold is another one by now, or has ended, no request is
    // taken: the line says it now, and the next press is made under it. (For a request made before: requestStands.)
    using Wait = settings::UpdateStatus::Wait;
    using Hold = update::ClockHold;
    dropOutlivedArm();
    const Hold shown = status_.wait == Wait::ClockUnset ? Hold::Unset : status_.wait == Wait::ClockLostAtRestart ? Hold::LostAtRestart : Hold::None;
    if (operatorArm_ || clockHold() == shown) takeArm(operatorArm_ ? armToldUnder_ : shown);
    if (!operatorArm_) {
        refreshWait();
        return;
    }
    operatorRetry(ledger_);
    save();
    armIfQuiet(update::ApplyTrigger::OperatorRequest);
    if (!exiting_) refreshWait();
}

void UpdateController::takeArm(update::ClockHold told) {
    // Ruling 862: where nothing can install (no launcher) no request is taken and none is saved, by any path; a request saved by an earlier process
    // stays as it is. Under the launcher the staged version then goes by the scheduled rules, never "at the opening" (855 Q8).
    if (d_.installsHere && !d_.installsHere()) {
        if (d_.logger) d_.logger->warning(QStringLiteral("update"), QStringLiteral("operator request not taken: this process cannot install"));
        return;
    }
    operatorArm_ = true;
    armToldUnder_ = told;
    armVersion_ = stagedVersion_.value_or(QString());   // ruling 752: the version on the screen when he asked
    // Row 56: kept in the ledger, so that a restart before the quiet moment does not lose it (a request naming no version is not kept)
    const UpdateLedger before = ledger_;
    ledger_.requestVersion = armVersion_;
    ledger_.requestHold = armVersion_.isEmpty() ? update::ClockHold::None : told;
    if (!(ledger_ == before)) save();
    dropOutlivedArm();   // the clock may have gone while the package was checked, or since the settings showed it
}

void UpdateController::dropOutlivedArm() {
    if (!operatorArm_) return;
    const update::ClockHold now = clockHold();
    if (requestStands(armToldUnder_, now)) return;
    const QString why = now == update::ClockHold::Unset ? QStringLiteral("clock_unset") : QStringLiteral("clock_lost_at_restart");
    if (d_.logger)
        d_.logger->warning(QStringLiteral("update"),
                           QStringLiteral("operator request dropped %1: %2, it was made before the screen said so").arg(stagedVersion_.value_or(QString()), why));
    endRequest();
}

void UpdateController::stageFromUsb(const QString& mupPath, const QString& confirmedVersion, update::ClockHold toldUnder) {
    if (busy_) {
        UsbStagingEnd end;
        end.busy = true;
        end.asked = confirmedVersion;
        emit usbStagingEnded(end);
        return;
    }
    yesToldUnder_ = toldUnder;
    // the back-off is lifted once the package has passed (a bad one is counted like a bad download)
    stageFile(mupPath, QString(), true, confirmedVersion);
}

void UpdateController::check(bool byOperator) {
    if (busy_ || d_.feedUrl.isEmpty() || !d_.http) return;
    lastCheckMs_ = uptime();
    setPhase(Phase::Checking);
    const UpdateLedger ledger = ledger_;
    const UpdateDeps& d = d_;
    std::atomic<bool>* cancel = &cancel_;
    const QString url = d.feedUrl;
    const QString requested = operatorArm_ ? armVersion_ : QString();   // ruling 855 Q4: the version a standing request is for
    run([this, ledger, url, byOperator, cancel, requested, &d] {
        Outcome out;
        out.fromFeed = true;
        const auto finish = [&] { post([this, out, byOperator] { onOutcome(out, byOperator); }); };
        std::unique_ptr<update::HttpClient> client = d.http();
        const auto json = update::fetchSmall(*client, url, update::kMaxFeedBytes, d.allowLoopbackHttp);
        const auto sig = json.ok() ? update::fetchSmall(*client, url + QStringLiteral(".sig"), 64, d.allowLoopbackHttp) : common::Result<QByteArray>(json.error());
        if (!sig.ok()) {
            out.code = sig.error().code;
            out.detail = sig.error().message;
            return finish();
        }
        const auto feed = update::parseSignedFeed(json.value(), sig.value(), d.trusted);
        if (!feed.ok()) {
            out.code = feed.error().code;
            out.detail = feed.error().message;
            return finish();
        }
        const QString newest = versionText(feed.value().version);
        out.offered = newest;
        const bool fullOnly = ledger.fullOnly && ledger.version == newest;
        const auto pkg = update::choosePackage(feed.value(), d.installed, update::readBadVersions(d.updateDir),
                                               fullOnly ? update::DeltaPolicy::FullOnly : update::DeltaPolicy::PreferDelta);
        if (!pkg.ok()) {
            out.kind = pkg.error().code == E::kNoPackage ? Outcome::Kind::UpToDate : Outcome::Kind::Failed;
            out.code = pkg.error().code;
            out.detail = pkg.error().message;
            return finish();
        }
        out.version = newest;
        out.package = pkg.value().kind == update::PackageKind::Delta ? QStringLiteral("delta") : QStringLiteral("full");
        // The version staged now, as the launcher would take it (ruling 689), read here on the worker.
        const auto onDisk = update::readStagedFor(d.updateDir, d.installed);
        const std::optional<Version> stagedNow = onDisk.ok() && onDisk.value() ? std::optional<Version>(onDisk.value()->version) : std::nullopt;
        // Ruling 752: the staged version never goes back, whoever looks (a stick's newer version is not overtaken by an older one from the feed).
        if (stagedNow && compareVersions(feed.value().version, *stagedNow) < 0) {
            out.kind = Outcome::Kind::UpToDate;
            out.package.clear();
            out.detail = "staged " + versionToString(*stagedNow) + " is newer than offered " + newest.toStdString();
            return finish();
        }
        // Ruling 855 Q4: while a request stands for the staged version, the automatic check does not replace it, even by a newer one. "Check now" may,
        // and the request is then dropped with its log line (dropArmOfAnotherVersion).
        if (!byOperator && stagedNow && !requested.isEmpty() && versionText(*stagedNow) == requested && newest != requested) {
            out.kind = Outcome::Kind::UpToDate;
            out.package.clear();
            out.detail = "an operator request stands for " + requested.toStdString();
            return finish();
        }
        if (ledger.version == newest && ledger.stopStaging() && !byOperator) {
            out.code = kErrUpdateNeedsAttention;
            out.detail = "this version is stopped until the operator checks again";
            return finish();
        }
        QDir().mkpath(d.downloadDir);
        update::DownloadTarget target;
        target.url = pkg.value().url;
        target.size = pkg.value().size;
        target.sha512 = pkg.value().sha512;
        target.finalPath = QDir(d.downloadDir).filePath(newest + (pkg.value().kind == update::PackageKind::Delta ? QStringLiteral("-delta.mup") : QStringLiteral("-full.mup")));
        target.partPath = target.finalPath + QStringLiteral(".part");
        update::DownloadOptions o;
        o.allowLoopbackHttp = d.allowLoopbackHttp;
        o.cancel = cancel;
        Outcome staged;
        // Rulings 668, 659, 855 Q10 ("not staging again"): the version staged now, as the launcher would take it (ruling 689), read here on the worker.
        // Only an automatic check may keep it; "check now" stages afresh as before (ruling 659).
        std::string damaged;
        const bool sameStaged = !byOperator && stagedNow && versionText(*stagedNow) == newest;
        for (bool again = false;; again = true) {
            const auto got = update::downloadResumable(*client, target, o);
            if (!got.ok()) {
                out.code = got.error().code;
                out.detail = got.error().message;
                return finish();
            }
            if (sameStaged && !again) {
                update::VerifyContext ctx;
                ctx.trusted = d.trusted;
                ctx.installed = d.installed;
                ctx.installedAppDir = d.appDir;
                ctx.cancel = cancel;
                const update::StagedCheck intact = update::checkStaged(target.finalPath, ctx, d.updateDir);
                if (intact.intact) {
                    staged.kind = Outcome::Kind::Staged;
                    staged.version = newest;
                    staged.verifiedAgain = true;
                    break;
                }
                damaged = intact.why;
            }
            staged = stageWorker(target.finalPath, newest);
            // Ruling 669: a file kept from an earlier download that cannot be staged is fetched anew, once. Not for a delta that does not fit:
            // the same bytes fit no better, and the full package is asked for instead. Nor when only this PC's disk refused (ruling 688): the
            // file is the feed's own, and the next check stages it without a download.
            const bool fileMayBeWrong = staged.kind != Outcome::Kind::Staged && staged.kind != Outcome::Kind::WrongBase && staged.code != E::kCancelled &&
                                        staged.code != E::kIo;
            if (again || !fileMayBeWrong || got.value().requests > 0) break;
            QFile::remove(target.finalPath);
        }
        staged.fromFeed = true;
        staged.offered = out.offered;
        staged.package = out.package;
        staged.damaged = damaged;
        out = staged;
        finish();
    });
}

UpdateController::Outcome UpdateController::stageWorker(const QString& mupPath, const QString& version, const std::optional<QString>& confirmed) const {
    // runs on the worker: verification, extraction and flushing block
    Outcome out;
    out.version = version;
    out.confirmed = confirmed;
    std::optional<Version> expected;
    if (confirmed) {
        expected = Version{};
        if (!parseVersion(confirmed->toStdString(), &*expected)) {   // no version, so nothing can be the confirmed one
            out.kind = Outcome::Kind::NotConfirmed;
            out.code = E::kNotConfirmed;
            return out;
        }
    }
    update::VerifyContext ctx;
    ctx.trusted = d_.trusted;
    ctx.installed = d_.installed;
    ctx.installedAppDir = d_.appDir;
    ctx.cancel = &cancel_;
    const auto staged = update::stagePackage(mupPath, ctx, d_.updateDir, d_.ops ? *d_.ops : storage::platformFileOps(), expected);
    if (staged.ok()) {
        out.kind = Outcome::Kind::Staged;
        out.version = versionText(staged.value().version);
        const QString kept = QDir(d_.downloadDir).filePath(QLatin1String(kKeptPackage));
        if (QFileInfo(mupPath).absoluteFilePath() != QFileInfo(kept).absoluteFilePath()) {
            QDir().mkpath(d_.downloadDir);
            QFile::remove(kept);
            if (!QFile::copy(mupPath, kept)) QFile::remove(kept);
        }
        return out;
    }
    out.code = staged.error().code;
    if (out.code == E::kWrongBase) out.kind = Outcome::Kind::WrongBase;
    else if (out.code == E::kNotConfirmed) out.kind = Outcome::Kind::NotConfirmed;
    else if (isBadPackage(out.code)) out.kind = Outcome::Kind::BadPackage;
    return out;
}

void UpdateController::stageFile(const QString& mupPath, const QString& version, bool byOperator, const std::optional<QString>& confirmed) {
    if (busy_) return;
    phaseBefore_ = status_.phase;
    codeBefore_ = status_.errorCode;
    setPhase(Phase::Checking);
    const bool own = mupPath.startsWith(d_.downloadDir);
    run([this, mupPath, version, byOperator, own, confirmed] {
        Outcome out = stageWorker(mupPath, version, confirmed);
        // a package that fails its own manifest is deleted where it is ours (a USB stick is never written to)
        if (out.kind == Outcome::Kind::BadPackage && own) QFile::remove(mupPath);
        post([this, out, byOperator] { onOutcome(out, byOperator); });
    });
}

void UpdateController::logCheck(const Outcome& out, bool byOperator) const {
    if (!d_.logger || !out.fromFeed) return;
    using K = Outcome::Kind;
    QString result;
    switch (out.kind) {
        case K::UpToDate: result = QStringLiteral("skipped"); break;
        case K::Staged: result = QStringLiteral("staged"); break;
        case K::WrongBase: result = QStringLiteral("wrong_base"); break;
        case K::BadPackage:
        case K::NotConfirmed: result = QStringLiteral("refused"); break;
        case K::Failed: result = QStringLiteral("failed"); break;
    }
    QString line = QStringLiteral("event=update.check by=%1 installed=%2 offered=%3 result=%4")
                       .arg(byOperator ? QStringLiteral("operator") : QStringLiteral("auto"), versionText(d_.installed),
                            out.offered.isEmpty() ? QStringLiteral("-") : out.offered, result);
    if (!out.package.isEmpty()) line += QStringLiteral(" package=") + out.package;
    if (out.verifiedAgain) line += QStringLiteral(" again=verified");   // after "result=staged": tools/ci/rehearsal.py staged_rx still matches
    if (!out.code.empty()) line += QStringLiteral(" code=") + QString::fromStdString(out.code);
    if (!out.detail.empty()) line += QStringLiteral(" why=\"") + QString::fromStdString(out.detail) + QLatin1Char('"');
    // warning, every outcome: the app log keeps warnings and above only (AppRuntime's logLevel), and this line is what support and the
    // acceptance steps read. One line a day (or per "check now").
    d_.logger->warning(QStringLiteral("update"), line);
}

void UpdateController::onOutcome(const Outcome& out, bool byOperator) {
    busy_ = false;
    logCheck(out, byOperator);
    if (!out.damaged.empty() && d_.logger) {   // ruling 659 (b): what staging\'s check found is said; staged afresh, or why not
        const std::string& why = out.damaged;
        // only these three say that staging\ itself is wrong; a refused kept package or a cancelled check says nothing about it
        const bool damaged = why == "descriptor" || why == "files" || why.rfind("hash ", 0) == 0;
        const QString what = out.kind == Outcome::Kind::Staged ? QStringLiteral("staged afresh") : QStringLiteral("not staged afresh: ") + QString::fromStdString(out.code);
        d_.logger->warning(QStringLiteral("update"), QStringLiteral("staged %1 %2: %3 (%4)")
                                                         .arg(out.version, damaged ? QStringLiteral("damaged") : QStringLiteral("not checked"), what,
                                                              QString::fromStdString(why)));
    }
    bool lookOnline = false;
    using K = Outcome::Kind;
    switch (out.kind) {
        case K::UpToDate:
            readStaged();
            setPhase(stagedVersion_ ? Phase::Ready : Phase::UpToDate);
            break;
        case K::Staged: {
            // Ruling 659: the feed offers the waiting version again at every start and every day, and it is staged again (which repairs a damaged
            // staging\ before the launcher meets it). That is not a new wait: else a wall switched off every night never reaches 48 hours.
            // Ruling 672: "again" is the version the stamp was taken for, kept in the ledger, so that a restart (and a power cut before the save) does not
            // hand one version's stamp to another.
            const bool again = !out.version.isEmpty() && ledger_.stagedVersion == out.version;
            readStaged();
            lastWait_.clear();   // ruling 433: the same version staged again logs its wait again
            if (ledger_.version != out.version) {
                ledger_.version = out.version;
                ledger_.buildsCut = ledger_.discards = ledger_.badDownloads = 0;
                ledger_.fullOnly = false;
            }
            const std::optional<common::UtcMs> stamp = d_.graceNow ? d_.graceNow() : std::nullopt;   // ruling 626; nothing in Doubt and Unset
            if (!again) {
                ledger_.stagedAtMs = stamp ? stamp->ms : -1;
                ledger_.stagedVersion = stamp ? out.version : QString();
            } else if (stamp && !stampCanBeTrue(*stamp)) {
                ledger_.stagedAtMs = stamp->ms;
            }
            if (byOperator) {
                operatorRetry(ledger_);
                // While the clock is held only an explicit yes is a request: «نعم» to the stick, or the install button. "Check now" prepares the
                // update and no more: under an unset clock no prayer holds it back, and a restart may lose the time shown (R9, ruling 567).
                if (out.confirmed) takeArm(yesToldUnder_);
                else if (clockHold() == update::ClockHold::None) takeArm(update::ClockHold::None);
            }
            save();
            setPhase(Phase::Ready);
            break;
        }
        case K::WrongBase:
            ledger_.version = out.version.isEmpty() ? ledger_.version : out.version;
            ledger_.fullOnly = true;
            save();
            setPhase(Phase::Failed, out.code);
            if (!wrongBaseRetried_) {
                wrongBaseRetried_ = true;
                lookOnline = true;
            }
            break;
        case K::BadPackage: {
            const bool stop = countBadDownload(ledger_, out.version);
            save();
            if (d_.logger) d_.logger->warning(QStringLiteral("update"), QStringLiteral("package refused (%1): deleted, %2 in a row").arg(QString::fromStdString(out.code)).arg(ledger_.badDownloads));
            setPhase(Phase::Failed, stop ? std::string(kErrUpdateNeedsAttention) : out.code);
            break;
        }
        case K::NotConfirmed:   // ruling 617: nothing changes, neither the ledger nor the operator's request
            readStaged();
            if (stagedVersion_) setPhase(Phase::Ready);
            else if (phaseBefore_ == Phase::Ready) setPhase(Phase::Idle);   // the prepared update went meanwhile
            else setPhase(phaseBefore_, codeBefore_);
            break;
        case K::Failed:
            readStaged();
            if (stagedVersion_ && out.code != kErrUpdateNeedsAttention) setPhase(Phase::Ready);
            else setPhase(Phase::Failed, out.code);
            break;
    }
    if (out.confirmed) {
        UsbStagingEnd end;
        end.code = out.code;
        end.asked = *out.confirmed;
        if (out.kind == K::Staged) end.prepared = out.version;
        emit usbStagingEnded(end);
    }
    if (lookOnline) check(byOperator);
}

update::VerifyContext UpdateController::verifyContext() const {
    update::VerifyContext ctx;
    ctx.trusted = d_.trusted;
    ctx.installed = d_.installed;
    ctx.installedAppDir = d_.appDir;
    ctx.badVersions = update::readBadVersions(d_.updateDir);
    return ctx;
}

bool insidePrayerWindow(const update::QuietInputs& in) { return update::nearPrayer(in.now, in.prayers); }

bool UpdateController::insidePrayerWindowNow() const {
    if (!d_.quietNow) return false;
    const auto in = d_.quietNow();
    return in && insidePrayerWindow(*in);
}

std::optional<std::int64_t> UpdateController::tonight() const {
    if (!d_.quietNow) return std::nullopt;
    const auto in = d_.quietNow();
    if (!in) return std::nullopt;
    return nightOf(in->localNow.date.y, in->localNow.date.m, in->localNow.date.d, in->localNow.hour);
}

update::ClockHold UpdateController::clockHold() const {
    const auto in = d_.quietNow ? d_.quietNow() : std::nullopt;
    return in ? in->clock : update::ClockHold::None;
}

bool UpdateController::stampCanBeTrue(common::UtcMs now) const {
    return ledger_.stagedAtMs >= 0 && ledger_.stagedAtMs >= d_.buildTime.ms && ledger_.stagedAtMs <= now.ms;
}

void UpdateController::armIfQuiet(update::ApplyTrigger trigger) {
    if (!stagedVersion_ || busy_ || exiting_) return;
    const bool byOperator = trigger == update::ApplyTrigger::OperatorRequest;
    if (!byOperator && ledger_.stopArming()) return;
    if (!byOperator && (!d_.autoEnabled || !d_.autoEnabled())) {
        // ruling 432: once per start, never per tick
        if (!autoOffLogged_) {
            autoOffLogged_ = true;
            logWait(false, QStringLiteral("auto-update off"));
        }
        return;
    }
    if (!d_.mayExit || !d_.mayExit()) {
        // ruling 432: the operator (or the slideshow) holds the screen; no line when it is only the missing launcher or another wall
        const QString holder = d_.screenHolder ? d_.screenHolder() : QString();
        if (!holder.isEmpty()) logWait(byOperator, QStringLiteral("screen_in_use ") + holder);
        return;
    }
    if (!d_.quietNow || !d_.activity) return;
    std::optional<update::QuietInputs> in = d_.quietNow();
    if (!in) return;
    const std::int64_t night = nightOf(in->localNow.date.y, in->localNow.date.m, in->localNow.date.d, in->localNow.hour);
    if (!byOperator && night == ledger_.lastArmNight) {   // one arming per quiet window
        if (armedNightLogged_ != night) {   // ruling 432: once per night
            armedNightLogged_ = night;
            logWait(false, QStringLiteral("already armed tonight"));
        }
        return;
    }
    in->trigger = trigger;
    // Ruling 626: a stamp after now or before this build cannot be true (1.0.2 and older wrote Windows' own clock): unknown, so no grace.
    // Rulings 642, 655: nor while the present time is in Doubt or Unset (a lost correction puts `now` on another clock than the stamp).
    const bool counts = d_.graceNow && d_.graceNow().has_value();
    // Ruling 672: and only the stamp of the version that is staged now.
    if (counts && stampCanBeTrue(in->now) && ledger_.stagedVersion == *stagedVersion_) in->stagedAt = common::UtcMs{ledger_.stagedAtMs};
    const update::QuietDecision q = update::decideQuiet(*in, *d_.activity);
    if (q.verdict != update::QuietVerdict::ApplyNow) {
        logWait(byOperator, QString::fromStdString(q.reason));   // ruling 231c
        return;
    }
    // Ruling 752: what is staged is read again before anything is armed; another version than the one this decision was for (and, for a request,
    // than the one he asked for) arms nothing now: the request is dropped, the settings follow, and the next tick decides afresh.
    {
        const std::optional<QString> decidedFor = stagedVersion_;
        readStaged();
        if (stagedVersion_ != decidedFor) {
            setPhase(stagedVersion_ ? Phase::Ready : Phase::Idle);
            return;
        }
        if (byOperator && !operatorArm_) return;   // dropped by readStaged
    }
    lastWait_.clear();
    // the night first: a start that comes back without applying must not arm again tonight. Row 56: and the request is consumed in the same durable
    // save, so that it never arms again after a failed or postponed apply (it bypasses the one-arming-per-night rule and stopArming).
    ledger_.lastArmNight = night;
    ledger_.forgetRequest();
    save();
    if (!lastSaveOk_) return;
    const auto armed =
        update::armStagedUpdate(d_.updateDir, d_.osClock ? *d_.osClock : common::systemClock(), d_.uptimeMs ? d_.uptimeMs() : 0, d_.installed);
    if (!armed.ok()) {
        if (d_.logger) d_.logger->warning(QStringLiteral("update"), QStringLiteral("not armed: %1").arg(QString::fromStdString(armed.error().code)));
        return;
    }
    // warning: the app log keeps warnings and above only, and this is the line that says why the app went away
    if (d_.logger) d_.logger->warning(QStringLiteral("update"), QStringLiteral("armed %1 (%2): exit %3").arg(*stagedVersion_, QString::fromStdString(q.reason), QString::number(launcher::kExitApplyUpdate)));
    exiting_ = true;
    operatorArm_ = false;
    d_.exit(launcher::kExitApplyUpdate);
}

// Ruling 815. The monotonic clock, not the PC's clock, which may be wrong or be set while the notice shows; and only the time in which the row is DRAWN
// (d_.noteDrawn), because a note that ran out behind a time warning, under the settings or the slideshow has told nobody. An interval counts when the row
// was drawn at both of its looks (a minute apart: never more shown time than there was), at most kNoticeLookMaxMs of it. The shown time is gathered here and
// taken into the ledger, in whole minutes, by save(): an hour of it, or what is left of the day, makes a write, and any other write carries what there is.
void UpdateController::countNotice() {
    const std::int64_t now = uptime();
    const std::int64_t since = std::clamp<std::int64_t>(now - noticeSeenMs_, 0, kNoticeLookMaxMs);
    noticeSeenMs_ = now;
    if (notice() == UpdateNotice::None) {   // nothing to count for, and nothing to save: noticeMinutes is 0 then, which would pass the threshold below at every look
        shownMs_ = 0;                       // whatever was gathered belonged to a notice that is gone
        drawnBefore_ = false;
        return;
    }
    const bool drawn = !d_.noteDrawn || d_.noteDrawn();
    if (drawn && drawnBefore_) shownMs_ += since;
    drawnBefore_ = drawn;
    if (shownMs_ >= std::min(kNoticeSaveMs, ledger_.noticeMinutes * std::int64_t(60000))) save();
}

bool UpdateController::takeShownTime() {
    const int minutes = static_cast<int>(shownMs_ / 60000);
    if (ledger_.notice == UpdateNotice::None || minutes <= 0) return false;
    shownMs_ -= minutes * std::int64_t(60000);
    if (!noticeRan(ledger_, minutes)) return false;
    shownMs_ = 0;
    return true;
}

void UpdateController::restartIfDue() {
    if (exiting_ || uptime() < kWeeklyRestartMs) return;
    if (!d_.mayExit || !d_.mayExit() || !d_.quietNow || !d_.activity) return;
    std::optional<update::QuietInputs> in = d_.quietNow();
    if (!in) return;
    const std::int64_t night = nightOf(in->localNow.date.y, in->localNow.date.m, in->localNow.date.d, in->localNow.hour);
    if (night == ledger_.lastArmNight) return;
    in->trigger = update::ApplyTrigger::Scheduled;
    in->stagedAt.reset();   // no 48 h grace: only the 02:00-03:30 window
    const update::QuietDecision q = update::decideQuiet(*in, *d_.activity);
    if (in->clock != restartHold_) {   // one line each time it changes; the other waits of the weekly restart are not logged
        restartHold_ = in->clock;
        const bool unset = in->clock == update::ClockHold::Unset;
        if (in->clock != update::ClockHold::None && d_.logger)
            d_.logger->warning(QStringLiteral("update"), QStringLiteral("weekly restart waiting: %1").arg(unset ? QStringLiteral("clock_unset") : QStringLiteral("clock_lost_at_restart")));
    }
    if (q.verdict != update::QuietVerdict::ApplyNow) return;
    ledger_.lastArmNight = night;
    save();
    if (!lastSaveOk_) return;
    if (d_.logger) d_.logger->warning(QStringLiteral("update"), QStringLiteral("weekly restart: exit %1").arg(launcher::kExitRestart));
    exiting_ = true;
    d_.exit(launcher::kExitRestart);
}

}  // namespace mithnah::integration
