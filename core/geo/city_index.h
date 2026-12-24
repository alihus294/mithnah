// Nearest city with its IANA zone, from content/data/cities.json (schema "mithnah-cities/1"; rows [id, name, ar, cc, lat, lng,
// zone index, pop]). It names the nearest city of a saved or proposed place.
#pragma once

#include <QByteArray>
#include <QString>

#include <optional>
#include <vector>

#include "common/result.h"

namespace mithnah::geo {

/// cities.json could not be parsed (a packaging error; the caller goes on without the table).
inline constexpr const char kErrCityTable[] = "geo.city_table";

struct NearestCity {
    qint64 id = 0;
    QString name;    ///< GeoNames ascii name
    QString nameAr;  ///< Arabic name, empty when the table has none
    QString zone;    ///< IANA zone
    double distanceKm = 0;
    /// The name the UI shows: Arabic when present, else the ascii name (cities.json displayRule).
    QString displayName() const { return nameAr.isEmpty() ? name : nameAr; }
};

class CityIndex {
public:
    /// Parses cities.json. Total: any input yields an index or kErrCityTable.
    static common::Result<CityIndex> fromJson(const QByteArray& json);

    /// The city with the smallest great-circle distance (haversine, R = 6371 km; so +179 and -179 degrees are neighbours). Ties go
    /// to the earlier row. Nothing for non-finite input or an empty table.
    std::optional<NearestCity> nearest(double lat, double lng) const;

    int size() const { return static_cast<int>(rows_.size()); }

private:
    struct Row {
        qint64 id;
        double lat;
        double lng;
        int zone;
        QString name;
        QString nameAr;
    };
    std::vector<Row> rows_;
    std::vector<QString> zones_;
};

}  // namespace mithnah::geo
