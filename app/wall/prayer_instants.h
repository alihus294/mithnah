// The day's prayer instants (UTC), computed exactly as the wall computes them: computeWall() calls these same functions, so the wall and
// anything else that needs the times (7-INT's phone page, ruling 125) never disagree. No Qt widgets, no state.
#pragma once

#include <optional>

#include "common/civil_date.h"
#include "config/schema.h"
#include "prayer/prayer_service.h"
#include "wall/wall_data.h"
#include "wall/wall_state.h"

namespace mithnah::wall {

/// The request for the prayer times of one civil date of the mosque's wall clock (location, method, madhab, adjustments, maghrib delay).
prayer::DayRequest prayerRequestFor(const config::Config& config, const common::CivilDate& date);

struct PrayerDayResult {
    std::optional<prayer::PrayerDay> day;                          ///< fajr, sunrise, dhuhr, asr, maghrib (with its delay), isha, midnight (UTC instants)
    PrayerAvailability availability = PrayerAvailability::NoData;  ///< Available when `day` is set; else why not (the wall's wording)
};

/// The times of `date`. "Auto" without the region table gives NoData (the wall shows no times then, rather than a fallback method's).
PrayerDayResult prayerDayFor(const config::Config& config, const WallData& data, const common::CivilDate& date);

}  // namespace mithnah::wall
