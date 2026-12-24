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
//   Trusted  none                                       the only state that may be called confirmed, and with a tied time under Zone the only one that moves the last-seen stamp.
// A screen may read a single bit to choose its words (which warning to speak of, which step to show: Doubt and the zone bit can stand together), and never
// to decide a level: whether a reading is Unset, Doubt, Zone or Trusted is asked of trustOf, nowhere else (ruling 807).
// What a phone sees of it: in Doubt a phone time within 2 minutes is not "ignored" but asks at the wall (TimeProposal::ackOnly; on the wire
// "wall_confirm"), and after a decline or timeout the wall stays quiet for 1 minute instead of 10 unless the reading was Trusted.
//
// The timers of a proposal (ruling 554). This file owns their lengths, kProposalLifetimeMs, kDeclineQuietMs and kDeclineQuietUntrustedMs: whoever
// needs one (remote/server) takes it from here and never writes the number again. They run on Clock::monotonicMs(), never on the OS clock, which is
// the thing being corrected: setting Windows forward or back neither ends nor prolongs them. A confirmed proposal sets the wall to the phone's
// time plus the time that has passed since (what the panel shows), wherever Windows' clock went meanwhile.
//
// A set clock (M-J plan, ruling 854). Between two readings of one run, step = Windows' UTC moved - monotonicMs() moved. The monotonic clock is a lower
// bound of the real time (it may stop in a sleep, never run fast), so:
//   step <= -2 min                       judged, asleep or not
//   step >= +2 min                       judged unless suspended: a power event said so (powerEvent), or sinceBootMs() ran 2 min or more ahead of
//                                        monotonicMs() (a gain across a sleep is the hardware clock's word, and nothing on the PC knows better)
//   step >= +2 min, the earlier reading had Windows' own time before the build    not judged: leaving Unset (the time service or the operator
//                                        repairs a dead battery's date), as 1.0.3 did. Except after expectManualSet(): asked (Doubt), asleep or not,
//                                        whatever form the saved time has, which stays as it is
//   |step| < 2 min                       not judged (ruling 12)
// What a judged step does:
//   tied, not perRun                     absorbed: the wall does not move (ruling 591). Silent after a plain set; asked (Doubt) when a power event
//                                        or the ticks say a sleep came between. If Windows' own time is before the build after it, the tie holds for
//                                        this run only (ruling 546).
//   plain or old                         10 min or more: the question (Doubt); under 10 min only TimeSource::lastJump() records it. The wall
//                                        follows Windows either way.
//   perRun                               ended by ruling 613, as before.
// A clock set while the app was closed has no pair. A kept time that differs from Windows' by 2 minutes or more is therefore asked about at the first reading
// after a start of Windows (onlyTheAppRestarted()), and after a start of the app alone when Windows' clock was set meanwhile (setWhileClosed()).
// The proposal timers are not touched (ruling 554). A clock that is not real time (Clock::judgesJumps()) has no pair judged.
// QtCore-free logic; the clock and the store are injected. Namespace mithnah::time.
#pragma once

#include "common/civil_date.h"
#include "common/clock.h"
#include "common/result.h"
#include "time/zone.h"

#include <cstdint>
#include <functional>
#include <optional>

namespace mithnah::time {

/// A correction of this size or more is kept at a restart, but never without asking (ruling 378): a PC clock that is a day or more off may be
/// off by something else the next time it starts.
inline constexpr std::int64_t kDoubtCorrectionMs = common::kMsPerDay;

/// The time that was last confirmed, as it is kept across restarts (ruling 597). With O = Windows' UTC and zoneDiffMs = what Windows' wall
/// fields, read with the mosque's rules, are ahead of O (0 when the zones agree; both at Windows' own date), it has one of three forms:
///   tied    tiedMs set                          the wall is O + tiedMs. A phone's time, or one typed at the wall (typedAtWall). Windows' zone moves neither, the mosque's
///                                               only the typed one; 0 is a value like any other.
///   plain   tiedMs absent, correctionMs 0       the wall is what Windows' wall fields say: no correction, or Windows' own time.
///   old     tiedMs absent, correctionMs not 0   a file of 1.0.0-1.0.2: Windows' wall fields + correctionMs, as that app showed it. It may carry the
///                                               error of a zone that was wrong then, so it is asked about; the answer ties it.
/// correctionMs is what an older app adds to Windows' wall fields: tiedMs - zoneDiffMs when tied, 0 when plain.
struct SavedTime {
    std::int64_t correctionMs = 0;
    std::optional<std::int64_t> tiedMs;
    /// As last seen while Windows' time was after the build; absent: not known. One exception: when the zones have come to agree under a plain time,
    /// the last difference stays here until the question about it is answered: it says that this is the question (ZoneChanged), and in the run of
    /// the change it gives the time before it.
    std::optional<std::int64_t> zoneDiffMs;
    /// Tied by a man who typed the hour at the wall, not by a phone: a wall hour, as Windows' own fields are, and not an instant. Nothing but a correction of
    /// the mosque's place asks for it: setZone() then moves tiedMs so that the hour on the wall stays. «نعم» at the wall keeps it (he read the wall's
    /// face); a phone's time, its agreement or Windows' time ends it. Never set without tiedMs.
    bool typedAtWall = false;
    /// Only with tiedMs: when Windows started, by Windows' own clock (its UTC minus Clock::sinceBootMs()), as of the last stamp, confirmation or absorbed
    /// set. Within one start of Windows a set clock moves it by exactly what was set, and nothing else moves it but seconds: TimeSource::setWhileClosed().
    /// Absent: not known (a file of 1.0.6 or older; a clock that is not real time; Windows before the build).
    std::optional<std::int64_t> windowsStartMs;
    bool perRun = false;        ///< tied while Windows was before the build (mostly a dead clock battery): see afterReload()
    bool unconfirmed = false;   ///< the operator is asked (Doubt)
    /// Not asked now, but at the next start: Windows' zone has changed in this run, under a tied time or before the confirmation, plain or tied
    /// (ruling 675). It is saved as `unconfirmed`. Nobody has measured what a restart does to Windows' UTC after a change of zone, so the question
    /// does not wait for a sign of it (ruling 600), and a confirmation in the same run says nothing about that restart. afterReload() turns it into
    /// `unconfirmed`, which any confirmation ends: the mark ends with an answer at a later start of the app, and cannot be asked for ever. A start of
    /// the app is not always a restart of Windows: answered after an update, say, it is not asked again after Windows' own restart (ruling 677).
    bool askNextStart = false;
    bool fromLastRun = false;   ///< in memory only: read at a start, and the zones not compared with zoneDiffMs yet

    bool oldForm() const { return !tiedMs && correctionMs != 0; }
};

/// What a saved time is worth at the next start. The one rule for every TimeStore.
///   perRun          It held for that run only, because the battery resets the clock again: it is dropped (ruling 377, R-c) with everything that
///                   belongs to it, but never silently. While Windows is before the build, that date speaks first (Unset). A clock that was only
///                   behind passes the build while the PC is off, and then nothing but the question says that a correction is missing.
///   the old form, or a day or more   used, with the question.
///   tied, 2 minutes or more from Windows   used; the first reading asks when Windows was started since (TimeSource::onlyTheAppRestarted()), or its
///                   clock was set since (TimeSource::setWhileClosed()).
inline SavedTime afterReload(SavedTime s) {
    s.fromLastRun = true;
    if (s.askNextStart) s.unconfirmed = true;
    s.askNextStart = false;
    if (s.perRun) {
        SavedTime dropped;
        dropped.unconfirmed = true;
        return dropped;
    }
    const std::int64_t size = s.tiedMs.value_or(s.correctionMs);
    if (s.oldForm() || size >= kDoubtCorrectionMs || size <= -kDoubtCorrectionMs) s.unconfirmed = true;
    return s;
}

/// Persistence seam for the values the time source keeps across restarts. Which file (and how it is written) is decided
/// by the persistence module; this module only defines the interface.
class TimeStore {
public:
    virtual ~TimeStore() = default;
    virtual std::optional<common::UtcMs> lastSeen() const = 0;
    /// The stamp of an ordinary reading. It may reach the disk later. A confirmation goes through confirmTime().
    virtual common::Status setLastSeen(common::UtcMs t) = 0;
    virtual SavedTime saved() const = 0;
    std::int64_t correctionMs() const { return saved().correctionMs; }
    /// saved() may not be the last confirmed time (it says so itself, or the file was lost, damaged or cannot be read): the wall must say so until
    /// the operator confirms the time (phase 7 ruling 97). A successful confirmTime() ends it.
    virtual bool correctionUnconfirmed() const { return saved().unconfirmed; }
    /// The confirmed time lives only in this run, whatever the reason: it was confirmed with `perRun`, or it could not be saved and is held in
    /// memory (a newer app's file). False when nothing was confirmed. Pure on purpose: a store that said nothing would let an update restart
    /// the app and lose the time.
    virtual bool onlyThisRun() const = 0;
    /// Somebody has set Windows' clock: a correction confirmed with `perRun` ends now as it would at the next start (afterReload());
    /// anything else is left alone. It is on the disk before this returns, so that an older app after a rollback does not add it to the repaired
    /// clock; if it cannot be written it has ended all the same and is written with the next flush (ruling 614). Pure on purpose: a store that did
    /// nothing would let the wall add years to a Windows that has just been set right.
    virtual void endPerRun() = 0;
    /// The same confirmed time with what has been seen since (zoneDiffMs, the question, its mark). `atOnce`: on the disk before this returns; if it
    /// cannot be written, or nothing has been saved on this PC yet and no question is open (ruling 732), with the next flush. It confirms nothing and cannot fail. A store whose
    /// file is not read yet ignores it. Pure on purpose: a store that did nothing would lose the question of a changed zone.
    virtual void keep(const SavedTime& time, bool atOnce) = 0;
    /// The mosque's place was corrected and the wall moved back with it (item 69): the stamp moves back to `t` (never forward), on the disk before
    /// this returns when a file exists; otherwise with the next flush. Pure on purpose: a stamp left ahead would ask about a time nobody set.
    virtual void moveLastSeenBack(common::UtcMs t) = 0;
    /// A set clock was judged against the time in force (absorbed, or asked about: M-J plan 2.4). A store whose file is not read yet must keep the
    /// question when it is read, whatever the file says: the time shown meanwhile was not the file's. Pure on purpose: a store that forgot it would
    /// let a plain wall moved hours by a set clock pass for confirmed once a late read of an intact file came (row 26).
    /// The same for a typed hour when the mosque's place is corrected: a file read later still holds the hour of the zone before.
    virtual void jumpJudged() = 0;
    /// The operator confirmed the time `now`, kept as `time`: both are on the disk, in ONE write, before this returns, so they can never disagree
    /// after a power cut. On failure nothing changes, and the question stays up.
    virtual common::Status confirmTime(const SavedTime& time, common::UtcMs now) = 0;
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
    SavedTime saved() const override { return saved_; }
    common::Status confirmTime(const SavedTime& time, common::UtcMs now) override {
        if (failWrites) return common::Status::failure("store.write_failed", "simulated");
        saved_ = time;
        lastSeen_ = now;
        ++lastSeenWrites;
        ++writes;
        return {};
    }
    void keep(const SavedTime& time, bool) override {
        saved_ = time;
        ++writes;
    }
    void endPerRun() override {
        if (saved_.perRun) reload();
    }
    void moveLastSeenBack(common::UtcMs t) override {
        if (lastSeen_ && t >= *lastSeen_) return;
        lastSeen_ = t;
        ++lastSeenWrites;
    }
    void jumpJudged() override {}   // nothing is read late from memory
    /// What the next start of the app would find (the file store's rule).
    void reload() { saved_ = afterReload(saved_); }
    /// As if the file had held this.
    void put(const SavedTime& time) { saved_ = time; }
    bool onlyThisRun() const override { return saved_.perRun; }
    bool failWrites = false;
    int lastSeenWrites = 0;
    int writes = 0;   ///< of the confirmed time

private:
    std::optional<common::UtcMs> lastSeen_;
    SavedTime saved_;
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

/// Whether the wall counts down to the next prayer (item 70; ruling 549): a confirmed time, or a phone's time that is kept under a zone warning (the
/// time is right; only Windows' zone is not the mosque's). Never in Doubt or Unset.
constexpr bool countsDown(TimeTrust trust, bool tied) {
    switch (trust) {
        case TimeTrust::Trusted: return true;
        case TimeTrust::Zone: return tied;
        case TimeTrust::Doubt:
        case TimeTrust::Unset: return false;
    }
    return false;
}

/// The question that is up, for the screen that asks it (ruling 602). One at a time; README.md in this folder says what to show for each.
enum class TimeQuestion {
    None,          ///< nothing to ask (a zone warning alone is not a question: only Windows can fix it)
    BeforeBuild,   ///< the date is older than this app: certainly wrong, so it cannot be confirmed (Unset)
    Confirm,       ///< "is the time shown right?" (Doubt)
    ZoneChanged,   ///< the same question, because Windows' zone and the mosque's have just come to agree and the wall, which follows Windows, has moved
};

struct TimeReading {
    common::UtcMs utc;                  ///< effective instant: the confirmed time (SavedTime), else UTC derived from the OS wall fields
    common::CivilDateTime wall;         ///< what the app shows: the zone's wall fields at `utc`
    common::CivilDateTime osWall;       ///< what Windows shows
    int zoneOffsetSeconds = 0;          ///< bundled-rule offset at `utc`
    int osOffsetSeconds = 0;            ///< Windows' offset at the same read
    std::int64_t correctionMs = 0;      ///< `utc` minus the UTC derived from the OS wall fields: what is added to the time Windows shows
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
    /// ZoneChanged only: what the wall would show now if the zones had not come to agree. Absent when it is less than 2 minutes from `wall`, and when
    /// Windows' UTC may have moved since the change: after a restart, or once somebody has set the clock (ruling 676).
    std::optional<common::CivilDateTime> wallBeforeChange;
    /// The time shown is a phone's time that is kept (SavedTime::tiedMs): not for this run only, not held in memory only, and with Windows' own time after
    /// the build. Nobody's zone moves it, so a zone warning says nothing against it (countsDown()).
    bool tied = false;
};

/// A set clock that was judged (the table at the top of this file), for the log.
struct ClockJump {
    enum class Outcome {
        Absorbed,        ///< under a phone's time: the wall did not move, nothing asked
        AbsorbedAsked,   ///< the same, with the question: a sleep came between
        Asked,           ///< a plain wall moved 10 minutes or more: the question
        NotAbsorbed,     ///< under a phone's time, a step so large that the tie would be absurd (more than 400 years): nothing kept changes
        Logged,          ///< a plain or old wall moved less than 10 minutes (a time of this run only is ended by ruling 613, not judged here)
    };
    std::int64_t stepMs = 0;   ///< Windows' UTC against the monotonic clock: positive forward
    Outcome outcome = Outcome::Logged;
    std::uint64_t number = 0;  ///< 1 for the first in this run
};

/// The name of an outcome as the app's log and the Phase 0 probe write it (tools/ci/check_clock_set.py reads the same names).
constexpr const char* outcomeName(ClockJump::Outcome o) {
    switch (o) {
        case ClockJump::Outcome::Absorbed: return "Absorbed";
        case ClockJump::Outcome::AbsorbedAsked: return "AbsorbedAsked";
        case ClockJump::Outcome::Asked: return "Asked";
        case ClockJump::Outcome::NotAbsorbed: return "NotAbsorbed";
        case ClockJump::Outcome::Logged: return "Logged";
    }
    return "?";
}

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

/// A date and time typed at the wall, as core holds it while the man reads it back (1.0.6, ruling 377's Phase 6). It changes nothing by itself.
struct WallEntry {
    std::uint64_t id = 0;            ///< pass to setTimeAtWall
    common::CivilDateTime wall;      ///< what the wall would show NOW: the typed time plus the time that has passed since
    bool olderThanLastSeen = false;  ///< more than 10 minutes before a time this PC has already shown: a warning, not a refusal
    bool thisRunOnly = false;        ///< Windows' own time is before the build (a dead battery): the time would be asked for again after a restart
    bool twice = false;              ///< the clock shows this time twice that night (summer time ends); see beginWallEntry() for the one that is taken
};

/// Why a typed date and time was not taken.
enum class WallRefusal {
    None,
    Invalid,       ///< no such date or hour (31 February): never made into another one
    NoSuchTime,    ///< the clocks of the mosque's zone jump over it that night
    BeforeBuild,   ///< earlier than the build: it cannot be right
    OutOfRange,    ///< after year 9999, or more than 400 years from Windows' time
};

struct WallEntryAnswer {
    WallRefusal refusal = WallRefusal::None;
    WallEntry entry;   ///< refusal None only
    bool ok() const { return refusal == WallRefusal::None; }
};

class TimeSource {
public:
    static constexpr std::int64_t kIgnoreBelowMs = 2 * common::kMsPerMinute;          // ruling 12
    static constexpr std::int64_t kProposalLifetimeMs = 60 * common::kMsPerSecond;    // protocol README 4.3: panel times out after 60 s [P]
    static constexpr std::int64_t kDeclineQuietMs = 10 * common::kMsPerMinute;        // protocol README 4.3: no re-prompt for 10 min [P]
    static constexpr std::int64_t kDeclineQuietUntrustedMs = common::kMsPerMinute;    // ... 1 min when the reading was not Trusted (ruling 377, R11)
    static constexpr std::int64_t kLastSeenWriteIntervalMs = 10 * common::kMsPerMinute;
    static constexpr std::int64_t kLastSeenToleranceMs = 10 * common::kMsPerMinute;   // small OS clock steps back are not a dead CMOS
    /// The longest that the stamp on the disk lies behind when the app alone starts again: 10 minutes (kLastSeenWriteIntervalMs) + the hour between two saves
    /// (TimeHub) after a crash, and 20 minutes for the restart itself.
    static constexpr std::int64_t kAppRestartMs = 90 * common::kMsPerMinute;
    static constexpr std::int64_t kPlainJumpAsksMs = 10 * common::kMsPerMinute;      // a plain wall is asked about from here (ruling 854, D2)
    static constexpr std::int64_t kSuspendTicksMs = 2 * common::kMsPerMinute;        // sinceBootMs() ahead of monotonicMs() by this: a sleep

    /// `buildTime`: when this binary was built (supplied by the app from build metadata). `clock` and `store` must outlive this.
    TimeSource(const common::Clock& clock, Zone zone, common::UtcMs buildTime, TimeStore& store);

    /// One reading. Advances the persisted last-seen stamp (at most every 10 minutes, never while a warning is up, but for a zone warning over a tied time).
    TimeReading read();

    /// The mosque's zone changed (settings). A phone's time stays what it is; under a typed one the hour on the wall stays, and is asked
    /// about only when the new zone skips or repeats that hour (typedAtWall). It raises no question about a zone and leaves no mark: the place was
    /// corrected, not Windows (ruling 598; trackZones() has the exception near a switch of summer time). A plain, old or typed time that moves backwards with
    /// it moves the last-seen stamp back as far (never below the build, never forward; item 69), so it is not asked about for that; a stamp that was
    /// ahead for another reason (a clock set back before) still is.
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

    /// Wall-only: somebody typed the date and time of the mosque's clock on the wall. Checks them and holds them, for the screen that reads them back; it
    /// replaces an entry held before, also when it refuses. Nothing is saved and no proposal is touched.
    /// A time the clock shows twice: the first, unless Windows' own time is after the build and its offset is the second's.
    WallEntryAnswer beginWallEntry(const common::CivilDateTime& wall);
    /// The entry held now, its time run on. None when there is none or it is void: older than 5 minutes, or something may have made it wrong since (a
    /// sleep, Windows' clock set, the mosque's zone changed, any other confirmation of a time).
    std::optional<WallEntry> wallEntry() const;
    /// The man said the entry `id` is right: the wall shows it from now on, as a phone's time that was confirmed (saveTied: for this run only while Windows
    /// is before the build). Drops a pending proposal and ends the quiet window. Errors: "time.no_pending_proposal" (void or another entry: nothing waits for the answer), or the store's,
    /// after which nothing has changed and the entry is still held.
    common::Status setTimeAtWall(std::uint64_t id);
    void cancelWallEntry() { entry_.reset(); }
    static constexpr std::int64_t kWallEntryLifetimeMs = 5 * common::kMsPerMinute;
    static constexpr std::int64_t kWallEntrySleepMs = 5 * common::kMsPerSecond;   // sinceBootMs() ahead of monotonicMs() by this: the PC slept

    /// The PC is going to sleep, or has woken (the app's WM_POWERBROADCAST filter). Either sets the suspend flag: no forward step is judged while it is
    /// up. It ends after the first pair of readings judged after a Resume; a Suspend alone never ends it.
    enum class PowerEvent { Suspend, Resume };
    void powerEvent(PowerEvent event);
    /// The person at the wall has been shown how to set Windows' clock («الوقت» while Unset). The next forward set that ends Unset is then asked about
    /// (Doubt): nothing else could tell a wrong month from the right one. Does nothing unless the time is Unset now; stays up while the new date is
    /// still before the build; for one set, and for this run only. If the time service repairs the clock meanwhile, that costs one needless question.
    void expectManualSet();
    /// The last set clock that was judged in this run.
    const std::optional<ClockJump>& lastJump() const { return lastJump_; }
    /// Called once for each set clock judged, from the reading that judged it (the app writes it to its log: integration/time_hub.cpp). Empty: none.
    void setJumpObserver(std::function<void(const ClockJump&)> observer) { jumpObserver_ = std::move(observer); }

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
    /// Part of every reading: keeps zoneDiffMs up to date, and raises the questions of ruling 598: "At most one question each time a zone
    /// disagreement ends, or at the first start after Windows' offset changed under a phone time; never because the mosque's place was corrected in
    /// the app." Plain: the zones come to agree, it asks now, because the wall has just moved with Windows. Tied: the wall has not moved, so it only
    /// leaves the mark, and a start that finds another difference than the last run left asks. Not while Windows' time is
    /// before the build (its rules for that year say nothing about today) and not under a time of this run only (ruling 633).
    /// The exception (ruling 732): when Windows and the mosque are set to different zones, the wall fields around a switch of summer time can be missing
    /// or double in the mosque's zone, and the difference looks changed without anybody's doing. A start, or a correction of the place, within hours of
    /// the switch can then ask needlessly: up to 5 hours, the further the two zones are apart the longer.
    void trackZones(const common::ClockReading& r, bool clockSet);
    /// Whether nothing but the app was started again since the last run: an update, the weekly restart, a crash. `shown` is the wall now. A tied time that
    /// differs from Windows' is asked about otherwise, because Windows' clock may have been put right meanwhile and the difference would be added to it.
    /// No single sign tells it, and nothing kept in the file would (no value of the last run shows a fast startup), so all must agree; else it asks
    /// (SavedTime::windowsStartMs is one more reason to ask, never one to stay silent: setWhileClosed()):
    ///   Windows started before the last-seen stamp   both on the wall's scale, not on Windows'. An answer is a stamp, so it ends the question for this
    ///                                                start of Windows. No stamp: not known.
    ///   the wall is not behind the stamp by 2 min    else the clock went back while the app was closed.
    ///   the app was closed for 90 min at most        the fast startup of Windows 8 to 11 (a hibernation) goes on counting the time since boot, so an
    ///                                                ordinary night off looks like no start at all. Also finds every wall that went 90 min or more ahead.
    /// Counted to the first reading of the run, for a file that is read late. What passes unseen is in docs/rebuild/RESIDUAL-RISKS.md.
    bool onlyTheAppRestarted(common::UtcMs shown) const;
    /// Windows' clock was set by 2 minutes or more since `s` was written: SavedTime::windowsStartMs moved that far. After another start of Windows it has
    /// moved as well, and that asks anyway. False when it is not known, then or now.
    bool setWhileClosed(const SavedTime& s, const common::ClockReading& r) const;
    /// SavedTime::windowsStartMs at `r`, a reading just made.
    std::optional<std::int64_t> windowsStart(const common::ClockReading& r) const;
    /// The judgement of a set clock (the table at the top of this file), after ruling 613's endPerRun(). `wasPerRun`: the time in force before it.
    void judgeJump(const common::ClockReading& r, std::int64_t stepMs, std::int64_t ticksAheadMs, bool earlierBeforeBuild, bool wasPerRun);
    /// One reading without touching the stamp.
    TimeReading evaluate(const common::ClockReading& r) const;
    /// Ties the wall to Windows' UTC so that it shows `now` at `r`. Whether it holds for this run only (perRun) follows from Windows' own time,
    /// never from who asked (ruling 546).
    common::Status saveTied(common::UtcMs now, const common::ClockReading& r, bool typedAtWall);
    /// The wall follows Windows' wall fields from now on.
    common::Status savePlain(const common::ClockReading& r);
    /// The time shown at `r` is right. It keeps its form; only the old one becomes tied.
    common::Status saveShownTime(const common::ClockReading& r, bool byPhone);
    /// What the wall shows at `r` with `s`, as an instant.
    common::UtcMs shownUtc(const SavedTime& s, const common::ClockReading& r) const;
    /// SavedTime::zoneDiffMs at `r`. Windows' offset and the mosque's at ONE instant, Windows' own: the time shown may lie on the other side of a switch
    /// of summer time. An older app reads the wall fields the same way, so correctionMs is exactly what it has to add.
    std::int64_t zoneDiffMs(const common::ClockReading& r) const;
    /// What is kept, without an absurd value.
    SavedTime savedTime() const;
    bool correctionInDoubt() const;
    std::optional<common::UtcMs> storedLastSeen() const;

    struct Pending {
        std::uint64_t id = 0;
        common::UtcMs phoneUtc;       // the phone's time when the proposal arrived
        std::int64_t receivedMs = 0;  // Clock::monotonicMs() then
        bool ackOnly = false;
    };

    struct HeldEntry {
        std::uint64_t id = 0;
        common::UtcMs utc;              // the typed time when it was taken
        common::UtcMs osUtc;            // Windows' UTC then
        std::int64_t monotonicMs = 0;
        std::int64_t sinceBootMs = 0;
        bool twice = false;
    };
    /// The time of the held entry at `r`; none when it is void.
    std::optional<common::UtcMs> entryUtc(const common::ClockReading& r) const;
    WallEntry viewOf(common::UtcMs now, const common::ClockReading& r) const;
    /// A time was confirmed, whichever way: every other question about the time that was open is over (a proposal, the quiet window, a typed time).
    void timeConfirmed();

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
        std::int64_t sinceBootMs = 0;
        int osOffsetSeconds = 0;
        bool beforeBuild = false;   ///< Windows' own time was before the build
    };
    std::optional<LastRead> lastRead_;
    std::int64_t firstReadMs_ = 0;   ///< Clock::monotonicMs() at the first reading of this run
    /// Windows' zone has changed since a reading: its offset moved otherwise than the mosque's did between the two instants, both by Windows' own clock.
    /// An ordinary switch of summer time is no change, nor is a correction of the mosque's place.
    bool windowsZoneMoved(common::UtcMs before, int osOffsetBefore, const common::ClockReading& r) const;
    /// It has, in this run: every confirmation from now on is asked about at the next start (ruling 675). Seen at the readings themselves, whatever is
    /// in force, a time of this run only included (ruling 633 keeps that one from being tracked, not from being seen). Never in the file.
    bool windowsZoneChanged_ = false;
    /// The last reading of this run while Windows' time was after the build.
    struct LastTracked {
        common::UtcMs utc;
        int osOffsetSeconds = 0;
        std::int64_t zoneDiffMs = 0;
    };
    std::optional<LastTracked> lastTracked_;
    /// The app has seen the zones come to agree in this run, and Windows' clock has not been set since: the time before the change is known.
    bool beforeChangeKnown_ = false;
    std::optional<Pending> pending_;
    std::optional<Declined> declined_;
    std::optional<HeldEntry> entry_;
    std::uint64_t nextEntryId_ = 1;
    bool suspendSeen_ = false;   ///< a power event came; see powerEvent()
    bool manualSetExpected_ = false;   ///< see expectManualSet()
    bool resumeSeen_ = false;    ///< a Resume came: the next pair ends suspendSeen_
    std::optional<ClockJump> lastJump_;
    std::function<void(const ClockJump&)> jumpObserver_;
    std::uint64_t nextProposalId_ = 1;
};

}  // namespace mithnah::time
