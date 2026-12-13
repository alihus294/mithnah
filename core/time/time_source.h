// The application's notion of "now" (docs/rebuild/spec/DIRECTOR-VERDICT.md, "Time model"; Phase 2 ruling 12).
//  - The OS wall clock is the truth: it is what the caretaker sees on the taskbar and can fix. UTC is derived from the OS wall
//    fields with the BUNDLED zone rules (never the OS zone database).
//  - The OS offset is never trusted over the bundled rules. It is compared with them (warning on disagreement) and, inside a
//    fall-back overlap, used only to choose between the two instants the bundled rules allow (otherwise the repeated hour would
//    run backwards every autumn and raise false warnings).
//  - Dead CMOS battery: a derived instant earlier than the build time, or earlier than the last-seen stamp, raises a warning.
//  - A paired phone may propose a correction (time.sync). It never applies by itself: under 2 minutes it is ignored; phone time
//    earlier than the build time is rejected; otherwise it becomes a pending proposal that changes nothing until the wall
//    confirms it (a key press at the wall, wired by the app). The confirmed correction is an app-level offset added to the
//    derived UTC and persisted through the injected TimeStore; the Windows clock is not changed (that needs elevation).
// QtCore-free logic; the clock and the store are injected. Namespace mithnah::time.
#pragma once

#include "common/civil_date.h"
#include "common/clock.h"
#include "common/result.h"
#include "time/zone.h"

#include <cstdint>
#include <optional>

namespace mithnah::time {

/// Persistence seam for the two values the time source keeps across restarts. Which file (and how it is written) is decided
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
    /// The operator confirmed the time `now`, shown with `correctionMs`.
    virtual common::Status confirmTime(std::int64_t correctionMs, common::UtcMs now) {
        (void)correctionMs;
        return setLastSeen(now);
    }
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
        return {};
    }
    bool failWrites = false;
    int lastSeenWrites = 0;

private:
    std::optional<common::UtcMs> lastSeen_;
    std::int64_t correctionMs_ = 0;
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

struct TimeReading {
    common::UtcMs utc;                  ///< effective instant: UTC derived from the OS wall fields + confirmed correction
    common::CivilDateTime wall;         ///< what the app shows: the zone's wall fields at `utc`
    common::CivilDateTime osWall;       ///< what Windows shows
    int zoneOffsetSeconds = 0;          ///< bundled-rule offset at `utc`
    int osOffsetSeconds = 0;            ///< Windows' offset at the same read
    std::int64_t correctionMs = 0;      ///< confirmed correction in effect
    WallKind osWallKind = WallKind::Unique;
    unsigned warnings = kTimeWarningNone;
};

enum class ProposalOutcome {
    IgnoredSmall,          ///< |phone - wall| < 2 minutes: nothing to do
    RejectedBeforeBuild,   ///< phone time earlier than the build time: the phone clock is wrong
    RejectedOutOfRange,    ///< phone time after year 9999, or a correction of more than 400 years
    NeedsConfirmation,     ///< pending: show `proposedWall` on the wall and wait for a key press there
    Suppressed,            ///< >= 2 minutes, but within 10 minutes of a declined or timed-out proposal: no panel (README 4.3)
};

struct TimeProposal {
    ProposalOutcome outcome = ProposalOutcome::IgnoredSmall;
    std::uint64_t id = 0;                 ///< NeedsConfirmation only; pass to confirmProposal
    std::int64_t deltaMs = 0;             ///< phone time - current effective time, at the moment the proposal arrived (set for
                                          ///< IgnoredSmall, NeedsConfirmation and Suppressed)
    common::CivilDateTime proposedWall;   ///< the phone's time in the mosque's zone (to show at the wall)
};

class TimeSource {
public:
    static constexpr std::int64_t kIgnoreBelowMs = 2 * common::kMsPerMinute;          // ruling 12
    static constexpr std::int64_t kProposalLifetimeMs = 60 * common::kMsPerSecond;    // protocol README 4.3: panel times out after 60 s [P]
    static constexpr std::int64_t kDeclineQuietMs = 10 * common::kMsPerMinute;        // protocol README 4.3: no re-prompt for 10 min [P]
    static constexpr std::int64_t kLastSeenWriteIntervalMs = 10 * common::kMsPerMinute;
    static constexpr std::int64_t kLastSeenToleranceMs = 10 * common::kMsPerMinute;   // small OS clock steps back are not a dead CMOS

    /// `buildTime`: when this binary was built (supplied by the app from build metadata). `clock` and `store` must outlive this.
    TimeSource(const common::Clock& clock, Zone zone, common::UtcMs buildTime, TimeStore& store);

    /// One reading. Advances the persisted last-seen stamp (at most every 10 minutes, never while a dead-CMOS warning is up).
    TimeReading read();

    /// The mosque's zone changed (settings).
    void setZone(Zone zone);
    const Zone& zone() const { return zone_; }

    /// A phone proposed its time (time.sync). Never changes the time by itself. Order (protocol README 4.3): out of range, before
    /// the build time, under 2 minutes (IgnoredSmall), inside the quiet window (Suppressed), else NeedsConfirmation. A new
    /// proposal replaces a pending one that is still within its 60 s; a pending one older than that timed out (a decline at
    /// receipt + 60 s) and opens the quiet window, so the app need not call discardProposal on timeout for the window to hold.
    TimeProposal proposeFromPhone(common::UtcMs phoneUtc);
    /// The wall confirmed the pending proposal `id` (key press at the wall). Errors: "time.no_pending_proposal",
    /// "time.proposal_mismatch", "time.proposal_expired", or the store's error (then nothing changes).
    common::Status confirmProposal(std::uint64_t id);
    /// The wall declined the pending proposal (Esc / cancel / panel timeout). For 10 minutes (inclusive) every proposal of 2
    /// minutes or more, for any time and from any device, is answered Suppressed (protocol README 4.3 "no nagging").
    void discardProposal();
    /// Wall-only (settings, a key press at the wall): the operator states that the time now shown is right, e.g. after fixing the
    /// Windows clock by hand. Resets the last-seen stamp to the current effective time (even backwards), and confirms the correction in effect, which clears a
    /// "before last seen" or "correction unconfirmed" warning that no phone sync could clear (a sync within 2 minutes is ignored). Also drops a pending
    /// proposal and ends the quiet window of a declined one. Returns the store's status.
    common::Status acknowledgeClock();
    bool hasPendingProposal() const { return pending_.has_value(); }

private:
    struct Derived {
        common::UtcMs osDerivedUtc;  // UTC from the OS wall fields, without correction
        WallKind kind = WallKind::Unique;
    };
    Derived deriveFromOs(const common::ClockReading& r) const;
    std::int64_t storedCorrection() const;
    bool correctionInDoubt() const;
    std::optional<common::UtcMs> storedLastSeen() const;

    struct Pending {
        std::uint64_t id = 0;
        std::int64_t deltaMs = 0;
        std::int64_t correctionAtProposal = 0;
        common::UtcMs receivedOsUtc;  // the OS clock's own UTC when the proposal arrived (expiry)
    };

    struct Declined {
        common::UtcMs atOsUtc;  // the OS clock's own UTC at the decline (or at the timeout)
    };
    void decline(common::UtcMs osUtcAt);

    const common::Clock& clock_;
    Zone zone_;
    common::UtcMs buildTime_;
    TimeStore& store_;
    std::optional<Pending> pending_;
    std::optional<Declined> declined_;
    std::uint64_t nextProposalId_ = 1;
};

}  // namespace mithnah::time
