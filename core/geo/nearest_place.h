// The nearest named place to a point (phase 7 ruling 193): the wall says «قرب: {الاسم}، {المسافة} كم» for every coordinate, whatever
// its source, before saving it, so a typo or a paste that lands elsewhere is caught by a name the operator can read.
//
// Candidates: every row of the bundled city table (content/data/cities.json, handed in as a legacy_import::CityIndex) and every place
// of the build's region profile (config::buildRegion().places, which holds villages the city table does not). Distance is the
// great-circle distance on a sphere of radius 6371 km, the formula of the city table's own nearest search. At equal distance a
// profile place wins (its name is the one the region's people use). Pure; no file access.
#pragma once

#include <QString>
#include <QVector>

#include <optional>

#include "config/region_profile.h"
#include "legacy_import/city_index.h"

namespace mithnah::geo {

struct NearPlace {
    QString nameAr;           ///< the name to show: Arabic; a city the table names in no Arabic shows its GeoNames name
    double distanceKm = 0;
    bool fromProfile = false;  ///< one of the profile's places (else a row of the city table)
    qint64 cityId = 0;         ///< cities.json id, 0 for a profile place that is not a row of it
};

/// Great-circle distance in km (sphere of radius 6371 km).
double distanceKm(double lat1, double lng1, double lat2, double lng2);

/// The nearest of `places` and the rows of `cities` (either may be empty; `cities` may be null). Nothing when the point is not a valid
/// latitude/longitude or there is no candidate at all.
std::optional<NearPlace> nearestPlace(double lat, double lng, const legacy_import::CityIndex* cities,
                                      const QVector<config::RegionProfile::Place>& places);

}  // namespace mithnah::geo
