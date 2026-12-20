// The prayer instants that app/integration reads (ruling 125) are the ones the wall shows: same code path, checked here for several dates,
// zones, methods and the two "no times" states.
#include <QtTest>

#include <map>
#include <string>

#include "config/day.h"
#include "wall/prayer_instants.h"
#include "wall/wall_format.h"
#include "wall/wall_model.h"
#include "wall_test_support.h"

using namespace mithnah;
using namespace mithnah::wall;
using namespace walltest;

namespace {

const time::Zone& zoneNamed(const char* name) {
    static std::map<std::string, time::Zone> zones;
    auto it = zones.find(name);
    if (it == zones.end()) {
        auto r = time::loadZone(data().tzDir, QString::fromLatin1(name));
        if (!r.ok()) qFatal("cannot load %s", name);
        it = zones.emplace(name, r.value()).first;
    }
    return it->second;
}

struct Place {
    const char* zone;
    double lat, lng;
    const char* method;
};

}  // namespace

class TestWallPrayerInstants : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(data().regions.has_value()); }

    void theInstantsEqualWhatTheWallShowsInSeveralZonesAndDates() {
        const Place places[] = {{"Asia/Baghdad", 32.0, 44.33, "Auto"},
                                {"Europe/London", 51.5, -0.12, "MuslimWorldLeague"},
                                {"America/New_York", 40.71, -74.0, "NorthAmerica"},
                                {"Asia/Tokyo", 35.68, 139.69, "Auto"}};
        const common::CivilDate dates[] = {{2027, 3, 15}, {2027, 6, 21}, {2027, 12, 31}, {2028, 2, 29}};
        for (const Place& p : places) {
            const time::Zone& zone = zoneNamed(p.zone);
            for (const bool twelve : {true, false}) {
                for (const common::CivilDate& date : dates) {
                    config::Config cfg = najafConfig();
                    cfg.location.lat = p.lat;
                    cfg.location.lng = p.lng;
                    cfg.method = QString::fromLatin1(p.method);
                    cfg.clockFormat = twelve ? QStringLiteral("12") : QStringLiteral("24");
                    const QString tag = QStringLiteral("%1 %2-%3-%4").arg(QLatin1String(p.zone)).arg(date.y).arg(date.m).arg(date.d);

                    // 10:00 local on that civil date, from the zone itself
                    common::CivilDateTime t;
                    t.date = date;
                    t.hour = 10;
                    auto mapped = zone.fromWall(t);
                    QVERIFY(mapped.ok());
                    const common::UtcMs utc = mapped.value().utc;
                    wall::Moment m;
                    m.utc = utc;
                    m.wall = zone.wallAt(utc);
                    m.offsetSeconds = zone.offsetSecondsAt(utc);
                    QCOMPARE(m.wall.date.d, date.d);

                    WallContext ctx = contextFor(cfg);
                    ctx.zone = &zone;
                    const WallComputation c = computeWall(ctx, m);
                    const PrayerDayResult r = prayerDayFor(cfg, data(), date);
                    QVERIFY2(r.day.has_value(), qPrintable(tag));
                    QVERIFY(r.availability == PrayerAvailability::Available);
                    QVERIFY(c.state.prayers == PrayerAvailability::Available);
                    const prayer::PrayerDay& d = *r.day;
                    QVERIFY(d.midnight.has_value());

                    auto text = [&](common::UtcMs at) {
                        const common::CivilDateTime f = zone.wallAt(at);
                        return timeOfDayText(f.hour, f.minute, twelve);
                    };
                    QCOMPARE(c.state.cells.size(), 5);
                    QCOMPARE(c.state.cells[0].time, text(d.fajr));
                    QCOMPARE(c.state.cells[1].time, text(d.sunrise));
                    QCOMPARE(c.state.cells[2].time, text(d.dhuhr));
                    QCOMPARE(c.state.cells[3].time, text(d.maghrib));
                    QCOMPARE(c.state.cells[4].time, text(*d.midnight));
                    QVERIFY(c.maghribToday.has_value());
                    QCOMPARE(c.maghribToday->ms, d.maghrib.ms);
                    QCOMPARE(c.schedule.fajr->ms, d.fajr.ms);
                    QCOMPARE(c.schedule.dhuhr->ms, d.dhuhr.ms);
                    QCOMPARE(c.schedule.asr->ms, d.asr.ms);
                    QCOMPARE(c.schedule.isha->ms, d.isha.ms);
                    // the order of a real day
                    QVERIFY2(d.fajr.ms < d.sunrise.ms && d.sunrise.ms < d.dhuhr.ms && d.dhuhr.ms < d.asr.ms && d.asr.ms < d.maghrib.ms &&
                                 d.maghrib.ms < d.isha.ms, qPrintable(tag));
                    QVERIFY2(d.maghrib.ms < d.midnight->ms, qPrintable(tag));
                    // the request is the one nextPrayer needs: it gives the wall's next prayer
                    const auto next = prayer::nextPrayer(config::prayerRequestFor(cfg, date), utc, *data().regions);
                    QVERIFY(next.ok() && next.value().next.has_value());
                    QCOMPARE(next.value().next->at.ms, c.state.nextAtMs);
                }
            }
        }
    }

    void adjustmentsHanafiAndTheMaghribDelayReachTheInstants() {
        config::Config plain = najafConfig();
        config::Config tuned = plain;
        tuned.madhab = QStringLiteral("Hanafi");
        tuned.adjustmentsMinutes[0] = 3;
        tuned.maghribDelayMinutes = 7;
        const common::CivilDate date{2027, 3, 15};
        const prayer::PrayerDay a = *prayerDayFor(plain, data(), date).day;
        const prayer::PrayerDay b = *prayerDayFor(tuned, data(), date).day;
        QCOMPARE(b.fajr.ms - a.fajr.ms, static_cast<qint64>(3 * 60000));
        QCOMPARE(b.maghrib.ms - a.maghrib.ms, static_cast<qint64>(7 * 60000));
        QVERIFY(b.asr.ms != a.asr.ms);   // Hanafi's later asr
        // and the wall shows the tuned fajr
        const WallComputation c = computeWall(contextFor(tuned), momentAt(baghdadUtc(2027, 3, 15, 10, 0)));
        QCOMPARE(c.schedule.fajr->ms, b.fajr.ms);
    }

    void autoWithoutTheRegionTableIsNoDataAndPolarNightIsUnavailableHere() {
        WallData none;   // no regions
        config::Config autoCfg = najafConfig();
        autoCfg.method = QStringLiteral("Auto");
        const PrayerDayResult r = prayerDayFor(autoCfg, none, common::CivilDate{2027, 3, 15});
        QVERIFY(!r.day.has_value());
        QVERIFY(r.availability == PrayerAvailability::NoData);
        WallContext ctx = contextFor(autoCfg);
        ctx.data = &none;
        QVERIFY(computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 10, 0))).state.prayers == PrayerAvailability::NoData);

        config::Config polar = najafConfig();
        polar.location.lat = 78.22;   // Longyearbyen, midnight sun
        polar.location.lng = 15.65;
        polar.method = QStringLiteral("MuslimWorldLeague");
        const common::CivilDate date{2027, 6, 21};
        const PrayerDayResult p = prayerDayFor(polar, data(), date);
        const WallComputation c = computeWall(contextFor(polar), momentAt(baghdadUtc(2027, 6, 21, 10, 0)));
        QVERIFY(p.availability == c.state.prayers);
        QCOMPARE(p.day.has_value(), c.state.prayers == PrayerAvailability::Available);
    }
};

QTEST_GUILESS_MAIN(TestWallPrayerInstants)
#include "test_wall_prayer_instants.moc"
