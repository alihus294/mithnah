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

Error clockBeforeBuild() { return Error{"time.clock_before_build", "a time before the build cannot be right"}; }

}  // namespace

std::int64_t TimeSource::storedCorrection() const {
    const std::int64_t c = store_.correctionMs();
    return (c < -kMaxAbsCorrectionMs || c > kMaxAbsCorrectionMs) ? 0 : c;
}

bool TimeSource::correctionInDoubt() const { return store_.correctionUnconfirmed() || store_.correctionMs() != storedCorrection(); }

std::optional<UtcMs> TimeSource::storedLastSeen() const {
    const std::optional<UtcMs> s = store_.lastSeen();
    if (!s || *s < validRangeLow() || *s > validRangeHigh()) return std::nullopt;
    return s;
}

TimeSource::TimeSource(const common::Clock& clock, Zone zone, UtcMs buildTime, TimeStore& store)
    : clock_(clock), zone_(std::move(zone)), buildTime_(buildTime), store_(store) {}

void TimeSource::setZone(Zone zone) { zone_ = std::move(zone); }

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

ClockReading TimeSource::readClock() {
    const ClockReading r = clock_.read();
    const std::int64_t monotonicMs = clock_.monotonicMs();
    if (lastRead_) {
        const std::int64_t moved = common::diffMs(r.utc, lastRead_->utc) - (monotonicMs - lastRead_->monotonicMs);
        if (moved >= kIgnoreBelowMs || moved <= -kIgnoreBelowMs) store_.endPerRun();
    }
    lastRead_ = LastRead{r.utc, monotonicMs};
    return r;
}

TimeReading TimeSource::evaluate(const ClockReading& r) const {
    const Derived d = deriveFromOs(r);
    TimeReading out;
    out.osWall = r.wall;
    out.osOffsetSeconds = r.osOffsetSeconds;
    out.osWallKind = d.kind;
    out.correctionMs = storedCorrection();
    out.utc = common::plusMs(d.osDerivedUtc, out.correctionMs);
    // What is held for this run only is gone at the next start, which then shows Windows' own wall fields. Compared as times, not by the size of the
    // correction: what counts is whether the wall would change (ruling 603).
    out.lostAtRestart = store_.onlyThisRun() && out.utc != d.osDerivedUtc;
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
        case TimeTrust::Doubt: out.question = TimeQuestion::Confirm; break;
        case TimeTrust::Zone:
        case TimeTrust::Trusted: break;
    }
    const std::int64_t fromWindows = common::diffMs(out.utc, d.osDerivedUtc);
    if (d.osDerivedUtc >= buildTime_ && (fromWindows >= kIgnoreBelowMs || fromWindows <= -kIgnoreBelowMs)) out.windowsWall = zone_.wallAt(d.osDerivedUtc);
    return out;
}

TimeReading TimeSource::read() {
    const TimeReading out = evaluate(readClock());
    // Never let a suspect clock move the stamp, a zone mismatch included (it may run hours ahead, and the right time would look "too early"
    // once the zone is fixed); otherwise advance it, throttled to limit writes.
    const std::optional<UtcMs> seen = storedLastSeen();
    if (trustOf(out.warnings) == TimeTrust::Trusted && (!seen || common::diffMs(out.utc, *seen) >= kLastSeenWriteIntervalMs)) {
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
    const std::int64_t resulting = current.correctionMs + p.deltaMs;
    if (resulting < -kMaxAbsCorrectionMs || resulting > kMaxAbsCorrectionMs) {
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
        const Status saved = saveShownTime(r);
        if (!saved.ok()) return saved;  // the proposal stays pending
        pending_.reset();
        declined_.reset();
        return {};
    }
    // From Windows' time as it is now, not as it was when the phone asked: somebody may have set it in between.
    // The confirmed time is trusted from now on: the last-seen stamp goes to it, even backwards (a clock that ran far into the
    // future must not leave every correct time looking "too early" forever), in the same write as the correction.
    const UtcMs windows = deriveFromOs(r).osDerivedUtc;
    const Status saved = saveCorrection(common::diffMs(phoneNow, windows), windows);
    if (!saved.ok()) return saved;  // nothing changed; the proposal stays pending
    pending_.reset();
    declined_.reset();
    return {};
}

void TimeSource::decline(std::int64_t atMs, const TimeReading& now) {
    if (pending_) declined_ = Declined{atMs, trustOf(now.warnings) == TimeTrust::Trusted};
    pending_.reset();
}

void TimeSource::discardProposal() { decline(clock_.monotonicMs(), evaluate(readClock())); }

Status TimeSource::saveCorrection(std::int64_t correctionMs, UtcMs windows) {
    return store_.confirmTime(correctionMs, common::plusMs(windows, correctionMs), windows < buildTime_);
}

Status TimeSource::saveShownTime(const ClockReading& r) {
    const std::int64_t correction = storedCorrection();
    const UtcMs windows = deriveFromOs(r).osDerivedUtc;
    const UtcMs now = common::plusMs(windows, correction);
    if (now < buildTime_) return clockBeforeBuild();
    return correctionInDoubt() ? saveCorrection(correction, windows) : store_.setLastSeen(now);
}

Status TimeSource::acknowledgeClock() {
    const ClockReading r = readClock();
    if (trustOf(evaluate(r).warnings) == TimeTrust::Unset) return clockBeforeBuild();  // nothing changes: a pending phone proposal is the way out
    pending_.reset();
    declined_.reset();  // ruling 7: the operator at the wall has just stated the time
    return saveShownTime(r);
}

Status TimeSource::useWindowsTime() {
    const UtcMs windows = deriveFromOs(readClock()).osDerivedUtc;
    if (windows < buildTime_) return clockBeforeBuild();
    const Status saved = saveCorrection(0, windows);
    if (!saved.ok()) return saved;
    pending_.reset();
    declined_.reset();
    return {};
}

}  // namespace mithnah::time
