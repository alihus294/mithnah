// The wall's content as a pure function (work order 4-2): (config, the instant, the data) -> WallState, plus the schedule the tracker
// needs and the time until anything shown can change. No widgets, no timers, no clock reads: the controller feeds it the instant.
//
// Which day is which (spec, "maghrib vs midnight"):
//   - the prayer day and the Gregorian date turn at LOCAL civil midnight (the zone's wall fields);
//   - the Hijri date, today's events and the occasion turn at MAGHRIB (hijri::pivotedDay, config features.maghribPivot), once, and
//     do not turn again at midnight.
#pragma once

#include <QString>

#include <optional>

#include "common/civil_date.h"
#include "config/schema.h"
#include "hijri/hijri_calendar.h"
#include "time/zone.h"
#include "tracker/prayer_select.h"
#include "wall/wall_data.h"
#include "wall/wall_state.h"

namespace mithnah::wall {

/// Everything except "now" that a WallState depends on.
struct WallContext {
    config::Config config;
    const WallData* data = nullptr;                  ///< required
    const hijri::HijriCalendar* calendar = nullptr;  ///< null: no Hijri date, no events
    const time::Zone* zone = nullptr;                ///< null: prayer times are shown in the OS offset of the reading
    bool restoreWarning = false;                     ///< the settings were restored from a backup or reset to the defaults: a warning row
    bool restoreIncomplete = false;                  ///< a backup restore was cut off (marker file): the same row says "run it again" and wins over restoreWarning
    bool securityFile = false;                       ///< the security file cannot be read after the quiet re-reads (UX-B6, ruling 817): the same row, second in its order
    UpdateNote updateNote = UpdateNote::None;        ///< the last update (D8): shares that row, below both; hidden by computeWall while the time or the prayer times are in doubt
};

/// One reading of the application's time (core/time TimeReading reduced to what the wall uses).
struct Moment {
    common::UtcMs utc;
    common::CivilDateTime wall;     ///< the mosque's local date and time (what the clock shows)
    int offsetSeconds = 0;          ///< wall - utc, for formatting prayer instants when there is no zone
    unsigned warnings = 0;          ///< time::TimeWarning bits
    bool tied = false;              ///< time::TimeReading::tied: a phone's time that is kept, so a zone warning does not stop the countdown (item 70)
    bool noTimeSource = false;      ///< no time source could be made (the bundled zone data did not load): the wall says so (ruling 105)
};

struct WallComputation {
    WallState state;
    tracker::PrayerSchedule schedule;    ///< yesterday's isha and today's times, for the tracker's first prayer
    std::optional<common::UtcMs> maghribToday;
    qint64 nextChangeMs = 60000;         ///< >= 1: the next instant at which something shown can differ (never more than a minute)
};

WallComputation computeWall(const WallContext& context, const Moment& now);

/// How long the 12 s rotation of several events of one day lasts per event.
inline constexpr qint64 kEventRotationMs = 12000;

}  // namespace mithnah::wall
