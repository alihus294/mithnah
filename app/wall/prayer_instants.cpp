#include "wall/prayer_instants.h"

namespace mithnah::wall {

prayer::DayRequest prayerRequestFor(const config::Config& c, const common::CivilDate& date) {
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

PrayerDayResult prayerDayFor(const config::Config& config, const WallData& data, const common::CivilDate& date) {
    PrayerDayResult out;
    if (config.method == QLatin1String("Auto") && !data.regions) return out;   // NoData
    static const prayer::RegionTable emptyRegions;
    auto r = prayer::calculateDay(prayerRequestFor(config, date), data.regions ? *data.regions : emptyRegions);
    if (r.ok()) {
        out.day = r.value();
        out.availability = PrayerAvailability::Available;
    } else {
        out.availability = prayer::isUnavailableAtLocation(r.error()) ? PrayerAvailability::UnavailableHere : PrayerAvailability::NoData;
    }
    return out;
}

}  // namespace mithnah::wall
