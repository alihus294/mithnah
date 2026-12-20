#include "wall/prayer_instants.h"

#include "config/day.h"

namespace mithnah::wall {

PrayerDayResult prayerDayFor(const config::Config& c, const WallData& data, const common::CivilDate& date) {
    PrayerDayResult out;
    if (c.method == QLatin1String("Auto") && !data.regions) return out;   // NoData
    static const prayer::RegionTable emptyRegions;
    auto r = prayer::calculateDay(config::prayerRequestFor(c, date), data.regions ? *data.regions : emptyRegions);
    if (r.ok()) {
        out.day = r.value();
        out.availability = PrayerAvailability::Available;
    } else {
        out.availability = prayer::isUnavailableAtLocation(r.error()) ? PrayerAvailability::UnavailableHere : PrayerAvailability::NoData;
    }
    return out;
}

}  // namespace mithnah::wall
