// Which prayer the tracker starts on (work order 4-0), as a pure function of instants: no clock, no zone, no date arithmetic here, so
// it cannot depend on TZ. The caller (the wall) passes yesterday's isha and today's times, computed for the mosque's local dates, and
// whether today is Friday there.
//
// Rule: among yesterday's isha and today's fajr, dhuhr, asr, maghrib, isha, the LATEST one whose time is <= now (an equal time counts).
//   - After midnight and before today's fajr that is yesterday's isha (old defect: nothing matched and the previous selection stuck);
//   - on Friday today's dhuhr slot means jumuah, 2 rakahs (old defect: the Friday preset was never selected automatically). From dhuhr
//     until asr it is jumuah; from asr on it is asr, maghrib, isha as on any day.
//   - sunrise is never a candidate (no congregation).
// When nothing qualifies (no times known, or now is before every one) there is no choice: the caller keeps the current selection.
#pragma once

#include <optional>

#include "common/civil_date.h"
#include "prayer/prayer_service.h"
#include "tracker/tracker.h"

namespace mithnah::tracker {

struct PrayerSchedule {
    std::optional<common::UtcMs> yesterdayIsha;
    std::optional<common::UtcMs> fajr;
    std::optional<common::UtcMs> dhuhr;
    std::optional<common::UtcMs> asr;
    std::optional<common::UtcMs> maghrib;
    std::optional<common::UtcMs> isha;
    bool todayIsFriday = false;
    bool timeUnset = false;   ///< the wall has no time (ruling 682): no times above, and the tracker opens with no prayer chosen
};

std::optional<Prayer> autoSelectPrayer(const PrayerSchedule& schedule, common::UtcMs now);

/// The schedule of two consecutive local days from the prayer service (either may be missing: polar day, error). Friday is the
/// weekday of today's civil date (PrayerDay::date, the mosque's local date).
PrayerSchedule scheduleFromDays(const std::optional<prayer::PrayerDay>& yesterday, const std::optional<prayer::PrayerDay>& today);

}  // namespace mithnah::tracker
