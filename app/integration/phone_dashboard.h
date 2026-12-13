// What the phone's home page shows (remote-protocol.schema.json, $defs/Dashboard without `connection`), as a pure function of the same things
// the wall computes from: config, data files, calendar, zone and ONE reading of the shared time source. The phone and the wall must never
// disagree, so every rule here is the wall's (app/wall/wall_model.cpp): the prayer day is the mosque's civil date, the Hijri day and the
// events turn at maghrib, "ليلة" lasts until fajr, a prayer time is cut (not rounded) to its minute. test_int_remote compares the two.
//
// requestFor() in wall_model.cpp is file-local, so the prayer request is built here a second time ("Needs from the wall" in README.md).
#pragma once

#include <QJsonObject>

#include <optional>

#include "config/schema.h"
#include "hijri/hijri_calendar.h"
#include "remote/server/wall_bridge.h"
#include "time/time_source.h"
#include "wall/wall_data.h"

namespace mithnah::integration {

struct DashboardInputs {
    const config::Config* config = nullptr;
    const wall::WallData* data = nullptr;
    const hijri::HijriCalendar* calendar = nullptr;   ///< the wall's, correction included; null: none could be built
    const time::Zone* zone = nullptr;
    time::TimeReading now;
    std::optional<int> cityId;                        ///< the city the location was chosen from, when known
};

/// Always fits the schema, whatever the clock and the config say (a dead clock battery shows year 2000 or 2100, never a refused message).
QJsonObject phoneDashboard(const DashboardInputs& in);

/// The month a correction would belong to: the month of the day the wall shows (after maghrib: of tomorrow), without any correction. The same
/// day as `hijri` above, because the phone sends back the month it sees.
std::optional<remote::HijriMonth> correctionMonth(const DashboardInputs& in);

}  // namespace mithnah::integration
