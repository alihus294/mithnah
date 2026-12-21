#include <QtTest>

#include "common/clock.h"

using namespace mithnah::common;

namespace {
// The zone matrix CI runs every test under (tools/ci/ctest-tz.sh): value = {offset in January, offset in July} in seconds.
struct ZoneExpectation {
    const char* tz;
    int january;
    int july;
};
const ZoneExpectation kZones[] = {
    {"UTC", 0, 0},
    {"Asia/Baghdad", 10800, 10800},
    {"America/New_York", -18000, -14400},
};
}  // namespace

class TestClock : public QObject {
    Q_OBJECT
private slots:
    void fakeClockWallFieldsAreUtcPlusOffset() {
        // 2026-12-11T21:30:00Z in Baghdad (+3) is 2026-12-12 00:30 on the wall: the date differs from UTC's.
        CivilDateTime utc;
        utc.date = CivilDate{2026, 12, 11};
        utc.hour = 21; utc.minute = 30;
        FakeClock c(utcMsFromUtcFields(utc), 10800);
        const ClockReading r = c.read();
        QCOMPARE(r.utc, utcMsFromUtcFields(utc));
        QCOMPARE(r.osOffsetSeconds, 10800);
        QCOMPARE(r.wall.date, (CivilDate{2026, 12, 12}));
        QCOMPARE(r.wall.hour, 0);
        QCOMPARE(r.wall.minute, 30);
        QCOMPARE(c.nowUtc(), r.utc);
        QCOMPARE(c.osWallFields(), r.wall);
        QCOMPARE(c.osOffsetSeconds(), 10800);
    }

    void fakeClockNegativeOffsetAndAdvance() {
        FakeClock c(UtcMs{0}, -18000);  // 1969-12-31 19:00 in New York in winter
        QCOMPARE(c.osWallFields().date, (CivilDate{1969, 12, 31}));
        QCOMPARE(c.osWallFields().hour, 19);
        c.advanceMs(5 * kMsPerHour);
        QCOMPARE(c.osWallFields().date, (CivilDate{1970, 1, 1}));
        QCOMPARE(c.osWallFields().hour, 0);
        c.setOsOffsetSeconds(0);
        QCOMPARE(c.osWallFields().hour, 5);
        c.setUtc(UtcMs{-1});
        QCOMPARE(c.osWallFields().date, (CivilDate{1969, 12, 31}));
        QCOMPARE(c.osWallFields().millisecond, 999);
    }

    void fakeClockOffsetDisagreementIsRepresentable() {
        // Windows says +3 while the bundled rules for the mosque's zone say +2: the clock only reports what the OS says.
        FakeClock c(UtcMs{1700000000000}, 3 * 3600);
        QCOMPARE(c.osOffsetSeconds(), 10800);
        QCOMPARE(diffMs(utcMsFromUtcFields(c.osWallFields()), c.nowUtc()), qint64(10800) * 1000);
    }

    void monotonicTimeIsNotMovedBySettingTheClock() {
        FakeClock c(UtcMs{1700000000000});
        const std::int64_t start = c.monotonicMs();
        c.setUtc(UtcMs{0});
        QCOMPARE(c.monotonicMs(), start);
        c.advanceMs(1500);
        QCOMPARE(c.monotonicMs(), start + 1500);
        c.advanceMs(-9000);   // a test turning the clock back: the monotonic one never goes back
        QCOMPARE(c.monotonicMs(), start + 1500);
        // the real one, shared by every clock that does not bring its own
        const std::int64_t a = systemClock().monotonicMs();
        QTest::qSleep(20);
        const std::int64_t b = systemClock().monotonicMs();
        QVERIFY2(b - a >= 15 && b - a < 60000, qPrintable(QString::number(qlonglong(b - a))));
    }

    // M-J plan 2.2: the clock since boot moves with time passing, and a sleep moves each clock only as told.
    void fakeClockSleepsAsTold() {
        FakeClock c(UtcMs{1700000000000});
        QCOMPARE(c.sinceBootMs(), c.monotonicMs());
        QVERIFY(c.judgesJumps());
        c.advanceMs(1000);
        QCOMPARE(c.sinceBootMs(), std::int64_t(1000));
        c.setUtc(UtcMs{1700000000000});   // somebody sets the clock: neither notices
        QCOMPARE(c.sinceBootMs(), std::int64_t(1000));
        c.sleepMs(60000, false, true);    // the performance counter stopped, the ticks went on
        QCOMPARE(c.nowUtc().ms, 1700000060000LL);
        QCOMPARE(c.monotonicMs(), std::int64_t(1000));
        QCOMPARE(c.sinceBootMs(), std::int64_t(61000));
        c.sleepMs(1000, true, false);
        QCOMPARE(c.monotonicMs(), std::int64_t(2000));
        QCOMPARE(c.sinceBootMs(), std::int64_t(61000));
        c.sleepMs(-5, true, true);        // nothing
        QCOMPARE(c.nowUtc().ms, 1700000061000LL);
        c.setJudgesJumps(false);
        QVERIFY(!c.judgesJumps());
        // the real one counts at least as far as the monotonic clock (a lower bound of real time)
        const std::int64_t b0 = systemClock().sinceBootMs(), m0 = systemClock().monotonicMs();
        QTest::qSleep(20);
        QVERIFY(systemClock().sinceBootMs() - b0 >= systemClock().monotonicMs() - m0 - 50);   // GetTickCount64 moves in steps of about 16 ms
        QVERIFY(systemClock().judgesJumps());
    }

    void systemClockIsInternallyConsistent() {
        const ClockReading r = systemClock().read();
        // wall = utc + offset exactly, from one instant.
        QCOMPARE(qint64(utcMsFromUtcFields(r.wall).ms), qint64(r.utc.ms) + qint64(r.osOffsetSeconds) * 1000);
        QVERIFY(isValid(r.wall));
        // close to Qt's own reading (same source), and not stuck in the past.
        const qint64 qtNow = QDateTime::currentMSecsSinceEpoch();
        QVERIFY2(qAbs(qtNow - r.utc.ms) < 5000, "system clock reading is far from QDateTime::currentMSecsSinceEpoch");
        QVERIFY(r.utc.ms > 1700000000000LL);  // after 2023-11
        // monotone enough: a second reading is not earlier than the first
        QVERIFY(systemClock().nowUtc().ms >= r.utc.ms);
    }

    // The wall fields must match what Qt computes for local time from the same instant (Windows: the OS zone; Linux: TZ).
    void systemClockWallMatchesQtLocalTime() {
        const ClockReading r = systemClock().read();
        const QDateTime local = QDateTime::fromMSecsSinceEpoch(r.utc.ms, Qt::LocalTime);
        QCOMPARE(r.wall.date.y, local.date().year());
        QCOMPARE(r.wall.date.m, local.date().month());
        QCOMPARE(r.wall.date.d, local.date().day());
        QCOMPARE(r.wall.hour, local.time().hour());
        QCOMPARE(r.wall.minute, local.time().minute());
        QCOMPARE(r.wall.second, local.time().second());
        QCOMPARE(r.osOffsetSeconds, local.offsetFromUtc());
    }

    // The 3-zone CI matrix must really change the zone. On Linux, Qt reads TZ; if the zone database is missing (a bare container) the
    // zone silently becomes UTC and the whole matrix would test nothing, so this test fails loudly there instead.
    // MITHNAH_REQUIRE_TZ=1 (set by tools/ci/ctest-tz.sh) makes a missing/unknown TZ a failure; otherwise TZ-less runs skip.
    void tzEnvironmentIsEffective() {
#ifdef Q_OS_WIN
        QSKIP("Windows ignores TZ; the zone comes from the OS setting");
#else
        const QByteArray tz = qgetenv("TZ");
        const bool required = qgetenv("MITHNAH_REQUIRE_TZ") == "1";
        if (tz.isEmpty()) {
            if (required) QFAIL("MITHNAH_REQUIRE_TZ=1 but TZ is not set");
            QSKIP("TZ not set: nothing to verify");
        }
        const ZoneExpectation* z = nullptr;
        for (const ZoneExpectation& e : kZones)
            if (tz == e.tz) z = &e;
        if (!z) {
            if (required) QFAIL(qPrintable(QStringLiteral("TZ=%1 is not one of the matrix zones").arg(QString::fromLatin1(tz))));
            QSKIP("TZ is not one of the matrix zones");
        }
        const qint64 jan = utcMsFromUtcFields(CivilDateTime{CivilDate{2026, 1, 15}, 12, 0, 0, 0}).ms;
        const qint64 jul = utcMsFromUtcFields(CivilDateTime{CivilDate{2026, 7, 15}, 12, 0, 0, 0}).ms;
        QCOMPARE(QDateTime::fromMSecsSinceEpoch(jan, Qt::LocalTime).offsetFromUtc(), z->january);
        QCOMPARE(QDateTime::fromMSecsSinceEpoch(jul, Qt::LocalTime).offsetFromUtc(), z->july);
        // and the wall-clock of the system clock follows the zone in the same way
        const ClockReading r = systemClock().read();
        QVERIFY(r.osOffsetSeconds == z->january || r.osOffsetSeconds == z->july);
#endif
    }
};

QTEST_APPLESS_MAIN(TestClock)
#include "test_clock.moc"
