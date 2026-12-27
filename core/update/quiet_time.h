// When may a staged update be applied? (DIRECTOR-VERDICT "Updates": "no slideshow or tracker open, not within 10 minutes before or 30
// after a prayer, preferably 02:00-03:30, or next start"; "next start" is not a trigger of its own, ruling 138: the app arms only on schedule
// or at the operator's request, and a start after a cut is the launcher's business.) A pure function of injected inputs: the time comes from the caller's Clock,
// the prayer instants from core/prayer (prayerInstantsAround), the activity from an AppState adapter (ActivityView, implemented by the
// app; this module does not include app headers).
//
// Rules, in order:
//   1. slideshow open or tracker open -> Wait (every trigger);
//   2. trigger Scheduled and the clock is held (ClockHold) -> Wait: while the wall's time is certainly wrong nobody can tell night from prayer
//      time, and a time that lives only in this run would be lost by the very restart. A person's own act goes on to the next rules;
//   3. now within [prayer - 10 min, prayer + 30 min] of fajr, dhuhr, asr, maghrib or isha of yesterday, today or tomorrow -> Wait
//      (every trigger: a restart must never blank the wall around an adhan). Prayer times unknown (polar guard, bad location):
//      this rule is skipped, so an update can never be blocked forever by missing times;
//   4. trigger OperatorRequest -> ApplyNow;
//   5. Scheduled: local time in [02:00, 03:30) -> ApplyNow. Otherwise, once the update has waited kPreferredWindowGraceMs (48 h)
//      since it was staged, any moment that passed rules 1-3 -> ApplyNow ("preferably": at high latitudes fajr can sit inside the
//      window every night). Else Wait.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "common/civil_date.h"
#include "prayer/prayer_service.h"

namespace mithnah::update {

constexpr std::int64_t kBeforePrayerMs = 10LL * 60 * 1000;
constexpr std::int64_t kAfterPrayerMs = 30LL * 60 * 1000;
constexpr std::int64_t kQuestionHourMs = 60LL * 60 * 1000;
constexpr int kWindowStartMinute = 2 * 60;        // 02:00 local
constexpr int kWindowEndMinute = 3 * 60 + 30;     // 03:30 local (exclusive)
constexpr std::int64_t kPreferredWindowGraceMs = 48LL * 3600 * 1000;

/// What the wall is doing. The app implements this over AppState (work order 4-0).
class ActivityView {
public:
    virtual ~ActivityView() = default;
    virtual bool slideshowOpen() const = 0;
    virtual bool trackerOpen() const = 0;
};

enum class ApplyTrigger { Scheduled, OperatorRequest };
enum class QuietVerdict { ApplyNow, Wait };

/// Why nothing may restart the wall by itself, whatever the hour (R9; rulings 567, 641).
enum class ClockHold {
    None,
    Unset,           ///< the wall's time is certainly wrong (before this app was built): its hours and prayer times mean nothing
    LostAtRestart,   ///< the time shown is right, but the next start would show another one
};

struct QuietInputs {
    common::UtcMs now;
    common::CivilDateTime localNow;          ///< local wall time of `now` (core/time)
    std::vector<common::UtcMs> prayers;      ///< prayerInstantsAround(); empty = times unknown; the caller gives none while the clock is Unset
    ApplyTrigger trigger = ApplyTrigger::Scheduled;
    ClockHold clock = ClockHold::None;
    std::optional<common::UtcMs> stagedAt;   ///< when the update was staged, by the clock of `now` (for the 48 h grace); nothing: unknown, no grace
};

struct QuietDecision {
    QuietVerdict verdict = QuietVerdict::Wait;
    /// Stable reason for the log: slideshow_open, tracker_open, clock_unset, clock_lost_at_restart, near_prayer, outside_window, operator, window, grace.
    std::string reason;
};

QuietDecision decideQuiet(const QuietInputs& in, const ActivityView& activity);

/// Rule 3 alone: `now` lies within [prayer - kBeforePrayerMs, prayer + kAfterPrayerMs] of any of `prayers` (both bounds included). An empty
/// list (times unknown) is never near.
bool nearPrayer(common::UtcMs now, const std::vector<common::UtcMs>& prayers);

/// Ruling 895: `now` lies within an hour of any of `prayers`, before or after (both bounds included): nobody is asked about an update on a stick
/// then. A rule of the question alone; when an update may be applied is decideQuiet's.
bool withinQuestionHour(common::UtcMs now, const std::vector<common::UtcMs>& prayers);

/// Fajr, dhuhr, asr, maghrib and isha of request.date - 1, request.date and request.date + 1 (request.date = today's local civil
/// date). Days the service cannot compute (polar guard, invalid result, out of range) are skipped; all three failing gives an empty
/// list (= unknown).
std::vector<common::UtcMs> prayerInstantsAround(const prayer::DayRequest& request, const prayer::RegionTable& regions);

}  // namespace mithnah::update
