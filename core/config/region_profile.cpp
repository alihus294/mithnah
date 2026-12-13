#include "config/region_profile.h"

#include "region_profile_data.h"  // generated: <build>/core/config/generated/

namespace mithnah::config {

const RegionProfile& buildRegion() {
    static const RegionProfile p = [] {
        RegionProfile r;
        r.id = QString::fromLatin1(generated::kRegionId);
        r.cityId = generated::kRegionCityId;
        r.placeNameAr = QString::fromUtf8(generated::kRegionPlaceNameAr);
        r.lat = generated::kRegionLat;
        r.lng = generated::kRegionLng;
        r.zone = QString::fromLatin1(generated::kRegionZone);
        r.method = QString::fromLatin1(generated::kRegionMethod);
        r.calendar = QString::fromLatin1(generated::kRegionCalendar);
        return r;
    }();
    return p;
}

}  // namespace mithnah::config
