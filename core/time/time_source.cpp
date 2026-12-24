#include "time/time_source.h"

#include <utility>

namespace mithnah::time {

using common::ClockReading;
using common::Error;
using common::Status;
using common::UtcMs;

namespace {

// Values read back from the store come from a file: an absurd one (corrupt file) is ignored rather than allowed to overflow.
constexpr std::int64_t kMaxAbsCorrectionMs = 400LL * 366 * common::kMsPerDay;

UtcMs validRangeLow() { return common::utcMsFromUtcFields(common::CivilDateTime{common::CivilDate{common::kMinYear, 1, 1}, 0, 0, 0, 0}); }
UtcMs validRangeHigh() {
    return common::utcMsFromUtcFields(common::CivilDateTime{common::CivilDate{common::kMaxYear, 12, 31}, 23, 59, 59, 999});
}

bool absurd(std::int64_t ms) { return ms < -kMaxAbsCorrectionMs || ms > kMaxAbsCorrectionMs; }
bool absurd(const SavedTime& s) { return absurd(s.correctionMs) || absurd(s.tiedMs.value_or(0)) || absurd(s.zoneDiffMs.value_or(0)); }

/// A time of this run only leaves nothing behind it: the next start drops it and asks anyway (ruling 633).
bool zonesTracked(const SavedTime& s) { return !s.perRun; }

Error clockBeforeBuild() { return Error{"time.clock_before_build", "a time before the build cannot be right"}; }

}  // namespace

SavedTime TimeSource::savedTime() const {
    SavedTime s = store_.saved();
    return absurd(s) ? SavedTime{} : s;
}

bool TimeSource::correctionInDoubt() const { return store_.correctionUnconfirmed() || absurd(store_.saved()); }

std::optional<UtcMs> TimeSource::storedLastSeen() const {
    const std::optional<UtcMs> s = store_.lastSeen();
    if (!s || *s < validRangeLow() || *s > validRangeHigh()) return std::nullopt;
    return s;
}

TimeSource::TimeSource(const common::Clock& clock, Zone zone, UtcMs buildTime, TimeStore& store)
    : clock_(clock), zone_(std::move(zone)), buildTime_(buildTime), store_(store) {}

void TimeSource::setZone(Zone zone) {
    const ClockReading r = readClock();
    SavedTime s = store_.saved();
    const std::int64_t before = zoneDiffMs(r);
    const UtcMs shownBefore = shownUtc(savedTime(), r);
    const common::CivilDateTime wallBefore = zone_.wallAt(shownBefore);
    zone_ = std::move(zone);
    entry_.reset();   // it was typed for the zone before
    // A typed time is a wall hour: the fields on the wall are read again in the new zone, so that the hour he read stays. First of all, and for a time of
    // this run too: item 69's stamp below must see the instant it moved to.
    const bool typed = s.typedAtWall && s.tiedMs && !absurd(s);
    if (typed) {
        const common::Result<WallMapping> m = zone_.fromWall(wallBefore);
        if (m.ok()) *s.tiedMs += common::diffMs(m.value().utc, shownBefore);
        if (!m.ok() || m.value().kind != WallKind::Unique) s.unconfirmed = true;   // no such hour there, or two of them: asked, not guessed
        s.correctionMs = *s.tiedMs - s.zoneDiffMs.value_or(0);
        store_.jumpJudged();   // a file that is read only later still holds the hour of the zone before
    }
    // Item 69: the place was corrected and the time shown moved back with it (a plain, old or typed time; a phone's does not move). The stamp moves back as far,
    // never below the build and never forward, whatever is saved: else the right time would look earlier than a time already shown.
    const std::int64_t moved = common::diffMs(shownUtc(absurd(s) ? SavedTime{} : s, r), shownBefore);
    if (const std::optional<UtcMs> seen = storedLastSeen(); moved < 0 && seen) {
        UtcMs back = common::plusMs(*seen, moved);
        if (back < buildTime_) back = buildTime_;
        if (back < *seen) store_.moveLastSeenBack(back);
    }
    if (!s.zoneDiffMs || absurd(s) || !zonesTracked(s)) {
        if (typed) store_.keep(s, true);
        return;
    }
    *s.zoneDiffMs += zoneDiffMs(r) - before;
    if (s.tiedMs) s.correctionMs = *s.tiedMs - *s.zoneDiffMs;
    store_.keep(s, true);
}

TimeSource::Derived TimeSource::deriveFromOs(const ClockReading& r) const {
    Derived d;
    const common::Result<WallMapping> m = zone_.fromWall(r.wall);
    if (!m.ok()) {
        // The OS handed us impossible fields: fall back to its own UTC rather than inventing one.
        d.osDerivedUtc = r.utc;
        return d;
    }
    const WallMapping& w = m.value();
    d.kind = w.kind;
    d.osDerivedUtc = w.utc;
    // Inside a fall-back overlap the bundled rules allow two instants; the OS offset only picks between them.
    if (w.kind == WallKind::Overlap && r.osOffsetSeconds == w.secondOffsetSeconds && r.osOffsetSeconds != w.offsetSeconds)
        d.osDerivedUtc = w.secondUtc;
    return d;
}

UtcMs TimeSource::shownUtc(const SavedTime& s, const ClockReading& r) const {
    return s.tiedMs ? common::plusMs(r.utc, *s.tiedMs) : common::plusMs(deriveFromOs(r).osDerivedUtc, s.correctionMs);
}

std::int64_t TimeSource::zoneDiffMs(const ClockReading& r) const { return common::diffMs(deriveFromOs(r).osDerivedUtc, r.utc); }

bool TimeSource::windowsZoneMoved(UtcMs before, int osOffsetBefore, const ClockReading& r) const {
    const int windows = r.osOffsetSeconds - osOffsetBefore;
    return windows != 0 && windows != zone_.offsetSecondsAt(r.utc) - zone_.offsetSecondsAt(before);
}

bool TimeSource::onlyTheAppRestarted(UtcMs shown) const {
    const std::optional<UtcMs> seen = storedLastSeen();
    if (!seen) return false;
    const std::int64_t sinceSeen = common::diffMs(shown, *seen);
    const std::int64_t closed = sinceSeen - (lastRead_->monotonicMs - firstReadMs_);
    return sinceSeen <= lastRead_->sinceBootMs && sinceSeen > -kIgnoreBelowMs && closed <= kAppRestartMs;
}

std::optional<std::int64_t> TimeSource::windowsStart(const ClockReading& r) const {
    if (!clock_.judgesJumps() || deriveFromOs(r).osDerivedUtc < buildTime_) return std::nullopt;
    return r.utc.ms - clock_.sinceBootMs();
}

bool TimeSource::setWhileClosed(const SavedTime& s, const ClockReading& r) const {
    const std::optional<std::int64_t> now = windowsStart(r);
    if (!s.windowsStartMs || !now) return false;
    return *now - *s.windowsStartMs >= kIgnoreBelowMs || *now - *s.windowsStartMs <= -kIgnoreBelowMs;
}

void TimeSource::trackZones(const ClockReading& r, bool clockSet) {
    if (clockSet) {
        beforeChangeKnown_ = false;
        if (lastTracked_) lastTracked_->zoneDiffMs = 0;   // what comes to agree now was not seen in one piece
    }
    if (deriveFromOs(r).osDerivedUtc < buildTime_) return;
    if (lastTracked_ && windowsZoneMoved(lastTracked_->utc, lastTracked_->osOffsetSeconds, r)) windowsZoneChanged_ = true;
    const std::int64_t diff = zoneDiffMs(r);
    if (diff != 0) beforeChangeKnown_ = false;
    else if (lastTracked_ && lastTracked_->zoneDiffMs != 0) beforeChangeKnown_ = true;
    lastTracked_ = LastTracked{r.utc, r.osOffsetSeconds, diff};
    SavedTime s = store_.saved();
    if (absurd(s) || s.oldForm() || !zonesTracked(s)) return;
    const bool first = !s.zoneDiffMs;
    const bool changed = !first && *s.zoneDiffMs != diff;
    if (!first && !changed && !s.fromLastRun) return;
    const bool start = s.fromLastRun;
    s.fromLastRun = false;
    bool asks = false;
    if (s.tiedMs) {
        s.zoneDiffMs = diff;
        s.correctionMs = *s.tiedMs - diff;
        const bool differs = s.correctionMs >= kIgnoreBelowMs || s.correctionMs <= -kIgnoreBelowMs;
        asks = start && !s.unconfirmed && clock_.judgesJumps() && differs && (!onlyTheAppRestarted(shownUtc(s, r)) || setWhileClosed(s, r));
        s.windowsStartMs = windowsStart(r);
        if ((changed && start) || asks) s.unconfirmed = true;
        else if (changed && windowsZoneChanged_) s.askNextStart = true;
    } else if (changed && diff == 0) {
        s.unconfirmed = true;   // zoneDiffMs keeps what it was before the change
    } else {
        s.zoneDiffMs = diff;
    }
    store_.keep(s, changed || asks);
}

ClockReading TimeSource::readClock() {
    const ClockReading r = clock_.read();
    const std::int64_t monotonicMs = clock_.monotonicMs();
    const std::int64_t sinceBootMs = clock_.sinceBootMs();
    bool clockSet = false;
    std::int64_t moved = 0;
    if (!lastRead_) firstReadMs_ = monotonicMs;
    if (lastRead_) {
        moved = common::diffMs(r.utc, lastRead_->utc) - (monotonicMs - lastRead_->monotonicMs);
        clockSet = moved >= kIgnoreBelowMs || moved <= -kIgnoreBelowMs;
        // Before the build too, unless the clock was set in between: the rules for that other year say nothing about Windows' zone.
        if (!clockSet && windowsZoneMoved(lastRead_->utc, lastRead_->osOffsetSeconds, r)) windowsZoneChanged_ = true;
    }
    const bool wasPerRun = store_.saved().perRun;
    if (clockSet) store_.endPerRun();
    if (clockSet && clock_.judgesJumps()) entry_.reset();   // a typed time belonged to the clock as it was, also when Windows is set back afterwards
    if (lastRead_) {
        const std::int64_t ticksAhead = (sinceBootMs - lastRead_->sinceBootMs) - (monotonicMs - lastRead_->monotonicMs);
        const bool endsSuspend = resumeSeen_;   // a Resume that came before this pair: this is the first pair judged after it
        if (clockSet && clock_.judgesJumps()) judgeJump(r, moved, ticksAhead, lastRead_->beforeBuild, wasPerRun);
        if (endsSuspend) suspendSeen_ = resumeSeen_ = false;
    }
    lastRead_ = LastRead{r.utc, monotonicMs, sinceBootMs, r.osOffsetSeconds, deriveFromOs(r).osDerivedUtc < buildTime_};
    trackZones(r, clockSet);
    return r;
}

void TimeSource::powerEvent(PowerEvent event) {
    suspendSeen_ = true;
    entry_.reset();   // the monotonic clock may stop in a sleep: a time typed before it would be late
    if (event == PowerEvent::Resume) resumeSeen_ = true;
}

void TimeSource::expectManualSet() {
    if (trustOf(evaluate(clock_.read()).warnings) == TimeTrust::Unset) manualSetExpected_ = true;
}

void TimeSource::judgeJump(const ClockReading& r, std::int64_t stepMs, std::int64_t ticksAheadMs, bool earlierBeforeBuild, bool wasPerRun) {
    // A backward step with the ticks apart is a suspend too, whatever the flag says: it is judged all the same, and asked.
    const bool suspended = suspendSeen_ || ticksAheadMs >= kSuspendTicksMs;
    // Somebody at the wall was sent to set Windows' clock: the set that ends Unset is asked about, even across a sleep. Not the tied branch below: a saved
    // phone's time stays what it is.
    if (stepMs > 0 && earlierBeforeBuild && manualSetExpected_ && deriveFromOs(r).osDerivedUtc >= buildTime_ && trustOf(evaluate(r).warnings) != TimeTrust::Unset) {
        manualSetExpected_ = false;
        SavedTime s = store_.saved();
        if (wasPerRun || absurd(s)) return;   // the question is up already (ruling 613; an absurd value)
        s.unconfirmed = true;
        store_.keep(s, true);
        store_.jumpJudged();
        ClockJump jump;
        jump.stepMs = stepMs;
        jump.number = lastJump_ ? lastJump_->number + 1 : 1;
        jump.outcome = ClockJump::Outcome::Asked;
        lastJump_ = jump;
        if (jumpObserver_) jumpObserver_(jump);
        return;
    }
    const bool asked = suspendSeen_ || ticksAheadMs >= kSuspendTicksMs || ticksAheadMs <= -kSuspendTicksMs;   // silent only after a plain set
    if (stepMs > 0 && (suspended || earlierBeforeBuild)) return;   // a gain across a sleep; leaving Unset
    if (wasPerRun) return;                                         // ended by ruling 613 above, as before
    SavedTime s = store_.saved();
    if (absurd(s)) return;
    ClockJump jump;
    jump.stepMs = stepMs;
    jump.number = lastJump_ ? lastJump_->number + 1 : 1;
    if (s.tiedMs) {
        *s.tiedMs -= stepMs;
        if (absurd(*s.tiedMs)) {   // a step of centuries under a phone's time: not absorbed; said in the log through lastJump() (the app's jump line)
            jump.outcome = ClockJump::Outcome::NotAbsorbed;
            lastJump_ = jump;
            if (jumpObserver_) jumpObserver_(jump);
            return;
        }
        s.correctionMs = *s.tiedMs - s.zoneDiffMs.value_or(0);
        s.windowsStartMs = windowsStart(r);   // seen and dealt with here: the next start must not ask about it
        if (asked) s.unconfirmed = true;
        if (deriveFromOs(r).osDerivedUtc < buildTime_) {   // ruling 546: it now holds for this run only, and leaves no mark (ruling 633)
            s.perRun = true;
            s.askNextStart = false;
        }
        jump.outcome = asked ? ClockJump::Outcome::AbsorbedAsked : ClockJump::Outcome::Absorbed;
        store_.keep(s, true);
        store_.jumpJudged();
    } else if (stepMs >= kPlainJumpAsksMs || stepMs <= -kPlainJumpAsksMs) {
        s.unconfirmed = true;
        jump.outcome = ClockJump::Outcome::Asked;
        store_.keep(s, true);
        store_.jumpJudged();
    } else {
        jump.outcome = ClockJump::Outcome::Logged;
    }
    lastJump_ = jump;
    if (jumpObserver_) jumpObserver_(jump);
}

TimeReading TimeSource::evaluate(const ClockReading& r) const {
    const Derived d = deriveFromOs(r);
    TimeReading out;
    out.osWall = r.wall;
    out.osOffsetSeconds = r.osOffsetSeconds;
    out.osWallKind = d.kind;
    const SavedTime saved = savedTime();
    out.utc = shownUtc(saved, r);
    out.correctionMs = common::diffMs(out.utc, d.osDerivedUtc);
    // What is held for this run only is gone at the next start, which then shows Windows' own wall fields. Compared as times, not by the size of the
    // correction: what counts is whether the wall would change (ruling 603).
    out.lostAtRestart = store_.onlyThisRun() && out.utc != d.osDerivedUtc;
    out.tied = saved.tiedMs.has_value() && !store_.onlyThisRun() && d.osDerivedUtc >= buildTime_;
    out.zoneOffsetSeconds = zone_.offsetSecondsAt(out.utc);
    out.wall = zone_.wallAt(out.utc);

    if (zone_.offsetSecondsAt(d.osDerivedUtc) != r.osOffsetSeconds || d.kind == WallKind::Gap)
        out.warnings |= kTimeWarningOsOffsetDisagrees;
    if (out.utc < buildTime_) out.warnings |= kTimeWarningBeforeBuild;
    const std::optional<UtcMs> seen = storedLastSeen();
    if (seen && common::diffMs(*seen, out.utc) > kLastSeenToleranceMs) out.warnings |= kTimeWarningBeforeLastSeen;
    if (correctionInDoubt()) out.warnings |= kTimeWarningCorrectionUnconfirmed | kTimeWarningBeforeLastSeen;

    switch (trustOf(out.warnings)) {
        case TimeTrust::Unset: out.question = TimeQuestion::BeforeBuild; break;
        case TimeTrust::Doubt: out.question = TimeQuestion::Confirm; break;   // or ZoneChanged, below
        case TimeTrust::Zone:
        case TimeTrust::Trusted: break;
    }
    if (out.question == TimeQuestion::Confirm && saved.unconfirmed && !saved.tiedMs && !saved.oldForm() && saved.zoneDiffMs.value_or(0) != 0 &&
        zoneDiffMs(r) == 0) {
        out.question = TimeQuestion::ZoneChanged;
        if (beforeChangeKnown_ && (*saved.zoneDiffMs >= kIgnoreBelowMs || *saved.zoneDiffMs <= -kIgnoreBelowMs))
            out.wallBeforeChange = zone_.wallAt(common::plusMs(out.utc, *saved.zoneDiffMs));
    }
    const std::int64_t fromWindows = common::diffMs(out.utc, d.osDerivedUtc);
    if (d.osDerivedUtc >= buildTime_ && (fromWindows >= kIgnoreBelowMs || fromWindows <= -kIgnoreBelowMs)) out.windowsWall = zone_.wallAt(d.osDerivedUtc);
    return out;
}

TimeReading TimeSource::read() {
    const ClockReading readNow = readClock();
    const TimeReading out = evaluate(readNow);
    // Never let a suspect clock move the stamp, a zone mismatch under a plain time included (it may run hours ahead, and the right time would look "too
    // early" once the zone is fixed); otherwise advance it, throttled to limit writes. A kept time is right whatever Windows' zone says, and its stamp must
    // not stand still: onlyTheAppRestarted() would take every restart of the app for a PC that was off.
    const std::optional<UtcMs> seen = storedLastSeen();
    if (countsDown(trustOf(out.warnings), out.tied) && (!seen || common::diffMs(out.utc, *seen) >= kLastSeenWriteIntervalMs)) {
        // With the stamp, so that weeks of small steps of Windows' clock do not add up to a set one.
        if (SavedTime s = store_.saved(); s.tiedMs) {
            s.windowsStartMs = windowsStart(readNow);
            store_.keep(s, false);
        }
        (void)store_.setLastSeen(out.utc);  // best effort: a failed write only weakens the next check
    }
    return out;
}

TimeProposal TimeSource::proposeFromPhone(UtcMs phoneUtc) {
    TimeProposal p;
    if (phoneUtc > validRangeHigh()) {
        p.outcome = ProposalOutcome::RejectedOutOfRange;
        return p;
    }
    if (phoneUtc < buildTime_) {
        p.outcome = ProposalOutcome::RejectedBeforeBuild;
        return p;
    }
    p.proposedWall = zone_.wallAt(phoneUtc);
    const ClockReading r = readClock();
    const TimeReading current = evaluate(r);
    const std::int64_t nowMs = clock_.monotonicMs();
    p.deltaMs = common::diffMs(phoneUtc, current.utc);
    if (absurd(common::diffMs(phoneUtc, r.utc)) || absurd(current.correctionMs + p.deltaMs)) {
        p.outcome = ProposalOutcome::RejectedOutOfRange;  // more than 400 years off: not a clock to correct
        return p;
    }
    const bool agrees = p.deltaMs > -kIgnoreBelowMs && p.deltaMs < kIgnoreBelowMs;
    if (agrees && trustOf(current.warnings) != TimeTrust::Doubt) {
        p.outcome = ProposalOutcome::IgnoredSmall;
        return p;
    }
    // A pending proposal older than its lifetime was never answered at the wall: it timed out, which is a decline (README 4.3).
    if (pending_ && nowMs - pending_->receivedMs > kProposalLifetimeMs) decline(pending_->receivedMs + kProposalLifetimeMs, current);
    // No nagging (protocol README 4.3 point 4): for 10 minutes after a decline or timeout (1 minute when the time was not trusted then: the
    // phone may be the only way to put it right), every proposal that would ask at the wall is suppressed, whatever time it proposes and from
    // whichever device.
    if (declined_) {
        if (nowMs - declined_->atMs <= (declined_->trusted ? kDeclineQuietMs : kDeclineQuietUntrustedMs)) {
            p.outcome = ProposalOutcome::Suppressed;
            return p;
        }
        declined_.reset();
    }
    p.outcome = ProposalOutcome::NeedsConfirmation;
    p.id = nextProposalId_++;
    p.ackOnly = agrees;
    pending_ = Pending{p.id, phoneUtc, nowMs, p.ackOnly};
    return p;
}

Status TimeSource::confirmProposal(std::uint64_t id) {
    if (!pending_) return Error{"time.no_pending_proposal", "nothing to confirm"};
    if (pending_->id != id) return Error{"time.proposal_mismatch", "a newer proposal replaced this one"};
    const ClockReading r = readClock();
    const std::int64_t nowMs = clock_.monotonicMs();
    const std::int64_t age = nowMs - pending_->receivedMs;
    if (age > kProposalLifetimeMs) {   // timed out at receipt + 60 s (README 4.3)
        decline(pending_->receivedMs + kProposalLifetimeMs, evaluate(r));
        return Error{"time.proposal_expired", "proposal too old to apply"};
    }
    const UtcMs phoneNow = common::plusMs(pending_->phoneUtc, age);
    if (pending_->ackOnly) {   // the phone agreed with the time shown: that time is confirmed, not the phone's
        const TimeReading shown = evaluate(r);
        const std::int64_t apart = common::diffMs(phoneNow, shown.utc);
        if (apart <= -kIgnoreBelowMs || apart >= kIgnoreBelowMs) {   // Windows' clock was set meanwhile: the phone never agreed with this time
            decline(nowMs, shown);
            return Error{"time.proposal_expired", "the time shown has changed since the phone agreed with it"};
        }
        const Status saved = saveShownTime(r, true);
        if (!saved.ok()) return saved;  // the proposal stays pending
        timeConfirmed();
        return {};
    }
    // From Windows' time as it is now, not as it was when the phone asked: somebody may have set it in between.
    // The confirmed time is trusted from now on: the last-seen stamp goes to it, even backwards (a clock that ran far into the
    // future must not leave every correct time looking "too early" forever), in the same write as the correction.
    const Status saved = saveTied(phoneNow, r, false);
    if (!saved.ok()) return saved;  // not confirmed; the proposal stays pending
    timeConfirmed();
    return {};
}

void TimeSource::decline(std::int64_t atMs, const TimeReading& now) {
    if (pending_) declined_ = Declined{atMs, trustOf(now.warnings) == TimeTrust::Trusted};
    pending_.reset();
}

void TimeSource::discardProposal() { decline(clock_.monotonicMs(), evaluate(readClock())); }

Status TimeSource::saveTied(UtcMs now, const ClockReading& r, bool typedAtWall) {
    SavedTime s;
    s.typedAtWall = typedAtWall;
    s.windowsStartMs = windowsStart(r);
    s.tiedMs = common::diffMs(now, r.utc);
    s.perRun = deriveFromOs(r).osDerivedUtc < buildTime_;
    s.zoneDiffMs = zoneDiffMs(r);
    s.correctionMs = *s.tiedMs - *s.zoneDiffMs;
    s.askNextStart = zonesTracked(s) && windowsZoneChanged_;
    return store_.confirmTime(s, now);
}

Status TimeSource::savePlain(const ClockReading& r) {
    SavedTime s;
    const UtcMs windows = deriveFromOs(r).osDerivedUtc;
    s.zoneDiffMs = zoneDiffMs(r);
    s.askNextStart = windowsZoneChanged_;
    return store_.confirmTime(s, windows);
}

Status TimeSource::saveShownTime(const ClockReading& r, bool byPhone) {
    const UtcMs now = evaluate(r).utc;
    if (now < buildTime_) return clockBeforeBuild();
    const SavedTime s = savedTime();
    return s.tiedMs || s.oldForm() ? saveTied(now, r, s.typedAtWall && !byPhone) : savePlain(r);
}

Status TimeSource::acknowledgeClock() {
    const ClockReading r = readClock();
    if (trustOf(evaluate(r).warnings) == TimeTrust::Unset) return clockBeforeBuild();  // nothing changes: a pending phone proposal is the way out
    const Status saved = saveShownTime(r, false);
    if (!saved.ok()) return saved;  // not confirmed; the proposal stays pending
    timeConfirmed();  // ruling 7: the operator at the wall has just stated the time
    return {};
}

Status TimeSource::useWindowsTime() {
    const ClockReading r = readClock();
    if (deriveFromOs(r).osDerivedUtc < buildTime_) return clockBeforeBuild();
    const Status saved = savePlain(r);
    if (!saved.ok()) return saved;
    timeConfirmed();
    return {};
}

WallEntryAnswer TimeSource::beginWallEntry(const common::CivilDateTime& wall) {
    entry_.reset();   // whatever comes of this one, the one before it is no longer what the man means
    WallEntryAnswer out;
    const auto refuse = [&out](WallRefusal why) {
        out.refusal = why;
        return out;
    };
    const common::Result<WallMapping> m = zone_.fromWall(wall);
    if (!m.ok()) return refuse(WallRefusal::Invalid);
    if (m.value().kind == WallKind::Gap) return refuse(WallRefusal::NoSuchTime);   // fromWall() would shift it: nobody typed that time
    const ClockReading r = readClock();
    HeldEntry e;
    e.utc = m.value().utc;
    e.twice = m.value().kind == WallKind::Overlap;
    // Windows' offset says which of the two it is only when Windows knows the season: with a dead battery it is the offset of another year.
    if (e.twice && deriveFromOs(r).osDerivedUtc >= buildTime_ && r.osOffsetSeconds == m.value().secondOffsetSeconds && r.osOffsetSeconds != m.value().offsetSeconds)
        e.utc = m.value().secondUtc;
    if (e.utc < buildTime_) return refuse(WallRefusal::BeforeBuild);
    if (e.utc > validRangeHigh() || absurd(common::diffMs(e.utc, r.utc))) return refuse(WallRefusal::OutOfRange);
    e.id = nextEntryId_++;
    e.osUtc = r.utc;
    e.monotonicMs = clock_.monotonicMs();
    e.sinceBootMs = clock_.sinceBootMs();
    entry_ = e;
    out.entry = viewOf(e.utc, r);
    return out;
}

std::optional<UtcMs> TimeSource::entryUtc(const ClockReading& r) const {
    if (!entry_) return std::nullopt;
    const std::int64_t age = clock_.monotonicMs() - entry_->monotonicMs;
    const std::int64_t bootAge = clock_.sinceBootMs() - entry_->sinceBootMs;
    if (age < 0 || age > kWallEntryLifetimeMs || bootAge - age >= kWallEntrySleepMs) return std::nullopt;
    // Windows' clock against the monotonic one: a sleep neither tick shows, or somebody set Windows and looks at another time now
    const std::int64_t moved = common::diffMs(r.utc, entry_->osUtc) - age;
    if (clock_.judgesJumps() && (moved >= kIgnoreBelowMs || moved <= -kIgnoreBelowMs)) return std::nullopt;
    return common::plusMs(entry_->utc, age);
}

WallEntry TimeSource::viewOf(UtcMs now, const ClockReading& r) const {
    WallEntry v;
    v.id = entry_->id;
    v.wall = zone_.wallAt(now);
    const std::optional<UtcMs> seen = storedLastSeen();
    v.olderThanLastSeen = seen && common::diffMs(*seen, now) > kLastSeenToleranceMs;
    v.thisRunOnly = deriveFromOs(r).osDerivedUtc < buildTime_;
    v.twice = entry_->twice;
    return v;
}

std::optional<WallEntry> TimeSource::wallEntry() const {
    const ClockReading r = clock_.read();
    const std::optional<UtcMs> now = entryUtc(r);
    if (!now) return std::nullopt;
    return viewOf(*now, r);
}

Status TimeSource::setTimeAtWall(std::uint64_t id) {
    const ClockReading r = readClock();   // first: a set clock seen by this reading voids the entry
    const std::optional<UtcMs> now = entryUtc(r);
    if (!now || entry_->id != id || *now < buildTime_ || absurd(common::diffMs(*now, r.utc)))
        return Error{"time.no_pending_proposal", "no typed time waits for this answer"};
    const Status saved = saveTied(*now, r, true);
    if (!saved.ok()) return saved;   // nothing changed; the entry is still held
    timeConfirmed();
    return {};
}

void TimeSource::timeConfirmed() {
    pending_.reset();
    declined_.reset();
    entry_.reset();
}

}  // namespace mithnah::time
