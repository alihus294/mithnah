#include "onboarding/city_search.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>

#include "content/search.h"

namespace mithnah::onboarding {

namespace {
constexpr char kCode[] = "onboarding.cities_invalid";
constexpr double kPi = 3.14159265358979323846;
double rad(double deg) { return deg * kPi / 180.0; }
}  // namespace

double distanceKm(double lat1, double lng1, double lat2, double lng2) {
    const double dLat = rad(lat2 - lat1), dLng = rad(lng2 - lng1);
    const double a = std::sin(dLat / 2) * std::sin(dLat / 2) + std::cos(rad(lat1)) * std::cos(rad(lat2)) * std::sin(dLng / 2) * std::sin(dLng / 2);
    return 2 * 6371.0 * std::asin(std::min(1.0, std::sqrt(a)));
}

QString CitySearch::normalize(const QString& text) {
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

common::Result<CitySearch> CitySearch::fromJson(const QByteArray& json) {
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    if (root.value(QStringLiteral("schema")).toString() != QLatin1String("mithnah-cities/1")) return common::Error{kCode, "not a mithnah-cities/1 file"};
    CitySearch d;
    for (const QJsonValue& z : root.value(QStringLiteral("zones")).toArray()) d.zones_ << z.toString();
    QHash<int, QStringList> labels;
    for (const QJsonValue& v : root.value(QStringLiteral("shortcuts")).toArray()) {
        const QJsonObject o = v.toObject();
        Shortcut s;
        s.id = o.value(QStringLiteral("id")).toString();
        s.labelAr = o.value(QStringLiteral("ar")).toString();
        s.cityId = o.value(QStringLiteral("city")).toInt();
        if (s.id.isEmpty() || s.cityId == 0) continue;
        d.shortcuts_.push_back(s);
        labels[s.cityId] << s.labelAr;
    }
    const QJsonArray cities = root.value(QStringLiteral("cities")).toArray();
    d.rows_.reserve(static_cast<std::size_t>(cities.size()) + 1);
    for (const QJsonValue& v : cities) {
        const QJsonArray a = v.toArray();
        if (a.size() < 8) return common::Error{kCode, "a city row has fewer than 8 columns"};
        Row r;
        r.id = a[0].toInt();
        const QString name = a[1].toString();
        const QString nameAr = a[2].isNull() ? QString() : a[2].toString();
        const QString cc = a[3].toString();
        if (cc.size() == 2) {
            r.country[0] = cc[0].toLatin1();
            r.country[1] = cc[1].toLatin1();
        }
        r.lat = a[4].toDouble();
        r.lng = a[5].toDouble();
        r.zone = static_cast<qint16>(a[6].toInt());
        if (r.zone < 0 || r.zone >= d.zones_.size()) return common::Error{kCode, "a city row names a zone that is not in the table"};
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
    Row end;
    end.names = d.names_.size();
    end.keys = d.keys_.size();
    d.rows_.push_back(end);
    d.names_.squeeze();
    d.keys_.squeeze();
    return d;
}

City CitySearch::at(int index) const {
    const Row& r = rows_[static_cast<std::size_t>(index)];
    const Row& next = rows_[static_cast<std::size_t>(index) + 1];
    const QByteArray both = names_.mid(r.names, next.names - r.names);
    const int cut = both.indexOf('\n');
    City c;
    c.id = r.id;
    c.name = QString::fromUtf8(both.left(cut));
    c.nameAr = QString::fromUtf8(both.mid(cut + 1));
    c.country = QString::fromLatin1(r.country, 2);
    c.lat = r.lat;
    c.lng = r.lng;
    c.zone = zones_.value(r.zone);
    return c;
}

QVector<City> CitySearch::search(const QString& query, int limit) const {
    QVector<City> out;
    const QString whole = normalize(query);
    if (whole.isEmpty() || limit < 1) return out;
    const QList<QByteArray> tokens = whole.toUtf8().split(' ');
    const QByteArray prefix = '\n' + whole.toUtf8();
    std::vector<int> exact, first, rest;
    for (int i = 0; i + 1 < static_cast<int>(rows_.size()); ++i) {
        const int from = rows_[static_cast<std::size_t>(i)].keys;
        const int length = rows_[static_cast<std::size_t>(i) + 1].keys - from;
        const QByteArray keys = QByteArray::fromRawData(keys_.constData() + from, length);
        bool all = true;
        for (const QByteArray& t : tokens) all = all && keys.contains(t);
        if (!all) continue;
        // a name equal to the whole query first (typing "najaf" must not put Najafgarh above Najaf), then names starting with it, then the rest
        const bool isExact = keys.contains(prefix + '\n') || keys.endsWith(prefix);
        std::vector<int>& bucket = isExact ? exact : (keys.contains(prefix) ? first : rest);
        if (static_cast<int>(bucket.size()) < limit) bucket.push_back(i);
        if (static_cast<int>(exact.size()) >= limit) break;
    }
    first.insert(first.begin(), exact.begin(), exact.end());
    first.insert(first.end(), rest.begin(), rest.end());
    for (const int i : first) {
        if (out.size() >= limit) break;
        out.push_back(at(i));
    }
    return out;
}

std::optional<City> CitySearch::byId(int id) const {
    for (int i = 0; i + 1 < static_cast<int>(rows_.size()); ++i)
        if (rows_[static_cast<std::size_t>(i)].id == id) return at(i);
    return std::nullopt;
}

std::optional<City> CitySearch::nearest(double lat, double lng) const {
    int best = -1;
    double bestKm = 0;
    for (int i = 0; i + 1 < static_cast<int>(rows_.size()); ++i) {
        const Row& r = rows_[static_cast<std::size_t>(i)];
        const double km = distanceKm(lat, lng, r.lat, r.lng);
        if (best < 0 || km < bestKm) {
            best = i;
            bestKm = km;
        }
    }
    if (best < 0) return std::nullopt;
    return at(best);
}

}  // namespace mithnah::onboarding
