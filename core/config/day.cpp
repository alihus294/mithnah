#include "config/day.h"

#include "hijri/calendar_id.h"
#include "hijri/maghrib_pivot.h"

namespace mithnah::config {

prayer::DayRequest prayerRequestFor(const Config& c, const common::CivilDate& date) {
    prayer::DayRequest r;
    r.latitude = c.location.lat;
    r.longitude = c.location.lng;
    r.date = date;
    r.method = c.method.toStdString();
    r.madhab = c.madhab == QLatin1String("Hanafi") ? prayer::adhan::Madhab::Hanafi : prayer::adhan::Madhab::Shafi;
    r.adjustments.fajr = c.adjustmentsMinutes[0];
    r.adjustments.sunrise = c.adjustmentsMinutes[1];
    r.adjustments.dhuhr = c.adjustmentsMinutes[2];
    r.adjustments.asr = c.adjustmentsMinutes[3];
    r.adjustments.maghrib = c.adjustmentsMinutes[4];
    r.adjustments.isha = c.adjustmentsMinutes[5];
    r.maghribDelayMinutes = c.maghribDelayMinutes;
    return r;
}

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
