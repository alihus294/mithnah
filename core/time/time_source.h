// The application's notion of "now" (docs/rebuild/spec/DIRECTOR-VERDICT.md, "Time model"; Phase 2 ruling 12).
//  - The OS wall clock is the truth: it is what the caretaker sees on the taskbar and can fix. UTC is derived from the OS wall
//    fields with the BUNDLED zone rules (never the OS zone database).
//  - The OS offset is never trusted over the bundled rules. It is compared with them (warning on disagreement) and, inside a
//    fall-back overlap, used only to choose between the two instants the bundled rules allow (otherwise the repeated hour would
//    run backwards every autumn and raise false warnings).
//  - Dead CMOS battery: a derived instant earlier than the build time, or earlier than the last-seen stamp, raises a warning.
//  - A paired phone may propose a correction (time.sync). It never applies by itself: under 2 minutes it is ignored (in Doubt: see below); phone time
//    earlier than the build time is rejected; otherwise it becomes a pending proposal that changes nothing until the wall
//    confirms it (a key press at the wall, wired by the app). The confirmed correction is an app-level offset added to the
//    derived UTC and persisted through the injected TimeStore; the Windows clock is not changed (that needs elevation).
//
// How far a reading can be trusted (M-G5 plan 1.1, rulings 377, 378 and 549): trustOf(TimeReading::warnings), the one place that derives it. The
// wall, the settings, the phone's page and the quiet window all take it from there. The first row that matches wins:
//   Unset    kTimeWarningBeforeBuild                    certainly wrong. acknowledgeClock() refuses ("time.clock_before_build"), and so does
//                                                       useWindowsTime() while Windows' own time is before the build; only a phone time confirmed at the wall, or fixing Windows, ends it.
//   Doubt    kTimeWarningBeforeLastSeen and/or          perhaps wrong. acknowledgeClock(), or a phone proposal confirmed at the wall, ends it.
//            kTimeWarningCorrectionUnconfirmed
//   Zone     kTimeWarningOsOffsetDisagrees              Windows' zone is not the mosque's; only Windows can fix it.
//   Trusted  none                                       the only state that may be called confirmed, and the only one that moves the last-seen stamp.
// What a phone sees of it: in Doubt a phone time within 2 minutes is not "ignored" but asks at the wall (TimeProposal::ackOnly; on the wire
// "wall_confirm"), and after a decline or timeout the wall stays quiet for 1 minute instead of 10 unless the reading was Trusted.
//
// The timers of a proposal (ruling 554). This file owns their lengths, kProposalLifetimeMs, kDeclineQuietMs and kDeclineQuietUntrustedMs: whoever
// needs one (remote/server) takes it from here and never writes the number again. They run on Clock::monotonicMs(), never on the OS clock, which is
// the thing being corrected: setting Windows forward or back neither ends nor prolongs them. A confirmed proposal sets the wall to the phone's
// time plus the time that has passed since (what the panel shows), wherever Windows' clock went meanwhile.
// QtCore-free logic; the clock and the store are injected. Namespace mithnah::time.
#pragma once

#include "common/civil_date.h"
#include "common/clock.h"
#include "common/result.h"
#include "time/zone.h"

#include <cstdint>
#include <optional>

namespace mithnah::time {

/// A correction of this size or more is kept at a restart, but never without asking (ruling 378): a PC clock that is a day or more off may be
/// off by something else the next time it starts.
inline constexpr std::int64_t kDoubtCorrectionMs = common::kMsPerDay;

/// What a saved correction is worth at the next start. The one rule for every TimeStore.
struct ReloadedCorrection {
    std::int64_t ms = 0;
    bool unconfirmed = false;   ///< the operator is asked (Doubt)
};
/// `perRun`: confirmed while Windows' own time was before the build (mostly a dead clock battery). It held for that run only, because the battery
/// resets the clock again: it is dropped (ruling 377, R-c), but never silently. While Windows is before the build, that date speaks first (Unset).
/// A clock that was only behind passes the build while the PC is off, and then nothing but the question says that a correction is missing.
constexpr ReloadedCorrection correctionAfterReload(std::int64_t savedMs, bool perRun) {
    if (perRun) return {0, true};
    return {savedMs, savedMs >= kDoubtCorrectionMs || savedMs <= -kDoubtCorrectionMs};
}

/// Persistence seam for the values the time source keeps across restarts. Which file (and how it is written) is decided
/// by the persistence module; this module only defines the interface.
class TimeStore {
public:
    virtual ~TimeStore() = default;
    virtual std::optional<common::UtcMs> lastSeen() const = 0;
    virtual common::Status setLastSeen(common::UtcMs t) = 0;
    /// Confirmed app-level correction in milliseconds, added to the UTC derived from the OS wall clock. 0 = none.
    virtual std::int64_t correctionMs() const = 0;
    virtual common::Status setCorrectionMs(std::int64_t ms) = 0;
    /// correctionMs() may not be the last confirmed one (the file was lost, damaged or cannot be read): the wall must say so until the
    /// operator confirms the time (phase 7 ruling 97). A successful setCorrectionMs() or confirmTime() ends it.
    virtual bool correctionUnconfirmed() const { return false; }
    /// The confirmed time lives only in this run, whatever the reason: it was confirmed with `perRun`, or it could not be saved and is held in
    /// memory (a newer app's file). False when nothing was confirmed. Pure on purpose: a store that said nothing would let an update restart
    /// the app and lose the time.
    virtual bool onlyThisRun() const = 0;
    /// Somebody has set Windows' clock: a correction confirmed with `perRun` ends now as it would at the next start (correctionAfterReload());
    /// anything else is left alone. It is on the disk before this returns, so that an older app after a rollback does not add it to the repaired
    /// clock; if it cannot be written it has ended all the same and is written with the next flush (ruling 614). Pure on purpose: a store that did
    /// nothing would let the wall add years to a Windows that has just been set right.
    virtual void endPerRun() = 0;
    /// The operator confirmed the time `now`, shown with `correctionMs`: both are saved in ONE write, so they can never disagree after a power
    /// cut. `perRun`: see correctionAfterReload(). On failure nothing changes. Pure on purpose: a store that forgot the correction here would
    /// lose it silently.
    virtual common::Status confirmTime(std::int64_t correctionMs, common::UtcMs now, bool perRun) = 0;
};

/// In-memory store (tests; also a fallback when nothing is persisted).
class MemoryTimeStore final : public TimeStore {
public:
    std::optional<common::UtcMs> lastSeen() const override { return lastSeen_; }
    common::Status setLastSeen(common::UtcMs t) override {
        if (failWrites) return common::Status::failure("store.write_failed", "simulated");
        lastSeen_ = t;
        ++lastSeenWrites;
        return {};
    }
    std::int64_t correctionMs() const override { return correctionMs_; }
    common::Status setCorrectionMs(std::int64_t ms) override {
        if (failWrites) return common::Status::failure("store.write_failed", "simulated");
        correctionMs_ = ms;
        perRun_ = false;
        unconfirmed_ = false;
        return {};
    }
    bool correctionUnconfirmed() const override { return unconfirmed_; }
    common::Status confirmTime(std::int64_t correctionMs, common::UtcMs now, bool perRun) override {
        if (failWrites) return common::Status::failure("store.write_failed", "simulated");
        correctionMs_ = correctionMs;
        lastSeen_ = now;
        ++lastSeenWrites;
        perRun_ = perRun;
        unconfirmed_ = false;
        return {};
    }
    void endPerRun() override {
        if (perRun_) reload();
    }
    /// What the next start of the app would find (the file store's rule).
    void reload() {
        const ReloadedCorrection c = correctionAfterReload(correctionMs_, perRun_);
        correctionMs_ = c.ms;
        unconfirmed_ = unconfirmed_ || c.unconfirmed;
        perRun_ = false;
    }
    bool onlyThisRun() const override { return perRun_; }
    bool failWrites = false;
    int lastSeenWrites = 0;

private:
    std::optional<common::UtcMs> lastSeen_;
    std::int64_t correctionMs_ = 0;
    bool perRun_ = false;
    bool unconfirmed_ = false;
};

/// Warning bits of a TimeReading.
enum TimeWarning : unsigned {
    kTimeWarningNone = 0,
    kTimeWarningOsOffsetDisagrees = 1u << 0,  ///< Windows' offset differs from the bundled rules at this instant
    kTimeWarningBeforeBuild = 1u << 1,        ///< the derived time is earlier than this build was made (dead CMOS battery)
    kTimeWarningBeforeLastSeen = 1u << 2,     ///< the derived time is earlier than a time this PC has already shown
    /// The confirmed correction was lost, so the time may be off by it. Always raised TOGETHER with kTimeWarningBeforeLastSeen: every screen that
    /// asks the operator to check the clock does so for this one too, whether or not it knows the bit.
    kTimeWarningCorrectionUnconfirmed = 1u << 3,
};

/// How far the time can be trusted: the table at the top of this file.
enum class TimeTrust { Trusted, Zone, Doubt, Unset };

/// A bit this function does not know counts as Doubt: a new warning is never taken for a confirmed time.
constexpr TimeTrust trustOf(unsigned warnings) {
    if (warnings & kTimeWarningBeforeBuild) return TimeTrust::Unset;
    if (warnings & ~unsigned(kTimeWarningOsOffsetDisagrees)) return TimeTrust::Doubt;
    return warnings != kTimeWarningNone ? TimeTrust::Zone : TimeTrust::Trusted;
}

/// The question that is up, for the screen that asks it (ruling 602). One at a time; README.md in this folder says what to show for each.
enum class TimeQuestion {
    None,          ///< nothing to ask (a zone warning alone is not a question: only Windows can fix it)
    BeforeBuild,   ///< the date is older than this app: certainly wrong, so it cannot be confirmed (Unset)
    Confirm,       ///< "is the time shown right?" (Doubt)
    ZoneChanged,   ///< the same question, because Windows' zone and the mosque's have just come to agree and the wall, which follows Windows, has moved
};

struct TimeReading {
    common::UtcMs utc;                  ///< effective instant: UTC derived from the OS wall fields + confirmed correction
    common::CivilDateTime wall;         ///< what the app shows: the zone's wall fields at `utc`
    common::CivilDateTime osWall;       ///< what Windows shows
    int zoneOffsetSeconds = 0;          ///< bundled-rule offset at `utc`
    int osOffsetSeconds = 0;            ///< Windows' offset at the same read
    std::int64_t correctionMs = 0;      ///< confirmed correction in effect
    WallKind osWallKind = WallKind::Unique;
    unsigned warnings = kTimeWarningNone;
    /// The time shown would not survive a restart: the next start would show another one. It was confirmed and lives only in this run
    /// (TimeStore::onlyThisRun()), because Windows' own time was before the build or a newer app's time file may not be written, and it is not
    /// Windows' own time. A question that comes back over the same time is not a lost time (ruling 603). Whoever restarts the app by himself asks
    /// this and never works it out from the correction (ruling 568). It is not a warning: the time shown is right.
    bool lostAtRestart = false;
    TimeQuestion question = TimeQuestion::None;
    /// What the wall would show after useWindowsTime(). Set when that is 2 minutes or more from `wall`, question or not; never while Windows' own
    /// time is before the build (useWindowsTime() refuses then).
    std::optional<common::CivilDateTime> windowsWall;
    /// ZoneChanged only: what the wall would show now if the zones had not come to agree. Absent when it is less than 2 minutes from `wall`.
    std::optional<common::CivilDateTime> wallBeforeChange;
};

enum class ProposalOutcome {
    IgnoredSmall,          ///< |phone - wall| < 2 minutes and the time is not in Doubt: nothing to do
    RejectedBeforeBuild,   ///< phone time earlier than the build time: the phone clock is wrong
    RejectedOutOfRange,    ///< phone time after year 9999, or a correction of more than 400 years
    NeedsConfirmation,     ///< pending: show `proposedWall` on the wall and wait for a key press there
    Suppressed,            ///< it would ask, but within 10 minutes (1 when the time was not Trusted) of a declined or timed-out one: no panel
};

struct TimeProposal {
    ProposalOutcome outcome = ProposalOutcome::IgnoredSmall;
    std::uint64_t id = 0;                 ///< NeedsConfirmation only; pass to confirmProposal
    std::int64_t deltaMs = 0;             ///< phone time - current effective time, at the moment the proposal arrived (set for
                                          ///< IgnoredSmall, NeedsConfirmation and Suppressed)
    bool ackOnly = false;                 ///< NeedsConfirmation only: the phone agrees (under 2 minutes) with a time in Doubt. Confirming it
                                          ///< says "the time shown is right", like acknowledgeClock(), and leaves the correction alone
    common::CivilDateTime proposedWall;   ///< the phone's time in the mosque's zone (to show at the wall)
};

class TimeSource {
public:
    static constexpr std::int64_t kIgnoreBelowMs = 2 * common::kMsPerMinute;          // ruling 12
    static constexpr std::int64_t kProposalLifetimeMs = 60 * common::kMsPerSecond;    // protocol README 4.3: panel times out after 60 s [P]
    static constexpr std::int64_t kDeclineQuietMs = 10 * common::kMsPerMinute;        // protocol README 4.3: no re-prompt for 10 min [P]
    static constexpr std::int64_t kDeclineQuietUntrustedMs = common::kMsPerMinute;    // ... 1 min when the reading was not Trusted (ruling 377, R11)
    static constexpr std::int64_t kLastSeenWriteIntervalMs = 10 * common::kMsPerMinute;
    static constexpr std::int64_t kLastSeenToleranceMs = 10 * common::kMsPerMinute;   // small OS clock steps back are not a dead CMOS

    /// `buildTime`: when this binary was built (supplied by the app from build metadata). `clock` and `store` must outlive this.
    TimeSource(const common::Clock& clock, Zone zone, common::UtcMs buildTime, TimeStore& store);

    /// One reading. Advances the persisted last-seen stamp (at most every 10 minutes, never while any warning is up).
    TimeReading read();

    /// The mosque's zone changed (settings).
    void setZone(Zone zone);
    const Zone& zone() const { return zone_; }

    /// A phone proposed its time (time.sync). Never changes the time by itself. Order (protocol README 4.3): out of range, before
    /// the build time, under 2 minutes (IgnoredSmall; in Doubt it goes on, as ackOnly), inside the quiet window (Suppressed), else NeedsConfirmation. A new
    /// proposal replaces a pending one that is still within its 60 s; a pending one older than that timed out (a decline at
    /// receipt + 60 s) and opens the quiet window, so the app need not call discardProposal on timeout for the window to hold.
    TimeProposal proposeFromPhone(common::UtcMs phoneUtc);
    /// The wall confirmed the pending proposal `id` (key press at the wall): the phone's time plus the time passed since, or for an ackOnly one the
    /// time shown. Errors: "time.no_pending_proposal", "time.proposal_mismatch", "time.proposal_expired" (older than 60 s, or ackOnly and the
    /// time shown has moved 2 minutes or more away from the phone's: the question no longer holds; a decline), or the store's (nothing changes).
    common::Status confirmProposal(std::uint64_t id);
    /// The wall declined the pending proposal (Esc / cancel / panel timeout). For 10 minutes (inclusive; 1 minute when
    /// the reading is not Trusted at the decline) every proposal that would ask at the wall, for any time and from any device, is answered
    /// Suppressed (protocol README 4.3 "no nagging").
    void discardProposal();
    /// Wall-only (settings, a key press at the wall): the operator states that the time now shown is right, e.g. after fixing the
    /// Windows clock by hand. Resets the last-seen stamp to the current effective time (even backwards), and confirms the correction in effect, which clears a
    /// "before last seen" or "correction unconfirmed" warning. Also drops a pending
    /// proposal and ends the quiet window of a declined one. Errors: "time.clock_before_build" (2004) when the time shown is before the
    /// build (nothing changes, the proposal and the window included), or the store's.
    common::Status acknowledgeClock();
    /// Wall-only: Windows' clock is right, drop the app's correction (e.g. Windows was fixed while a correction was still added to it). Saves
    /// correction 0 and the stamp in one write, drops a pending proposal and ends the quiet window. Errors, after which nothing is confirmed and
    /// the proposal and the window are as before: "time.clock_before_build" (2004) when Windows' time is before the build, or the store's. (A
    /// correction that held for this run only has ended all the same if Windows was set before the call, as with any reading.)
    common::Status useWindowsTime();
    bool hasPendingProposal() const { return pending_.has_value(); }

private:
    struct Derived {
        common::UtcMs osDerivedUtc;  // UTC from the OS wall fields, without correction
        WallKind kind = WallKind::Unique;
    };
    Derived deriveFromOs(const common::ClockReading& r) const;
    /// The one way this class reads the clock. When Windows' UTC has moved by 2 minutes or more against the monotonic clock since the reading
    /// before, somebody has set Windows, and a correction that holds for this run only belonged to the clock as it was: it ends, whatever the new
    /// date is (ruling 613). Between two readings and not since the confirmation, so that two clocks drifting apart over weeks are not a move.
    /// UTC and not the wall fields: a change of zone is not a set clock.
    common::ClockReading readClock();
    /// One reading without touching the stamp.
    TimeReading evaluate(const common::ClockReading& r) const;
    /// The one way a confirmed correction is written: `correctionMs` on top of Windows' own time `windows`. Whether it holds for this run only
    /// (perRun) follows from `windows`, never from who asked (ruling 546).
    common::Status saveCorrection(std::int64_t correctionMs, common::UtcMs windows);
    /// The time shown at `r` is right: the stamp goes to it, and a correction in doubt is confirmed.
    common::Status saveShownTime(const common::ClockReading& r);
    std::int64_t storedCorrection() const;
    bool correctionInDoubt() const;
    std::optional<common::UtcMs> storedLastSeen() const;

    struct Pending {
        std::uint64_t id = 0;
        common::UtcMs phoneUtc;       // the phone's time when the proposal arrived
        std::int64_t receivedMs = 0;  // Clock::monotonicMs() then
        bool ackOnly = false;
    };

    struct Declined {
        std::int64_t atMs = 0;  // Clock::monotonicMs() at the decline (or at the timeout)
        bool trusted = true;    // the reading when the decline (or the timeout) was noticed
    };
    void decline(std::int64_t atMs, const TimeReading& now);

    const common::Clock& clock_;
    Zone zone_;
    common::UtcMs buildTime_;
    TimeStore& store_;
    struct LastRead {
        common::UtcMs utc;
        std::int64_t monotonicMs = 0;
    };
    std::optional<LastRead> lastRead_;
    std::optional<Pending> pending_;
    std::optional<Declined> declined_;
    std::uint64_t nextProposalId_ = 1;
};

}  // namespace mithnah::time
