// The nearest named place (phase 7 ruling 193): bundled cities plus the region profile's places.
#include <QFile>
#include <QtTest>

#include "geo/nearest_place.h"

using namespace mithnah;
using Place = config::RegionProfile::Place;

namespace {

const geo::CityIndex& cities() {
    static const geo::CityIndex c = [] {
        QFile f(QStringLiteral(MITHNAH_CONTENT_DIR "/data/cities.json"));
        (void)f.open(QIODevice::ReadOnly);  // a missing table fails fromJson below
        return geo::CityIndex::fromJson(f.readAll()).value();
    }();
    return c;
}

Place place(const char* name, double lat, double lng, int cityId = 0) {
    Place p;
    p.nameAr = QString::fromUtf8(name);
    p.lat = lat;
    p.lng = lng;
    p.cityId = cityId;
    return p;
}

}  // namespace

class TestGeoNearestPlace : public QObject {
    Q_OBJECT

private slots:
    void distanceIsTheGreatCircle() {
        QVERIFY(std::fabs(geo::distanceKm(25.36467, 49.58764, 25.40768, 49.59028) - 4.78984159) < 1e-6);
        QCOMPARE(geo::distanceKm(25.0, 49.0, 25.0, 49.0), 0.0);
    }

    // A village the city table does not have: the profile's place is named, with its distance.
    void aProfileVillageIsFound() {
        const QVector<Place> places = {place("القارة", 25.41667, 49.66667), place("الطرف", 25.36232, 49.72757, 107959)};
        const auto n = geo::nearestPlace(25.42, 49.6667, &cities(), places);
        QVERIFY(n.has_value());
        QCOMPARE(n->nameAr, QStringLiteral("القارة"));
        QVERIFY(n->fromProfile);
        QCOMPARE(n->cityId, qint64(0));
        QVERIFY(std::fabs(n->distanceKm - 0.37029136) < 1e-6);
    }

    // Nearer to a bundled city than to any profile place: the city is named (its Arabic name).
    void aBundledCityIsFound() {
        const QVector<Place> places = {place("القارة", 25.41667, 49.66667)};
        const auto n = geo::nearestPlace(26.43442, 50.10326, &cities(), places);  // Dammam
        QVERIFY(n.has_value());
        QCOMPARE(n->nameAr, QStringLiteral("الدمام"));
        QVERIFY(!n->fromProfile);
        QCOMPARE(n->cityId, qint64(110336));
        QCOMPARE(n->distanceKm, 0.0);
    }

    // At equal distance the profile's name wins.
    void aTieGoesToTheProfile() {
        const QVector<Place> places = {place("اسم المنطقة", 26.43442, 50.10326)};
        const auto n = geo::nearestPlace(26.43442, 50.10326, &cities(), places);
        QVERIFY(n.has_value());
        QCOMPARE(n->nameAr, QStringLiteral("اسم المنطقة"));
        QVERIFY(n->fromProfile);
    }

    // A paste that lands far away is still named (so the operator sees it is wrong).
    void aWrongPasteIsNamedWhereItLands() {
        const auto n = geo::nearestPlace(49.58764, 25.36467, &cities(), {});  // lat and lng swapped: Europe
        QVERIFY(n.has_value());
        QVERIFY(!n->fromProfile);
        QVERIFY(!n->nameAr.isEmpty());
    }

    void nothingWithoutCandidatesOrAValidPoint() {
        QVERIFY(!geo::nearestPlace(25, 49, nullptr, {}).has_value());
        QVERIFY(!geo::nearestPlace(95, 49, &cities(), {place("س", 25, 49)}).has_value());
        QVERIFY(!geo::nearestPlace(std::nan(""), 49, &cities(), {}).has_value());
        const auto onlyProfile = geo::nearestPlace(25.0, 49.0, nullptr, {place("س", 25.0, 49.0)});
        QVERIFY(onlyProfile.has_value() && onlyProfile->fromProfile);
    }

    void cityIndexRejectsBadTables() {
        QVERIFY(!geo::CityIndex::fromJson("").ok());
        QVERIFY(!geo::CityIndex::fromJson("{\"schema\":\"mithnah-cities/2\",\"zones\":[],\"cities\":[]}").ok());
        QVERIFY(!geo::CityIndex::fromJson("{\"schema\":\"mithnah-cities/1\",\"zones\":[\"UTC\"],\"cities\":[[1,\"a\",null,\"XX\",1,2,1,0]]}").ok());
        common::Result<geo::CityIndex> ok = geo::CityIndex::fromJson(
            "{\"schema\":\"mithnah-cities/1\",\"zones\":[\"Pacific/Fiji\",\"Pacific/Tongatapu\"],"
            "\"cities\":[[1,\"West\",null,\"FJ\",-18,178,0,0],[2,\"East\",\"شرق\",\"TO\",-18,-175,1,0]]}");
        QVERIFY(ok.ok());
        // 179.5 E is 1.5 deg from West and 5.5 deg (across the antimeridian) from East.
        QCOMPARE(ok.value().nearest(-18, 179.5)->id, qint64(1));
        // -179.5 is 1.5 deg from 178 E? No: 2.5 deg; from -175 it is 4.5 deg. West wins across the antimeridian.
        QCOMPARE(ok.value().nearest(-18, -179.5)->id, qint64(1));
        QCOMPARE(ok.value().nearest(-18, -176)->displayName(), QStringLiteral("شرق"));
        QVERIFY(!ok.value().nearest(qQNaN(), 0));
    }
};

QTEST_GUILESS_MAIN(TestGeoNearestPlace)
#include "test_geo_nearest_place.moc"
