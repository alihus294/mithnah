// autoSelectPrayer: the latest prayer whose time has come, with the two fixes of work order 4-0: before today's fajr the choice is
// yesterday's isha (after midnight), and on Friday the dhuhr slot is jumuah. Pure function of instants and a Friday flag.
#include <QtTest>

#include "prayer/prayer_service.h"
#include "tracker/prayer_select.h"

using namespace mithnah;
using namespace mithnah::tracker;
using common::UtcMs;

namespace {

constexpr std::int64_t kH = common::kMsPerHour;
constexpr std::int64_t kM = common::kMsPerMinute;

// A day at 00:00 UTC "local" (any zone: only the order of the instants matters).
const std::int64_t kDay0 = 20000LL * common::kMsPerDay;

UtcMs at(int dayOffset, int hour, int minute = 0) { return UtcMs{kDay0 + dayOffset * common::kMsPerDay + hour * kH + minute * kM}; }

PrayerSchedule sched(bool friday) {
    PrayerSchedule s;
    s.yesterdayIsha = at(-1, 19, 30);
    s.fajr = at(0, 5, 0);
    s.dhuhr = at(0, 12, 0);
    s.asr = at(0, 15, 30);
    s.maghrib = at(0, 18, 0);
    s.isha = at(0, 19, 30);
    s.todayIsFriday = friday;
    return s;
}

std::optional<Prayer> pick(const PrayerSchedule& s, UtcMs now) { return autoSelectPrayer(s, now); }

}  // namespace

class TestPrayerSelect : public QObject {
    Q_OBJECT
private slots:
    void ordinaryDay() {
        const PrayerSchedule s = sched(false);
        QCOMPARE(pick(s, at(0, 5, 0)), std::optional<Prayer>(Prayer::Fajr));   // the exact instant counts
        QCOMPARE(pick(s, at(0, 8, 0)), std::optional<Prayer>(Prayer::Fajr));   // sunrise has passed: still fajr, sunrise is no candidate
        QCOMPARE(pick(s, at(0, 12, 0)), std::optional<Prayer>(Prayer::Dhuhr));
        QCOMPARE(pick(s, at(0, 15, 29)), std::optional<Prayer>(Prayer::Dhuhr));
        QCOMPARE(pick(s, at(0, 15, 30)), std::optional<Prayer>(Prayer::Asr));
        QCOMPARE(pick(s, at(0, 18, 0)), std::optional<Prayer>(Prayer::Maghrib));
        QCOMPARE(pick(s, at(0, 19, 30)), std::optional<Prayer>(Prayer::Isha));
        QCOMPARE(pick(s, at(0, 23, 59)), std::optional<Prayer>(Prayer::Isha));
    }

    // old defect: after midnight and before fajr nothing matched and the previous selection stuck
    void afterMidnightIsYesterdaysIsha() {
        const PrayerSchedule s = sched(false);
        QCOMPARE(pick(s, at(0, 0, 0)), std::optional<Prayer>(Prayer::Isha));
        QCOMPARE(pick(s, at(0, 0, 30)), std::optional<Prayer>(Prayer::Isha));
        QCOMPARE(pick(s, at(0, 4, 59)), std::optional<Prayer>(Prayer::Isha));
        QCOMPARE(pick(s, at(0, 5, 0)), std::optional<Prayer>(Prayer::Fajr));
    }

    // old defect: the Friday preset was never chosen automatically
    void fridayDhuhrSlotIsJumuah() {
        const PrayerSchedule s = sched(true);
        QCOMPARE(pick(s, at(0, 11, 59)), std::optional<Prayer>(Prayer::Fajr));
        QCOMPARE(pick(s, at(0, 12, 0)), std::optional<Prayer>(Prayer::Jumuah));
        QCOMPARE(pick(s, at(0, 14, 0)), std::optional<Prayer>(Prayer::Jumuah));
        QCOMPARE(pick(s, at(0, 15, 30)), std::optional<Prayer>(Prayer::Asr));     // after asr: as any day
        QCOMPARE(pick(s, at(0, 18, 0)), std::optional<Prayer>(Prayer::Maghrib));
        QCOMPARE(pick(s, at(0, 20, 0)), std::optional<Prayer>(Prayer::Isha));
        QCOMPARE(pick(s, at(0, 3, 0)), std::optional<Prayer>(Prayer::Isha));      // Friday before fajr: Thursday's isha
    }

    void fridayFlagBelongsToTodayOnly() {
        // Saturday 00:30: "today" is Saturday (not Friday), yesterday's isha is Friday's: isha, not jumuah
        PrayerSchedule s = sched(false);
        QCOMPARE(pick(s, at(0, 0, 30)), std::optional<Prayer>(Prayer::Isha));
        QCOMPARE(pick(s, at(0, 13, 0)), std::optional<Prayer>(Prayer::Dhuhr));
    }

    void missingTimesKeepTheCurrentSelection() {
        PrayerSchedule none;
        QVERIFY(!pick(none, at(0, 12, 0)));
        PrayerSchedule s = sched(false);
        QVERIFY(!pick(s, at(-2, 12, 0)));  // before every candidate
        // a day with no isha or fajr (high latitude): the rest still works
        s.fajr.reset();
        s.isha.reset();
        QCOMPARE(pick(s, at(0, 6, 0)), std::optional<Prayer>(Prayer::Isha));      // yesterday's isha
        QCOMPARE(pick(s, at(0, 20, 0)), std::optional<Prayer>(Prayer::Maghrib));
        s.yesterdayIsha.reset();
        QVERIFY(!pick(s, at(0, 6, 0)));
    }

    void orderIsByTimeNotByList() {
        // a mosque whose isha instant is after midnight (late summer, far north): at 00:10 isha has not come, maghrib is the latest
        PrayerSchedule s = sched(false);
        s.isha = at(1, 0, 40);
        QCOMPARE(pick(s, at(0, 23, 0)), std::optional<Prayer>(Prayer::Maghrib));
        QCOMPARE(pick(s, at(1, 0, 40)), std::optional<Prayer>(Prayer::Isha));
        // an out-of-order adjustment (dhuhr time later than asr): the later instant wins
        PrayerSchedule o = sched(false);
        o.dhuhr = at(0, 16, 0);
        QCOMPARE(pick(o, at(0, 16, 30)), std::optional<Prayer>(Prayer::Dhuhr));
    }

    void scheduleFromPrayerDays() {
        prayer::PrayerDay y, t;
        y.date = common::CivilDate{2026, 12, 10};  // Thursday
        t.date = common::CivilDate{2026, 12, 11};  // Friday
        y.isha = at(-1, 19, 30);
        t.fajr = at(0, 5, 0);
        t.dhuhr = at(0, 12, 0);
        t.asr = at(0, 15, 30);
        t.maghrib = at(0, 18, 0);
        t.isha = at(0, 19, 30);
        PrayerSchedule s = scheduleFromDays(y, t);
        QVERIFY(s.todayIsFriday);
        QCOMPARE(pick(s, at(0, 13, 0)), std::optional<Prayer>(Prayer::Jumuah));
        QCOMPARE(pick(s, at(0, 1, 0)), std::optional<Prayer>(Prayer::Isha));
        t.date = common::CivilDate{2026, 12, 12};  // Saturday
        QVERIFY(!scheduleFromDays(y, t).todayIsFriday);
        // missing days
        QVERIFY(!scheduleFromDays(std::nullopt, std::nullopt).yesterdayIsha);
        s = scheduleFromDays(y, std::nullopt);
        QVERIFY(s.yesterdayIsha && !s.fajr);
        s = scheduleFromDays(std::nullopt, t);
        QVERIFY(!s.yesterdayIsha && s.fajr);
    }
};

QTEST_APPLESS_MAIN(TestPrayerSelect)
#include "test_tracker_select.moc"
