// The region profile gate (phase 7 rulings 180-186): every file in content/profiles/ is checked against the bundled data, and the
// profile compiled into this build is the one MITHNAH_REGION_PROFILE names. Each check also has a broken profile that it must refuse.
//
// Checks per profile: the format (content/profiles/README.md); the city id exists and the point matches its row (or a written
// coordinatesReason); the Arabic name is the city's or a shortcut's that points at it; the places (Arabic names, own ones within
// radiusKm, none within 500 m of another, cityId rows matching); the zone loads from content/tz; method and
// calendar ids are valid; region detection (content/data/regions.json) gives the profile's method for its point, or methodReason says
// why not; every pinned check computes to its expected minute; a config built from its defaults passes schema validation.
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>

#include "config/region_profile.h"
#include "config/schema.h"
#include "hijri/calendar_id.h"
#include "prayer/methods.h"
#include "prayer/prayer_service.h"
#include "prayer/regions.h"
#include "time/zone.h"

using namespace mithnah;

namespace {

const QString kProfilesDir = QStringLiteral(MITHNAH_CONTENT_DIR "/profiles");
const QString kTzDir = QStringLiteral(MITHNAH_CONTENT_DIR "/tz");

// Two places closer than this are one place listed twice (rulings 191, 198), unless both carry "distinct": true.
constexpr double kMinPlaceGapKm = 0.5;
// Rows the onboarding list shows without scrolling at 1280x720; the other-city shortcuts (the entries after ownCount) must fit in it
// (rulings 189, 197). PLACEHOLDER: set to the 12 other cities najaf keeps from today's list; U1's onboarding test is to pin the real
// number (location_overlay.cpp: list height / (linePitch(40) + px(22))), which core cannot compute.
constexpr int kVisibleShortcutRows = 12;

/// Great-circle distance, the same formula and radius as the bundled-data nearest search (legacy_import/city_index.cpp, geo/).
double haversineKm(double lat1, double lng1, double lat2, double lng2) {
    const double rad = 3.14159265358979323846 / 180.0;
    const double dLat = (lat2 - lat1) * rad;
    const double dLng = (lng2 - lng1) * rad;
    const double a = std::sin(dLat / 2) * std::sin(dLat / 2) + std::cos(lat1 * rad) * std::cos(lat2 * rad) * std::sin(dLng / 2) * std::sin(dLng / 2);
    return 2 * 6371.0 * std::asin(std::sqrt(std::min(1.0, a)));
}

bool hasArabicLetter(const QString& s) {
    for (QChar ch : s) {
        if (ch.unicode() >= 0x0621 && ch.unicode() <= 0x064A) return true;
    }
    return false;
}

QByteArray readFile(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
}

struct City {
    QString ar;
    double lat = 0;
    double lng = 0;
    QString zone;
};

struct Data {
    QHash<int, City> cities;
    QHash<int, QStringList> shortcutNames;  // city id -> Arabic labels of the shortcuts pointing at it
    std::optional<prayer::RegionTable> regions;
};

const Data& data() {
    static const Data d = [] {
        Data out;
        const QJsonObject root = QJsonDocument::fromJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/cities.json"))).object();
        const QJsonArray zones = root.value(QStringLiteral("zones")).toArray();
        for (const QJsonValue& v : root.value(QStringLiteral("cities")).toArray()) {
            const QJsonArray a = v.toArray();  // id, name, ar, cc, lat, lng, zone, pop
            out.cities.insert(a.at(0).toInt(), City{a.at(2).toString(), a.at(4).toDouble(), a.at(5).toDouble(),
                                                    zones.at(a.at(6).toInt()).toString()});
        }
        for (const QJsonValue& v : root.value(QStringLiteral("shortcuts")).toArray()) {
            const QJsonObject s = v.toObject();
            out.shortcutNames[s.value(QStringLiteral("city")).toInt()].append(s.value(QStringLiteral("ar")).toString());
        }
        auto regions = prayer::RegionTable::fromJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/regions.json")));
        if (regions) out.regions = regions.value();
        return out;
    }();
    return d;
}

bool isNumber(const QJsonValue& v) { return v.isDouble() && std::isfinite(v.toDouble()); }

bool keysWithin(const QJsonObject& o, const QSet<QString>& allowed) {
    for (const QString& k : o.keys()) {
        if (!allowed.contains(k)) return false;
    }
    return true;
}

bool nonEmptyText(const QJsonValue& v) { return v.isString() && !v.toString().isEmpty() && v.toString().trimmed() == v.toString(); }

/// The profile as a RegionProfile; only meaningful once checkProfile() found no format problem.
config::RegionProfile toProfile(const QJsonObject& j) {
    const QJsonObject p = j.value(QStringLiteral("place")).toObject();
    config::RegionProfile r;
    r.id = j.value(QStringLiteral("id")).toString();
    r.cityId = p.value(QStringLiteral("cityId")).toInt();
    r.placeNameAr = p.value(QStringLiteral("nameAr")).toString();
    r.lat = p.value(QStringLiteral("lat")).toDouble();
    r.lng = p.value(QStringLiteral("lng")).toDouble();
    r.zone = j.value(QStringLiteral("zone")).toString();
    r.method = j.value(QStringLiteral("method")).toString();
    r.calendar = j.value(QStringLiteral("calendar")).toString();
    const QJsonObject places = j.value(QStringLiteral("places")).toObject();
    for (const QJsonValue& v : places.value(QStringLiteral("list")).toArray()) {
        const QJsonObject e = v.toObject();
        config::RegionProfile::Place p;
        p.cityId = e.value(QStringLiteral("cityId")).toInt();
        p.nameAr = e.value(QStringLiteral("ar")).toString();
        p.lat = e.value(QStringLiteral("at")).toArray().at(0).toDouble();
        p.lng = e.value(QStringLiteral("at")).toArray().at(1).toDouble();
        for (const QJsonValue& a : e.value(QStringLiteral("alt")).toArray()) p.altNames << a.toString();
        r.places.push_back(p);
    }
    r.placeOwnCount = places.value(QStringLiteral("ownCount")).toInt();
    r.radiusKm = j.value(QStringLiteral("radiusKm")).toDouble();
    return r;
}

std::optional<int> prayerIndex(const QString& name) {
    static const QStringList names = {QStringLiteral("fajr"), QStringLiteral("sunrise"), QStringLiteral("dhuhr"),
                                      QStringLiteral("asr"),  QStringLiteral("maghrib"), QStringLiteral("isha")};
    const int i = names.indexOf(name);
    return i < 0 ? std::nullopt : std::optional<int>(i);
}

/// "HH:MM" of `prayer` on `date` for the profile's fresh-install config, as the wall shows it (adhan's nearest-minute rounding, the
/// profile's zone), or an error text.
QString computedTime(const config::RegionProfile& r, const time::Zone& zone, const common::CivilDate& date, int prayer) {
    const config::Config c = config::defaultConfigFor(r);
    prayer::DayRequest q;  // what wall::prayerRequestFor builds from that config
    q.latitude = c.location.lat;
    q.longitude = c.location.lng;
    q.date = date;
    q.method = c.method.toStdString();
    q.madhab = prayer::adhan::Madhab::Shafi;
    q.maghribDelayMinutes = c.maghribDelayMinutes;
    auto day = prayer::calculateDay(q, *data().regions);
    if (!day) return QStringLiteral("error ") + QString::fromStdString(day.error().code);
    const common::UtcMs at[] = {day.value().fajr, day.value().sunrise, day.value().dhuhr,
                                day.value().asr,  day.value().maghrib, day.value().isha};
    const common::CivilDateTime w = zone.wallAt(at[prayer]);
    return QStringLiteral("%1:%2").arg(w.hour, 2, 10, QLatin1Char('0')).arg(w.minute, 2, 10, QLatin1Char('0'));
}

/// Every problem of one profile file (empty = it passes the gate). `stem` is the file name without ".json".
QStringList checkProfile(const QByteArray& bytes, const QString& stem) {
    QStringList bad;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) return {QStringLiteral("format: not a JSON object")};
    const QJsonObject j = doc.object();

    // --- format ---
    for (const char* reserved : {"events", "marjas"}) {
        if (j.contains(QLatin1String(reserved)))
            bad << QStringLiteral("reserved: %1 is reserved for a later release (ruling 185), not used yet").arg(QLatin1String(reserved));
    }
    if (!keysWithin(j, {QStringLiteral("schema"), QStringLiteral("id"), QStringLiteral("place"), QStringLiteral("zone"),
                        QStringLiteral("method"), QStringLiteral("methodReason"), QStringLiteral("calendar"),
                        QStringLiteral("pinnedChecks"), QStringLiteral("radiusKm"), QStringLiteral("places"), QStringLiteral("placesSource"), QStringLiteral("events"),
                        QStringLiteral("marjas")}))
        bad << QStringLiteral("format: unknown key");
    if (j.value(QStringLiteral("schema")).toString() != QLatin1String("mithnah-region-profile/1")) bad << QStringLiteral("format: schema");
    const QString id = j.value(QStringLiteral("id")).toString();
    if (!QRegularExpression(QStringLiteral("^[a-z][a-z0-9_]*$")).match(id).hasMatch() || id != stem)
        bad << QStringLiteral("format: id must be [a-z][a-z0-9_]* and equal the file name");
    const QJsonObject place = j.value(QStringLiteral("place")).toObject();
    if (!j.value(QStringLiteral("place")).isObject()
        || !keysWithin(place, {QStringLiteral("cityId"), QStringLiteral("nameAr"), QStringLiteral("lat"), QStringLiteral("lng"),
                               QStringLiteral("coordinatesReason")})
        || !isNumber(place.value(QStringLiteral("cityId"))) || !nonEmptyText(place.value(QStringLiteral("nameAr")))
        || !isNumber(place.value(QStringLiteral("lat"))) || !isNumber(place.value(QStringLiteral("lng")))
        || (place.contains(QStringLiteral("coordinatesReason")) && !nonEmptyText(place.value(QStringLiteral("coordinatesReason")))))
        bad << QStringLiteral("format: place");
    for (const char* k : {"zone", "method", "calendar"}) {
        if (!nonEmptyText(j.value(QLatin1String(k)))) bad << QStringLiteral("format: %1").arg(QLatin1String(k));
    }
    if (j.contains(QStringLiteral("methodReason")) && !nonEmptyText(j.value(QStringLiteral("methodReason"))))
        bad << QStringLiteral("format: methodReason");
    if (j.contains(QStringLiteral("pinnedChecks")) && !j.value(QStringLiteral("pinnedChecks")).isArray())
        bad << QStringLiteral("format: pinnedChecks");
    if (!bad.isEmpty()) return bad;

    const config::RegionProfile r = toProfile(j);
    const Data& d = data();

    // --- city ---
    const double cityNumber = place.value(QStringLiteral("cityId")).toDouble();
    if (cityNumber != std::floor(cityNumber) || !d.cities.contains(r.cityId)) {
        bad << QStringLiteral("city: id %1 is not in cities.json").arg(cityNumber);
    } else {
        const City& c = d.cities.value(r.cityId);
        const bool samePoint = c.lat == r.lat && c.lng == r.lng;
        if (!samePoint && !place.contains(QStringLiteral("coordinatesReason")))
            bad << QStringLiteral("city: point %1,%2 is not the row's %3,%4 and no coordinatesReason")
                       .arg(r.lat, 0, 'g', 10).arg(r.lng, 0, 'g', 10).arg(c.lat, 0, 'g', 10).arg(c.lng, 0, 'g', 10);
        if (!samePoint && place.contains(QStringLiteral("coordinatesReason")))
            std::printf("PROFILE %s: point differs from city %d by reason: %s\n", qPrintable(r.id), r.cityId,
                        place.value(QStringLiteral("coordinatesReason")).toString().toUtf8().constData());
        if (r.placeNameAr != c.ar && !d.shortcutNames.value(r.cityId).contains(r.placeNameAr))
            bad << QStringLiteral("city: nameAr is neither the city's Arabic name nor a shortcut's that points at it");
    }

    // --- zone ---
    const auto zone = time::loadZone(kTzDir, r.zone);
    if (!zone) bad << QStringLiteral("zone: %1 does not load from content/tz (%2)").arg(r.zone, QString::fromStdString(zone.error().code));

    // --- method and calendar ---
    const std::string method = r.method.toStdString();
    const bool methodValid = prayer::isValidMethodId(method) && method != prayer::kAutoMethodId;
    if (!methodValid) bad << QStringLiteral("method: %1 is not one of the 15 concrete ids").arg(r.method);
    // The three ids the config schema stores (config/schema.cpp calendarIds()).
    const QStringList calendars = {QString::fromLatin1(hijri::calendarIdToString(hijri::CalendarId::Jafari)),
                                   QString::fromLatin1(hijri::calendarIdToString(hijri::CalendarId::UmmAlQura)),
                                   QString::fromLatin1(hijri::calendarIdToString(hijri::CalendarId::IslamicCivil))};
    if (!calendars.contains(r.calendar)) bad << QStringLiteral("calendar: %1 is not a calendar id").arg(r.calendar);

    // --- region detection ---
    if (!d.regions) {
        bad << QStringLiteral("region: regions.json did not load");
    } else if (methodValid) {
        const std::string detected = d.regions->defaultMethodFor(r.lat, r.lng);
        if (detected != method && !j.contains(QStringLiteral("methodReason")))
            bad << QStringLiteral("region: detection gives %1 here, the profile says %2, and no methodReason")
                       .arg(QString::fromStdString(detected), r.method);
    }

    // --- pinned checks ---
    const QJsonArray checks = j.value(QStringLiteral("pinnedChecks")).toArray();
    for (int i = 0; i < checks.size(); ++i) {
        const QJsonObject c = checks.at(i).toObject();
        const QDate date = QDate::fromString(c.value(QStringLiteral("date")).toString(), QStringLiteral("yyyy-MM-dd"));
        const std::optional<int> prayer = prayerIndex(c.value(QStringLiteral("prayer")).toString());
        const QString expected = c.value(QStringLiteral("expected")).toString();
        if (!checks.at(i).isObject() || !date.isValid() || !prayer
            || !QRegularExpression(QStringLiteral("^([01][0-9]|2[0-3]):[0-5][0-9]$")).match(expected).hasMatch()
            || !keysWithin(c, {QStringLiteral("date"), QStringLiteral("prayer"), QStringLiteral("expected"), QStringLiteral("source")})) {
            bad << QStringLiteral("pinned: [%1] needs date YYYY-MM-DD, a prayer name and expected HH:MM").arg(i);
            continue;
        }
        if (!zone || !methodValid || !d.regions) continue;  // already reported
        const QString got = computedTime(r, zone.value(), common::CivilDate{date.year(), date.month(), date.day()}, *prayer);
        if (got != expected)
            bad << QStringLiteral("pinned: [%1] %2 %3 computes to %4, expected %5")
                       .arg(i)
                       .arg(c.value(QStringLiteral("date")).toString(), c.value(QStringLiteral("prayer")).toString(), got, expected);
    }

    // --- places (rulings 187/189/191) ---
    if (j.contains(QStringLiteral("places"))) {
        const QJsonObject places = j.value(QStringLiteral("places")).toObject();
        const QJsonArray list = places.value(QStringLiteral("list")).toArray();
        const QJsonValue own = places.value(QStringLiteral("ownCount"));
        const QJsonValue radius = j.value(QStringLiteral("radiusKm"));
        if (!j.value(QStringLiteral("places")).isObject() || !keysWithin(places, {QStringLiteral("ownCount"), QStringLiteral("list")})
            || list.isEmpty() || !isNumber(own) || own.toDouble() != std::floor(own.toDouble()) || own.toInt() < 0
            || own.toInt() > list.size()) {
            bad << QStringLiteral("places: needs a non-empty list and ownCount 0..its length");
        } else if (list.size() - own.toInt() > kVisibleShortcutRows) {
            bad << QStringLiteral("places: %1 other-city shortcuts do not fit the %2 rows shown without scrolling at 1280x720")
                       .arg(list.size() - own.toInt())
                       .arg(kVisibleShortcutRows);
        } else if (!isNumber(radius) || radius.toDouble() <= 0) {
            bad << QStringLiteral("places: radiusKm (a positive number) is required with places");
        } else {
            struct Seen {
                double lat;
                double lng;
                bool distinct;
            };
            QVector<Seen> points;
            for (int i = 0; i < list.size(); ++i) {
                const QJsonObject e = list.at(i).toObject();
                const QJsonArray at = e.value(QStringLiteral("at")).toArray();
                const QString ar = e.value(QStringLiteral("ar")).toString();
                const QString where = QStringLiteral("places: [%1] %2").arg(i).arg(ar);
                if (!list.at(i).isObject()
                    || !keysWithin(e, {QStringLiteral("cityId"), QStringLiteral("ar"), QStringLiteral("at"), QStringLiteral("alt"),
                                       QStringLiteral("proposed"), QStringLiteral("distinct"), QStringLiteral("geonameId")})
                    || (e.contains(QStringLiteral("proposed")) && !e.value(QStringLiteral("proposed")).isBool())
                    || (e.contains(QStringLiteral("distinct")) && !e.value(QStringLiteral("distinct")).isBool())
                    || at.size() != 2 || !isNumber(at.at(0)) || !isNumber(at.at(1)) || std::fabs(at.at(0).toDouble()) > 90
                    || std::fabs(at.at(1).toDouble()) > 180) {
                    bad << where + QStringLiteral(" needs at: [lat, lng] and only cityId, ar, at, alt, proposed, distinct, geonameId");
                    continue;
                }
                const double lat = at.at(0).toDouble();
                const double lng = at.at(1).toDouble();
                if (!nonEmptyText(e.value(QStringLiteral("ar"))) || !hasArabicLetter(ar)) bad << where + QStringLiteral(" has no Arabic name");
                for (const QJsonValue& a : e.value(QStringLiteral("alt")).toArray()) {
                    if (!nonEmptyText(a)) bad << where + QStringLiteral(" has an empty alternative spelling");
                }
                if (e.contains(QStringLiteral("alt")) && !e.value(QStringLiteral("alt")).isArray()) bad << where + QStringLiteral(" alt is not a list");
                if (e.contains(QStringLiteral("cityId"))) {
                    const int id = e.value(QStringLiteral("cityId")).toInt();
                    if (!isNumber(e.value(QStringLiteral("cityId"))) || !d.cities.contains(id))
                        bad << where + QStringLiteral(" cityId is not in cities.json");
                    else if (d.cities.value(id).lat != lat || d.cities.value(id).lng != lng)
                        bad << where + QStringLiteral(" at is not the coordinates of city %1").arg(id);
                }
                if (i < own.toInt() && haversineKm(r.lat, r.lng, lat, lng) > radius.toDouble())
                    bad << where + QStringLiteral(" is one of the region's own but %1 km from its point (radius %2 km)")
                                       .arg(haversineKm(r.lat, r.lng, lat, lng), 0, 'f', 1)
                                       .arg(radius.toDouble());
                const bool distinct = e.value(QStringLiteral("distinct")).toBool();
                for (int k = 0; k < points.size(); ++k) {
                    if (haversineKm(points.at(k).lat, points.at(k).lng, lat, lng) < kMinPlaceGapKm && !(distinct && points.at(k).distinct))
                        bad << where + QStringLiteral(" is closer than 500 m to [%1] and the two are not both marked distinct").arg(k);
                }
                points.push_back({lat, lng, distinct});
            }
        }
    }

    // --- schema validation of the defaults ---
    const QStringList invalid = config::validateConfig(config::defaultConfigFor(r));
    if (!invalid.isEmpty()) bad << QStringLiteral("schema: defaults break %1").arg(invalid.join(QLatin1Char(',')));
    return bad;
}

QStringList profileStems() {
    QStringList out;
    for (const QString& f : QDir(kProfilesDir).entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) out << f.chopped(5);
    return out;
}

QJsonObject profileObject(const QString& stem) {
    return QJsonDocument::fromJson(readFile(kProfilesDir + QLatin1Char('/') + stem + QStringLiteral(".json"))).object();
}

QByteArray bytesOf(const QJsonObject& o) { return QJsonDocument(o).toJson(); }

/// True when some problem starts with `prefix` (the check that must refuse a broken profile).
bool refusedBy(const QStringList& problems, const QString& prefix) {
    for (const QString& p : problems) {
        if (p.startsWith(prefix)) return true;
    }
    return false;
}

}  // namespace

class TestConfigProfiles : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QVERIFY2(data().regions.has_value(), "regions.json");
        QVERIFY(data().cities.size() > 30000);
    }

    // The gate itself: every profile in the folder passes.
    void everyProfilePasses_data() {
        QTest::addColumn<QString>("stem");
        const QStringList stems = profileStems();
        for (const QString& s : stems) QTest::newRow(qPrintable(s)) << s;
    }
    void everyProfilePasses() {
        QFETCH(QString, stem);
        const QStringList problems = checkProfile(readFile(kProfilesDir + QLatin1Char('/') + stem + QStringLiteral(".json")), stem);
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QStringLiteral("; "))));
    }

    void theFolderHoldsTheShippedProfiles() {
        const QStringList stems = profileStems();
        QVERIFY2(stems.contains(QStringLiteral("ahsa")), qPrintable(stems.join(QLatin1Char(','))));
        QVERIFY2(stems.contains(QStringLiteral("najaf")), qPrintable(stems.join(QLatin1Char(','))));
    }

    // Rulings 180-181: the compiled-in region is the file the build option names, and the fresh-install config is its defaults.
    void theBuildRegionIsTheChosenProfile() {
        const QString chosen = QStringLiteral(MITHNAH_REGION_PROFILE_NAME);
        const config::RegionProfile& b = config::buildRegion();
        QCOMPARE(b.id, chosen);
        const config::RegionProfile f = toProfile(profileObject(chosen));
        QCOMPARE(b.cityId, f.cityId);
        QCOMPARE(b.placeNameAr, f.placeNameAr);
        QCOMPARE(b.lat, f.lat);
        QCOMPARE(b.lng, f.lng);
        QCOMPARE(b.zone, f.zone);
        QCOMPARE(b.method, f.method);
        QCOMPARE(b.calendar, f.calendar);
        QCOMPARE(b.places.size(), f.places.size());
        for (int i = 0; i < b.places.size(); ++i) {
            QCOMPARE(b.places.at(i).cityId, f.places.at(i).cityId);
            QCOMPARE(b.places.at(i).nameAr, f.places.at(i).nameAr);
            QCOMPARE(b.places.at(i).lat, f.places.at(i).lat);
            QCOMPARE(b.places.at(i).lng, f.places.at(i).lng);
            QCOMPARE(b.places.at(i).altNames, f.places.at(i).altNames);
        }
        QCOMPARE(b.placeOwnCount, f.placeOwnCount);
        QCOMPARE(b.radiusKm, f.radiusKm);
        // Ruling 188's repair uses the regions table built in: the same bytes as the bundled file the gate checks.
        QCOMPARE(config::builtInRegionsJson(), readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/regions.json")));
        QVERIFY(config::defaultConfig() == config::defaultConfigFor(b));
        QCOMPARE(config::defaultConfig().location.name, b.placeNameAr);
    }

    // Ruling 186: the najaf profile gives exactly the defaults the app had before profiles (bfb5f40, dumped from configToJson).
    void najafIsTheOldDefaultsExactly() {
        const QByteArray before = QByteArrayLiteral(
            "{\"adjustmentsMinutes\":{\"asr\":0,\"dhuhr\":0,\"fajr\":0,\"isha\":0,\"maghrib\":0,\"sunrise\":0},\"announcementAutoHideSeconds\":0,"
            "\"announcementText\":\"\",\"calendar\":\"jafari\",\"clockFormat\":\"12\",\"features\":{\"announcementBanner\":false,"
            "\"autoContentToday\":false,\"autoLaunch\":false,\"configBackup\":true,\"kioskLock\":false,\"maghribPivot\":true,"
            "\"qiblaDisplay\":false,\"ramadanCountdown\":true},\"fiqh\":\"shia\",\"hideAsr\":false,\"hideIsha\":false,\"hijriCorrection\":null,"
            "\"imamList\":[],\"imamName\":\"\",\"location\":{\"lat\":32.0256,\"lng\":44.3269,\"name\":\"\xd8\xa7\xd9\x84\xd9\x86\xd8\xac\xd9\x81\"},"
            "\"locationAccuracyMeters\":null,\"locationFixedAt\":null,\"locationSource\":null,\"madhab\":\"Shafi\",\"maghribDelayMinutes\":0,"
            "\"marja\":null,\"method\":\"Jafari\",\"mosqueName\":\"\xd9\x85\xd8\xa6\xd8\xb0\xd9\x86\xd8\xa9\",\"occasionOverride\":\"auto\","
            "\"onboardingCompleted\":false,\"schemaVersion\":3,\"supportContact\":\"\",\"textSize\":\"large\",\"update\":{\"auto\":true},"
            "\"zone\":\"Asia/Baghdad\"}");
        const QByteArray now =
            QJsonDocument(config::configToJson(config::defaultConfigFor(toProfile(profileObject(QStringLiteral("najaf"))))))
                .toJson(QJsonDocument::Compact);
        QCOMPARE(QString::fromUtf8(now), QString::fromUtf8(before));
    }

    // Ruling 187: the najaf profile keeps today's onboarding list exactly (the 16 shortcuts of content/data/cities.json: their cities,
    // in order, under their labels).
    void najafKeepsTodaysShortcuts() {
        const QJsonObject root = QJsonDocument::fromJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/cities.json"))).object();
        QStringList today;
        for (const QJsonValue& v : root.value(QStringLiteral("shortcuts")).toArray())
            today << QString::number(v.toObject().value(QStringLiteral("city")).toInt()) + QLatin1Char(' ') + v.toObject().value(QStringLiteral("ar")).toString();
        const config::RegionProfile n = toProfile(profileObject(QStringLiteral("najaf")));
        QStringList listed;
        for (const auto& p : n.places) listed << QString::number(p.cityId) + QLatin1Char(' ') + p.nameAr;
        QCOMPARE(listed, today);
    }

    // Each check refuses a profile broken in its own way (so a passing gate means something).
    void eachCheckRefusesItsBreak_data() {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<QString>("stem");
        QTest::addColumn<QString>("refusedBy");
        const QJsonObject good = profileObject(QStringLiteral("ahsa"));
        auto withPlace = [&good](const char* k, const QJsonValue& v) {
            QJsonObject o = good;
            QJsonObject p = o.value(QStringLiteral("place")).toObject();
            p.insert(QLatin1String(k), v);
            o.insert(QStringLiteral("place"), p);
            return o;
        };
        auto with = [&good](const char* k, const QJsonValue& v) {
            QJsonObject o = good;
            o.insert(QLatin1String(k), v);
            return o;
        };
        auto pinned = [&with](const char* expected) {
            return with("pinnedChecks", QJsonArray{QJsonObject{{QStringLiteral("date"), QStringLiteral("2026-04-21")},
                                                               {QStringLiteral("prayer"), QStringLiteral("fajr")},
                                                               {QStringLiteral("expected"), QLatin1String(expected)}}});
        };
        QTest::newRow("not json") << QByteArray("{") << "ahsa" << "format";
        QTest::newRow("unknown key") << bytesOf(with("colour", QStringLiteral("x"))) << "ahsa" << "format";
        QTest::newRow("id is not the file name") << bytesOf(good) << "other" << "format";
        QTest::newRow("reserved events") << bytesOf(with("events", QJsonArray{})) << "ahsa" << "reserved";
        QTest::newRow("reserved marjas") << bytesOf(with("marjas", QJsonArray{})) << "ahsa" << "reserved";
        QTest::newRow("city id missing from the list") << bytesOf(withPlace("cityId", 1)) << "ahsa" << "city";
        QTest::newRow("point moved without a reason") << bytesOf(withPlace("lat", 25.4)) << "ahsa" << "city";
        QTest::newRow("name not the city's") << bytesOf(withPlace("nameAr", QStringLiteral("x"))) << "ahsa" << "city";
        QTest::newRow("zone not bundled") << bytesOf(with("zone", QStringLiteral("Asia/Nowhere"))) << "ahsa" << "zone";
        QTest::newRow("method Auto") << bytesOf(with("method", QStringLiteral("Auto"))) << "ahsa" << "method";
        QTest::newRow("method unknown") << bytesOf(with("method", QStringLiteral("Jafarii"))) << "ahsa" << "method";
        QTest::newRow("calendar unknown") << bytesOf(with("calendar", QStringLiteral("islamic-tbla"))) << "ahsa" << "calendar";
        QTest::newRow("method against detection") << bytesOf(with("method", QStringLiteral("UmmAlQura"))) << "ahsa" << "region";
        QTest::newRow("pinned time wrong") << bytesOf(pinned("03:00")) << "ahsa" << "pinned";
        QTest::newRow("pinned time malformed") << bytesOf(pinned("3:54")) << "ahsa" << "pinned";
        QTest::newRow("name with outer space") << bytesOf(withPlace("nameAr", QStringLiteral(" x"))) << "ahsa" << "format";
        auto entry = [](double lat, double lng, const char* ar, int cityId = 0) {
            QJsonObject e{{QStringLiteral("ar"), QString::fromUtf8(ar)}, {QStringLiteral("at"), QJsonArray{lat, lng}}};
            if (cityId) e.insert(QStringLiteral("cityId"), cityId);
            return e;
        };
        auto withPlaces = [&with](int own, const QJsonArray& list) {
            QJsonObject o = with("places", QJsonObject{{QStringLiteral("ownCount"), own}, {QStringLiteral("list"), list}});
            o.insert(QStringLiteral("radiusKm"), 35);
            return o;
        };
        const QJsonObject hufuf = entry(25.36467, 49.58764, "الهفوف", 109571);
        QTest::newRow("place without an Arabic name") << bytesOf(withPlaces(1, {hufuf, entry(25.40768, 49.59028, "Mubarraz")})) << "ahsa" << "places";
        QTest::newRow("own place outside the radius") << bytesOf(withPlaces(2, {hufuf, entry(26.56542, 50.0089, "القطيف", 108927)}))
                                                     << "ahsa" << "places";
        QTest::newRow("two places 300 m apart") << bytesOf(withPlaces(1, {hufuf, entry(25.36737, 49.58764, "قريبة")})) << "ahsa" << "places";
        {
            QJsonObject near = entry(25.36737, 49.58764, "قريبة");
            near.insert(QStringLiteral("distinct"), true);
            QTest::newRow("only one of a close pair marked distinct") << bytesOf(withPlaces(1, {hufuf, near})) << "ahsa" << "places";
        }
        {
            QJsonArray many{hufuf};
            for (int i = 0; i <= kVisibleShortcutRows; ++i) many.append(entry(30.0 + i, 40.0, "مدينة"));
            QTest::newRow("other-city shortcuts past the screen") << bytesOf(withPlaces(1, many)) << "ahsa" << "places";
        }
        QTest::newRow("cityId not in the data") << bytesOf(withPlaces(1, {hufuf, entry(25.5, 49.6, "مكان", 1)})) << "ahsa" << "places";
        QTest::newRow("cityId with other coordinates") << bytesOf(withPlaces(1, {entry(25.37, 49.58764, "الهفوف", 109571)})) << "ahsa" << "places";
        QTest::newRow("ownCount past the list") << bytesOf(withPlaces(2, {hufuf})) << "ahsa" << "places";
        {
            QJsonObject noRadius = withPlaces(1, {hufuf});
            noRadius.remove(QStringLiteral("radiusKm"));
            QTest::newRow("places without radiusKm") << bytesOf(noRadius) << "ahsa" << "places";
        }
        QTest::newRow("defaults fail the schema") << bytesOf(withPlace("nameAr", QStringLiteral("\x01"))) << "ahsa" << "schema";
    }
    void eachCheckRefusesItsBreak() {
        QFETCH(QByteArray, bytes);
        QFETCH(QString, stem);
        QFETCH(QString, refusedBy);
        const QStringList problems = checkProfile(bytes, stem);
        QVERIFY2(::refusedBy(problems, refusedBy + QLatin1Char(':')), qPrintable(problems.join(QStringLiteral("; "))));
    }

    // Ruling 198: two places closer than 500 m pass only when both are marked distinct.
    void aClosePairMarkedDistinctOnBothPasses() {
        QJsonObject o = profileObject(QStringLiteral("ahsa"));
        QJsonObject places = o.value(QStringLiteral("places")).toObject();
        QJsonArray list = places.value(QStringLiteral("list")).toArray();
        QJsonObject first = list.at(0).toObject();
        first.insert(QStringLiteral("distinct"), true);
        list.replace(0, first);
        list.insert(1, QJsonObject{{QStringLiteral("ar"), QStringLiteral("حي قريب")},
                                   {QStringLiteral("at"), QJsonArray{25.36737, 49.58764}},
                                   {QStringLiteral("distinct"), true}});
        places.insert(QStringLiteral("list"), list);
        places.insert(QStringLiteral("ownCount"), places.value(QStringLiteral("ownCount")).toInt() + 1);
        o.insert(QStringLiteral("places"), places);
        const QStringList problems = checkProfile(bytesOf(o), QStringLiteral("ahsa"));
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QStringLiteral("; "))));
    }

    // A village the bundled data does not have is a line in the profile (no cityId), with its spellings.
    void aPlaceOutsideTheDataIsALine() {
        QJsonObject o = profileObject(QStringLiteral("ahsa"));
        QJsonObject places = o.value(QStringLiteral("places")).toObject();
        QJsonArray list = places.value(QStringLiteral("list")).toArray();
        list.append(QJsonObject{{QStringLiteral("ar"), QStringLiteral("قرية تجريبية")},
                                {QStringLiteral("at"), QJsonArray{25.30, 49.70}},
                                {QStringLiteral("alt"), QJsonArray{QStringLiteral("Test village")}}});
        places.insert(QStringLiteral("list"), list);
        o.insert(QStringLiteral("places"), places);
        const QStringList problems = checkProfile(bytesOf(o), QStringLiteral("ahsa"));
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QStringLiteral("; "))));
    }

    void aWrittenReasonLetsTheMethodDiffer() {
        QJsonObject o = profileObject(QStringLiteral("ahsa"));
        o.insert(QStringLiteral("method"), QStringLiteral("UmmAlQura"));
        o.insert(QStringLiteral("methodReason"), QStringLiteral("the mosque follows the official calendar"));
        o.remove(QStringLiteral("pinnedChecks"));  // they belong to the profile's own method
        const QStringList problems = checkProfile(bytesOf(o), QStringLiteral("ahsa"));
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QStringLiteral("; "))));
    }

    void aWrittenReasonLetsThePointDiffer() {
        QJsonObject o = profileObject(QStringLiteral("ahsa"));
        QJsonObject p = o.value(QStringLiteral("place")).toObject();
        p.insert(QStringLiteral("lat"), 25.38);
        p.insert(QStringLiteral("coordinatesReason"), QStringLiteral("the mosque's own point"));
        o.insert(QStringLiteral("place"), p);
        o.remove(QStringLiteral("pinnedChecks"));  // they belong to the profile's own point
        const QStringList problems = checkProfile(bytesOf(o), QStringLiteral("ahsa"));
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QStringLiteral("; "))));
    }

    // Ruling 175/183 evidence: the time the app shows for this point and day (printed; pinned in ahsa.json only if it is 03:54).
    void ahsaFajrOn20260421() {
        const config::RegionProfile r = toProfile(profileObject(QStringLiteral("ahsa")));
        const auto zone = time::loadZone(kTzDir, r.zone);
        QVERIFY(zone.ok());
        const QString got = computedTime(r, zone.value(), common::CivilDate{2026, 4, 21}, 0);
        std::printf("AHSA_FAJR_2026_04_21=%s\n", qPrintable(got));
        std::fflush(stdout);
        QVERIFY(QRegularExpression(QStringLiteral("^[0-9]{2}:[0-9]{2}$")).match(got).hasMatch());
    }
};

QTEST_GUILESS_MAIN(TestConfigProfiles)
#include "test_config_profiles.moc"
