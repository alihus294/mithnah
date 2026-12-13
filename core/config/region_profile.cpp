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
        for (int i = 0; i < generated::kRegionPlaceCount; ++i) {
            RegionProfile::Place place;
            place.cityId = generated::kRegionPlaceCityIds[i];
            place.nameAr = QString::fromUtf8(generated::kRegionPlaceNamesAr[i]);
            place.lat = generated::kRegionPlaceLats[i];
            place.lng = generated::kRegionPlaceLngs[i];
            const QString alt = QString::fromUtf8(generated::kRegionPlaceAlt[i]);
            if (!alt.isEmpty()) place.altNames = alt.split(QChar(0x1F));
            r.places.push_back(place);
        }
        r.placeOwnCount = generated::kRegionPlaceOwnCount;
        r.radiusKm = generated::kRegionRadiusKm;
        return r;
    }();
    return p;
}

QByteArray builtInRegionsJson() { return QByteArray(generated::kRegionsJson); }

}  // namespace mithnah::config
