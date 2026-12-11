#include "legacy_import/city_index.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

#include <algorithm>
#include <cmath>

#include "legacy_import/errors.h"

namespace mithnah::legacy_import {

namespace {

common::Error tableError(const std::string& what) { return common::Error{kErrCityTable, "cities.json: " + what}; }

double haversineKm(double lat1, double lng1, double lat2, double lng2) {
    constexpr double kDeg = 3.14159265358979323846 / 180.0;
    const double dLat = (lat2 - lat1) * kDeg;
    const double dLng = (lng2 - lng1) * kDeg;
    const double a = std::sin(dLat / 2) * std::sin(dLat / 2)
                     + std::cos(lat1 * kDeg) * std::cos(lat2 * kDeg) * std::sin(dLng / 2) * std::sin(dLng / 2);
    return 2 * 6371.0 * std::asin(std::sqrt(std::min(1.0, a)));
}

}  // namespace

common::Result<CityIndex> CityIndex::fromJson(const QByteArray& json) {
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return tableError("not a JSON object");
    const QJsonObject root = doc.object();
    if (root.value(QLatin1String("schema")) != QJsonValue(QStringLiteral("mithnah-cities/1"))) return tableError("unknown schema");
    const QJsonValue zones = root.value(QLatin1String("zones"));
    const QJsonValue cities = root.value(QLatin1String("cities"));
    if (!zones.isArray() || !cities.isArray()) return tableError("zones/cities missing");
    CityIndex index;
    for (const QJsonValue& z : zones.toArray()) {
        if (!z.isString() || z.toString().isEmpty()) return tableError("zone is not a string");
        index.zones_.push_back(z.toString());
    }
    const QJsonArray rows = cities.toArray();
    index.rows_.reserve(static_cast<std::size_t>(rows.size()));
    for (const QJsonValue& r : rows) {
        const QJsonArray a = r.toArray();
        if (a.size() != 8 || !a.at(0).isDouble() || !a.at(1).isString() || !(a.at(2).isString() || a.at(2).isNull())
            || !a.at(4).isDouble() || !a.at(5).isDouble() || !a.at(6).isDouble()) {
            return tableError("malformed row");
        }
        const double lat = a.at(4).toDouble();
        const double lng = a.at(5).toDouble();
        const double zone = a.at(6).toDouble();
        if (!(lat >= -90 && lat <= 90) || !(lng >= -180 && lng <= 180) || zone < 0
            || zone >= static_cast<double>(index.zones_.size()) || zone != std::floor(zone)) {
            return tableError("row out of range");
        }
        index.rows_.push_back(Row{static_cast<qint64>(a.at(0).toDouble()), lat, lng, static_cast<int>(zone), a.at(1).toString(),
                                  a.at(2).isString() ? a.at(2).toString() : QString()});
    }
    return index;
}

std::optional<NearestCity> CityIndex::nearest(double lat, double lng) const {
    if (!std::isfinite(lat) || !std::isfinite(lng) || rows_.empty()) return std::nullopt;
    std::size_t best = 0;
    double bestKm = haversineKm(lat, lng, rows_[0].lat, rows_[0].lng);
    for (std::size_t i = 1; i < rows_.size(); ++i) {
        const double km = haversineKm(lat, lng, rows_[i].lat, rows_[i].lng);
        if (km < bestKm) {
            bestKm = km;
            best = i;
        }
    }
    const Row& r = rows_[best];
    return NearestCity{r.id, r.name, r.nameAr, zones_[static_cast<std::size_t>(r.zone)], bestKm};
}

}  // namespace mithnah::legacy_import
