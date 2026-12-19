// What a config means for one day: the questions the wall, the settings screen, the place card and the phone's page all ask, answered once, so
// they cannot give different answers (COH-R3, COH-W1, ruling 553). Pure functions; the caller brings the time source's reading.
#pragma once

#include <optional>

#include "common/civil_date.h"
#include "config/schema.h"
#include "hijri/hijri_calendar.h"
#include "prayer/prayer_service.h"

namespace mithnah::config {

/// The request for the prayer times of one civil date of the mosque's wall clock: location, method, madhab, adjustments, maghrib delay. The only
/// place that turns a config into one; a caller that asks about another point or method changes those fields of the result.
prayer::DayRequest prayerRequestFor(const Config& config, const common::CivilDate& date);

/// The day of the operator's calendar WITHOUT any correction, for the moment the wall shows: its year and month are the month a correction would
/// belong to. `wallDate` and `now` are one reading of the time source (the confirmed correction included, never the raw OS clock);
/// `maghribToday` is the maghrib of `wallDate` as the wall shows it, none when there is none. With the pivot on, the evening already
/// belongs to the next day. An unknown calendar id counts as Jafari, as everywhere. nullopt: a date outside the calendar.
std::optional<hijri::HijriDate> baseHijriDay(const Config& config, const common::CivilDate& wallDate, common::UtcMs now,
                                             std::optional<common::UtcMs> maghribToday);

}  // namespace mithnah::config
