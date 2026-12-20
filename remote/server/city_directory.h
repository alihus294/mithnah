// The offline city list the phone searches (README 4.1 location.*). Interface plus the implementation over content/data/cities.json.
// The search rule is the one of tools/content/cityname.py (searchRule in the file): every word of the folded query occurs in the folded
// Arabic name, the folded English name, or the Arabic label of a shortcut that points at the city; tests/data/city_search_vectors.json
// is run against it. Order: cities one of whose names starts with the whole query first, then the file's order (largest first).
//
// The app may implement CityDirectory over another index (the onboarding screen's) instead; the server only uses the interface.
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>
#include <vector>

#include "common/result.h"

namespace mithnah::remote {

struct City {
    int id = 0;            ///< GeoNames id
    QString name;          ///< GeoNames ASCII name
    QString nameAr;        ///< empty when the table has none
    QString countryCode;   ///< two upper-case letters
    double lat = 0;
    double lng = 0;
    QString zone;          ///< IANA name
    QString displayName() const { return nameAr.isEmpty() ? name : nameAr; }
};

/// Great-circle distance (haversine, R = 6371 km).
double distanceKm(double lat1, double lng1, double lat2, double lng2);

class CityDirectory {
public:
    virtual ~CityDirectory() = default;
    virtual QVector<City> search(const QString& query, int limit) const = 0;
    virtual std::optional<City> byId(int id) const = 0;
    virtual std::optional<City> nearest(double lat, double lng) const = 0;

    // A directory that is read in the background (the app's CityTable, plan 3 of 1.0.2) is not ready at first. The commands that use it answer
    // Busy with retryAfterSec while it loads and Internal when it could not be read; they never wait for it on the wall's thread.
    // The defaults are for directories that are always there (JsonCityDirectory, the tests').
    /// The list can be searched now.
    virtual bool ready() const { return true; }
    /// The one attempt to read the list ended in an error: not ready now, and not going to be.
    virtual bool failed() const { return false; }
    /// Starts reading the list in the background when that has not been started yet; never blocks. A no-op once started.
    virtual void warm() const {}
};

/// Compact: names and search keys stay UTF-8 in one buffer each (about 3 MB for 34,277 cities), nothing is folded at query time but
/// the query.
class JsonCityDirectory final : public CityDirectory {
public:
    /// Errors: "remote.cities_invalid".
    static common::Result<JsonCityDirectory> fromJson(const QByteArray& json);

    QVector<City> search(const QString& query, int limit) const override;
    std::optional<City> byId(int id) const override;
    std::optional<City> nearest(double lat, double lng) const override;
    int size() const { return static_cast<int>(rows_.size()) - 1; }  // minus the sentinel
    City at(int index) const;

    /// cityname.py norm(): fold, drop apostrophes, punctuation to spaces.
    static QString normalize(const QString& text);

private:
    struct Row {
        double lat;
        double lng;
        qint32 id;
        qint32 names;      ///< offset of "name\nnameAr" in names_
        qint32 keys;       ///< offset of "key\nkey..." in keys_; both end where the next row's begins
        qint16 zone;
        char country[2];
    };
    std::vector<Row> rows_;  ///< plus one sentinel row
    QByteArray names_;
    QByteArray keys_;
    QStringList zones_;
};

}  // namespace mithnah::remote
