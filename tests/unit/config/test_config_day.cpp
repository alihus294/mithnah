// What a config means for one day (config/day.h): the request for its prayer times, and the Hijri month a correction belongs to.
#include <QtTest>

#include "config/day.h"
#include "hijri/hijri_calendar.h"

using namespace mithnah;

namespace {

/// The last day of Shawwal 1448, from the calendar itself.
common::CivilDate lastDayOfAMonth() {
    const auto calendar = hijri::HijriCalendar::create(hijri::CalendarId::Jafari);
    return common::addDays(calendar.value().fromHijri(hijri::HijriDate{1448, 11, 1}).value(), -1);
}

common::UtcMs baghdad(const common::CivilDate& d, int hour, int minute) {
    common::CivilDateTime t;
    t.date = d;
    t.hour = hour;
    t.minute = minute;
    return common::plusMs(common::utcMsFromUtcFields(t), -3 * common::kMsPerHour);
}

}  // namespace

class TestConfigDay : public QObject {
    Q_OBJECT
private slots:
    void everyPrayerSettingReachesTheRequest() {
        config::Config c;
        c.location.lat = 25.3;
        c.location.lng = 49.6;
        c.method = QStringLiteral("UmmAlQura");
        c.madhab = QStringLiteral("Hanafi");
        c.adjustmentsMinutes = {1, -2, 3, -4, 5, -6};
        c.maghribDelayMinutes = 7;
        const common::CivilDate date{2027, 3, 15};
        const prayer::DayRequest r = config::prayerRequestFor(c, date);
        QCOMPARE(r.latitude, 25.3);
        QCOMPARE(r.longitude, 49.6);
        QVERIFY(r.date == date);
        QCOMPARE(QString::fromStdString(r.method), QStringLiteral("UmmAlQura"));
        QVERIFY(r.madhab == prayer::adhan::Madhab::Hanafi);
        QVERIFY(r.adjustments.fajr == 1 && r.adjustments.sunrise == -2 && r.adjustments.dhuhr == 3);
        QVERIFY(r.adjustments.asr == -4 && r.adjustments.maghrib == 5 && r.adjustments.isha == -6);
        QVERIFY(r.maghribDelayMinutes == 7);
        c.madhab = QStringLiteral("Shafi");
        QVERIFY(config::prayerRequestFor(c, date).madhab == prayer::adhan::Madhab::Shafi);
    }

    void theHijriMonthTurnsAtMaghrib() {
        config::Config c;
        c.calendar = QStringLiteral("jafari");
        c.features.maghribPivot = true;
        const common::CivilDate last = lastDayOfAMonth();
        const common::UtcMs maghrib = baghdad(last, 18, 30);
        const auto monthAt = [&](common::UtcMs now, std::optional<common::UtcMs> m) { return config::baseHijriDay(c, last, now, m)->m; };
        QCOMPARE(monthAt(common::plusMs(maghrib, -1), maghrib), 10);
        QCOMPARE(monthAt(maghrib, maghrib), 11);
        QCOMPARE(config::baseHijriDay(c, last, maghrib, maghrib)->d, 1);
        QCOMPARE(monthAt(common::plusMs(maghrib, common::kMsPerHour), std::nullopt), 10);   // no maghrib known: the plain date
        c.features.maghribPivot = false;
        QCOMPARE(monthAt(common::plusMs(maghrib, common::kMsPerHour), maghrib), 10);
    }

    void theMonthIsTheOneWithoutTheCorrection() {
        config::Config c;
        c.calendar = QStringLiteral("jafari");
        const common::CivilDate last = lastDayOfAMonth();
        c.hijriCorrection = config::HijriCorrection{1448, 10, 1};   // makes the wall show the next month today; it still belongs to this one
        QCOMPARE(config::baseHijriDay(c, last, baghdad(last, 12, 0), std::nullopt)->m, 10);
        c.calendar = QStringLiteral("no such calendar");   // counts as Jafari
        QCOMPARE(config::baseHijriDay(c, last, baghdad(last, 12, 0), std::nullopt)->m, 10);
        QVERIFY(!config::baseHijriDay(c, common::CivilDate{2500, 1, 1}, common::UtcMs{0}, std::nullopt));
    }
};

QTEST_APPLESS_MAIN(TestConfigDay)
#include "test_config_day.moc"
