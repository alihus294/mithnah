#include "geo/nearest_place.h"

#include <algorithm>
#include <cmath>

namespace mithnah::geo {

double distanceKm(double lat1, double lng1, double lat2, double lng2) {
    constexpr double kDeg = 3.14159265358979323846 / 180.0;
    const double dLat = (lat2 - lat1) * kDeg;
    const double dLng = (lng2 - lng1) * kDeg;
    const double a = std::sin(dLat / 2) * std::sin(dLat / 2)
                     + std::cos(lat1 * kDeg) * std::cos(lat2 * kDeg) * std::sin(dLng / 2) * std::sin(dLng / 2);
    return 2 * 6371.0 * std::asin(std::sqrt(std::min(1.0, a)));
}

std::optional<NearPlace> nearestPlace(double lat, double lng, const legacy_import::CityIndex* cities,
                                      const QVector<config::RegionProfile::Place>& places) {
    if (!std::isfinite(lat) || !std::isfinite(lng) || lat < -90 || lat > 90 || lng < -180 || lng > 180) return std::nullopt;
    std::optional<NearPlace> best;
    for (const config::RegionProfile::Place& p : places) {
        const double d = distanceKm(lat, lng, p.lat, p.lng);
        if (!best || d < best->distanceKm) best = NearPlace{p.nameAr, d, true, p.cityId};
    }
    if (cities) {
        if (const std::optional<legacy_import::NearestCity> c = cities->nearest(lat, lng)) {
            // Strictly nearer only: at equal distance the profile's place keeps its name.
            if (!best || c->distanceKm < best->distanceKm) best = NearPlace{c->displayName(), c->distanceKm, false, c->id};
        }
    }
    return best;
}

}  // namespace mithnah::geo
