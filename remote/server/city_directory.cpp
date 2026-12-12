#include "remote/server/city_directory.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cmath>
#include <limits>

#include "content/search.h"

namespace mithnah::remote {

double distanceKm(double lat1, double lng1, double lat2, double lng2) {
    constexpr double kRadians = 3.14159265358979323846 / 180.0;
    const double dLat = (lat2 - lat1) * kRadians;
    const double dLng = (lng2 - lng1) * kRadians;
    const double a = std::sin(dLat / 2) * std::sin(dLat / 2) +
                     std::cos(lat1 * kRadians) * std::cos(lat2 * kRadians) * std::sin(dLng / 2) * std::sin(dLng / 2);
    return 2 * 6371.0 * std::asin(std::min(1.0, std::sqrt(a)));
}

QString JsonCityDirectory::normalize(const QString& text) {
    const QString folded = content::foldForSearch(text);
    QString out;
    out.reserve(folded.size());
    for (const QChar c : folded) {
        switch (c.unicode()) {
            case '\'': case 0x2019: case '`': case 0x2018: break;
            case '-': case '.': case ',': case 0x060C: case '(': case ')': out += QLatin1Char(' '); break;
            default: out += c;
        }
    }
    return out.simplified();
}

common::Result<JsonCityDirectory> JsonCityDirectory::fromJson(const QByteArray& json) {
    constexpr char kCode[] = "remote.cities_invalid";
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    if (root.value(QStringLiteral("schema")).toString() != QLatin1String("mithnah-cities/1")) return common::Error{kCode, "not a mithnah-cities/1 file"};
    JsonCityDirectory d;
    const QJsonArray zones = root.value(QStringLiteral("zones")).toArray();
    for (const QJsonValue& z : zones) d.zones_.append(z.toString());
    QHash<int, QStringList> labels;
    const QJsonArray shortcuts = root.value(QStringLiteral("shortcuts")).toArray();
    for (const QJsonValue& s : shortcuts) labels[s[QStringLiteral("city")].toInt()].append(s[QStringLiteral("ar")].toString());

    const QJsonArray cities = root.value(QStringLiteral("cities")).toArray();
    d.rows_.reserve(static_cast<std::size_t>(cities.size()) + 1);
    for (const QJsonValue& v : cities) {
        const QJsonArray c = v.toArray();
        Row r{};
        r.id = c.at(0).toInt();
        const QString name = c.at(1).toString();
        const QString nameAr = c.at(2).toString();
        const QByteArray country = c.at(3).toString().toLatin1();
        r.lat = c.at(4).toDouble(std::numeric_limits<double>::quiet_NaN());
        r.lng = c.at(5).toDouble(std::numeric_limits<double>::quiet_NaN());
        const int zone = c.at(6).toInt(-1);
        if (r.id < 1 || name.isEmpty() || country.size() != 2 || !(std::abs(r.lat) <= 90) || !(std::abs(r.lng) <= 180) || zone < 0 ||
            zone >= d.zones_.size()) {
            return common::Error{kCode, "bad city row " + std::to_string(d.rows_.size())};
        }
        r.zone = static_cast<qint16>(zone);
        r.country[0] = country.at(0);
        r.country[1] = country.at(1);
        r.names = d.names_.size();
        r.keys = d.keys_.size();
        d.names_ += name.toUtf8() + '\n' + nameAr.toUtf8();
        QStringList keys;
        if (!nameAr.isEmpty()) keys << normalize(nameAr);
        keys << normalize(name);
        for (const QString& l : labels.value(r.id)) keys << normalize(l);
        d.keys_ += '\n' + keys.join(QLatin1Char('\n')).toUtf8();  // every key follows a '\n', so "starts with" is one search
        d.rows_.push_back(r);
    }
    if (d.rows_.empty()) return common::Error{kCode, "no cities"};
    Row end{};
    end.names = d.names_.size();
    end.keys = d.keys_.size();
    d.rows_.push_back(end);
    d.names_.squeeze();
    d.keys_.squeeze();
    return d;
}

City JsonCityDirectory::at(int index) const {
    const Row& r = rows_[static_cast<std::size_t>(index)];
    const Row& next = rows_[static_cast<std::size_t>(index) + 1];
    const QByteArray both = names_.mid(r.names, next.names - r.names);
    const int cut = both.indexOf('\n');
    City c;
    c.id = r.id;
    c.name = QString::fromUtf8(both.left(cut));
    c.nameAr = QString::fromUtf8(both.mid(cut + 1));
    c.countryCode = QString::fromLatin1(r.country, 2);
    c.lat = r.lat;
    c.lng = r.lng;
    c.zone = zones_.at(r.zone);
    return c;
}

QVector<City> JsonCityDirectory::search(const QString& query, int limit) const {
    QVector<City> out;
    const QString whole = normalize(query);
    if (whole.isEmpty() || limit < 1) return out;
    const QList<QByteArray> tokens = whole.toUtf8().split(' ');
    const QByteArray prefix = '\n' + whole.toUtf8();
    std::vector<int> first, rest;
    for (int i = 0; i + 1 < static_cast<int>(rows_.size()); ++i) {
        const int from = rows_[static_cast<std::size_t>(i)].keys;
        const int length = rows_[static_cast<std::size_t>(i) + 1].keys - from;
        const QByteArray keys = QByteArray::fromRawData(keys_.constData() + from, length);
        bool all = true;
        for (const QByteArray& t : tokens) all = all && keys.contains(t);
        if (!all) continue;
        std::vector<int>& bucket = keys.contains(prefix) ? first : rest;
        if (static_cast<int>(bucket.size()) < limit) bucket.push_back(i);
        if (static_cast<int>(first.size()) >= limit) break;
    }
    first.insert(first.end(), rest.begin(), rest.end());
    for (const int i : first) {
        if (out.size() >= limit) break;
        out.append(at(i));
    }
    return out;
}

std::optional<City> JsonCityDirectory::byId(int id) const {
    for (int i = 0; i + 1 < static_cast<int>(rows_.size()); ++i) {
        if (rows_[static_cast<std::size_t>(i)].id == id) return at(i);
    }
    return std::nullopt;
}

std::optional<City> JsonCityDirectory::nearest(double lat, double lng) const {
    int best = -1;
    double bestKm = std::numeric_limits<double>::infinity();
    for (int i = 0; i + 1 < static_cast<int>(rows_.size()); ++i) {
        const double km = distanceKm(lat, lng, rows_[static_cast<std::size_t>(i)].lat, rows_[static_cast<std::size_t>(i)].lng);
        if (km < bestKm) {
            bestKm = km;
            best = i;
        }
    }
    if (best < 0) return std::nullopt;
    return at(best);
}

}  // namespace mithnah::remote
