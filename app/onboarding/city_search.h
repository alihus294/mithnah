// The offline city list of the first-run screen and the settings location picker (content/data/cities.json, schema mithnah-cities/1):
// search, the 16 shortcuts, the nearest city of a point. QtCore only, no widgets, no file access (the caller hands the bytes in).
//
// The search rule is the one in the file's own "searchRule" (tools/content/cityname.py): a query matches a city when every word of the
// folded query occurs in the folded Arabic name, the folded English name, or the folded Arabic label of a shortcut that points at the
// city; tests/data/city_search_vectors.json runs against it. Order: cities with a name equal to the whole query, then cities one of whose names starts with it,
// then the rest, each in the file's order (the largest cities first).
//
// NOTE for the director (open item): remote/server/city_directory.h (5A) has the same rule over the same file for the phone. core/
// legacy_import::CityIndex only has nearest(). Three copies of one rule is one too many; unifying them is a core change (not in 4-4).
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>
#include <vector>

#include "common/result.h"

namespace mithnah::onboarding {

struct City {
    int id = 0;
    QString name;        ///< GeoNames ASCII name
    QString nameAr;      ///< empty when the file has none
    QString country;     ///< ISO 3166 alpha-2
    double lat = 0;
    double lng = 0;
    QString zone;        ///< IANA name
    QString displayName() const { return nameAr.isEmpty() ? name : nameAr; }
};

struct Shortcut {
    QString id;
    QString labelAr;
    int cityId = 0;
};

/// Great-circle distance in km (haversine, R = 6371).
double distanceKm(double lat1, double lng1, double lat2, double lng2);

class CitySearch {
public:
    /// Error code "onboarding.cities_invalid".
    static common::Result<CitySearch> fromJson(const QByteArray& json);

    QVector<City> search(const QString& query, int limit) const;
    std::optional<City> byId(int id) const;
    std::optional<City> nearest(double lat, double lng) const;
    const QVector<Shortcut>& shortcuts() const { return shortcuts_; }
    int size() const { return static_cast<int>(rows_.size()) - 1; }
    City at(int index) const;

    /// cityname.py norm(): fold, drop apostrophes, punctuation to spaces, collapse spaces.
    static QString normalize(const QString& text);

private:
    struct Row {
        double lat = 0;
        double lng = 0;
        qint32 id = 0;
        qint32 names = 0;  ///< offset of "name\nnameAr" in names_
        qint32 keys = 0;   ///< offset of "\nkey\nkey..." in keys_; ends where the next row's begins
        qint16 zone = 0;
        char country[2] = {' ', ' '};
    };
    std::vector<Row> rows_;  ///< plus one sentinel row
    QByteArray names_;
    QByteArray keys_;
    QStringList zones_;
    QVector<Shortcut> shortcuts_;
};

}  // namespace mithnah::onboarding
