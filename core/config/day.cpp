#include "config/day.h"

#include "hijri/calendar_id.h"
#include "hijri/maghrib_pivot.h"

namespace mithnah::config {

std::optional<hijri::HijriDate> baseHijriDay(const Config& config, const common::CivilDate& wallDate, common::UtcMs now,
                                             std::optional<common::UtcMs> maghribToday) {
    const auto parsed = hijri::parseCalendarId(config.calendar.toStdString());
    const auto calendar = hijri::HijriCalendar::create(parsed ? parsed->id : hijri::CalendarId::Jafari);
    if (!calendar.ok()) return std::nullopt;
    const auto day = calendar.value().toHijri(hijri::pivotedDay(wallDate, now, maghribToday, config.features.maghribPivot).civil);
    if (!day.ok()) return std::nullopt;
    return day.value();
}

}  // namespace mithnah::config
