#include <QtTest>

#include <cstdint>
#include <limits>

#include "common/civil_date.h"

using namespace mithnah::common;

class TestCivilDate : public QObject {
    Q_OBJECT
private slots:
    void knownDayNumbers_data() {
        QTest::addColumn<int>("y");
        QTest::addColumn<int>("m");
        QTest::addColumn<int>("d");
        QTest::addColumn<qint64>("days");
        QTest::addColumn<int>("weekday");
        QTest::newRow("epoch") << 1970 << 1 << 1 << qint64(0) << 4;
        QTest::newRow("day-before-epoch") << 1969 << 12 << 31 << qint64(-1) << 3;
        QTest::newRow("y2k") << 2000 << 1 << 1 << qint64(10957) << 6;
        QTest::newRow("leap-day-2000") << 2000 << 2 << 29 << qint64(11016) << 2;
        QTest::newRow("2026-12-11") << 2026 << 12 << 11 << qint64(20798) << 5;
        QTest::newRow("year-1") << 1 << 1 << 1 << qint64(-719162) << 1;
        QTest::newRow("year-9999-end") << 9999 << 12 << 31 << qint64(2932896) << 5;
        QTest::newRow("1900-not-leap-march") << 1900 << 3 << 1 << qint64(-25508) << 4;
    }
    void knownDayNumbers() {
        QFETCH(int, y);
        QFETCH(int, m);
        QFETCH(int, d);
        QFETCH(qint64, days);
        QFETCH(int, weekday);
        const CivilDate date{y, m, d};
        QCOMPARE(qint64(daysFromCivil(date)), days);
        QCOMPARE(civilFromDays(days), date);
        QCOMPARE(mithnah::common::weekday(date), weekday);
    }

    // Independent oracle: QDate's Julian day number, for EVERY day of years 1..9999 (3.65 million days).
    void everyDayAgreesWithQDate() {
        const qint64 epochJulian = QDate(1970, 1, 1).toJulianDay();
        QDate q(1, 1, 1);
        CivilDate c{1, 1, 1};
        std::int64_t expectedDays = q.toJulianDay() - epochJulian;
        const qint64 last = QDate(9999, 12, 31).toJulianDay();
        for (qint64 jd = q.toJulianDay(); jd <= last; ++jd, ++expectedDays) {
            // Qt 5.15's QDate is proleptic Gregorian for all years, so the oracle is valid before 1582 too.
            const QDate qd = QDate::fromJulianDay(jd);
            if (qd.year() != c.y || qd.month() != c.m || qd.day() != c.d) {
                QFAIL(qPrintable(QStringLiteral("civil %1-%2-%3 vs QDate %4").arg(c.y).arg(c.m).arg(c.d).arg(qd.toString(Qt::ISODate))));
            }
            if (daysFromCivil(c) != expectedDays) QFAIL(qPrintable(QStringLiteral("daysFromCivil wrong at jd %1").arg(jd)));
            if (!(civilFromDays(expectedDays) == c)) QFAIL(qPrintable(QStringLiteral("civilFromDays wrong at jd %1").arg(jd)));
            if (mithnah::common::weekday(c) != qd.dayOfWeek() % 7) QFAIL(qPrintable(QStringLiteral("weekday wrong at jd %1").arg(jd)));
            c = addDays(c, 1);
        }
        QCOMPARE(c, (CivilDate{10000, 1, 1}));
    }

    void leapYearsAndMonthLengths() {
        QVERIFY(isLeapYear(2000));
        QVERIFY(isLeapYear(2024));
        QVERIFY(!isLeapYear(1900));
        QVERIFY(!isLeapYear(2100));
        QVERIFY(!isLeapYear(2023));
        QCOMPARE(daysInMonth(2024, 2), 29);
        QCOMPARE(daysInMonth(2023, 2), 28);
        QCOMPARE(daysInMonth(2023, 4), 30);
        QCOMPARE(daysInMonth(2023, 12), 31);
        QCOMPARE(daysInMonth(2023, 0), 0);
        QCOMPARE(daysInMonth(2023, 13), 0);
    }

    void validity_data() {
        QTest::addColumn<int>("y");
        QTest::addColumn<int>("m");
        QTest::addColumn<int>("d");
        QTest::addColumn<bool>("valid");
        QTest::newRow("ok") << 2026 << 12 << 11 << true;
        QTest::newRow("feb-29-leap") << 2024 << 2 << 29 << true;
        QTest::newRow("feb-29-common") << 2023 << 2 << 29 << false;
        QTest::newRow("feb-30") << 2024 << 2 << 30 << false;
        QTest::newRow("month-0") << 2024 << 0 << 1 << false;
        QTest::newRow("month-13") << 2024 << 13 << 1 << false;
        QTest::newRow("day-0") << 2024 << 1 << 0 << false;
        QTest::newRow("day-32") << 2024 << 1 << 32 << false;
        QTest::newRow("year-0") << 0 << 1 << 1 << false;
        QTest::newRow("year-10000") << 10000 << 1 << 1 << false;
        QTest::newRow("negative-day") << 2024 << 1 << -1 << false;
        QTest::newRow("int-min") << std::numeric_limits<int>::min() << std::numeric_limits<int>::min() << std::numeric_limits<int>::min() << false;
        QTest::newRow("int-max") << std::numeric_limits<int>::max() << std::numeric_limits<int>::max() << std::numeric_limits<int>::max() << false;
    }
    void validity() {
        QFETCH(int, y);
        QFETCH(int, m);
        QFETCH(int, d);
        QFETCH(bool, valid);
        QCOMPARE(isValid(CivilDate{y, m, d}), valid);
    }

    void dateTimeValidity() {
        CivilDateTime t;
        t.date = CivilDate{2026, 6, 1};
        QVERIFY(isValid(t));
        t.hour = 23; t.minute = 59; t.second = 59; t.millisecond = 999;
        QVERIFY(isValid(t));
        CivilDateTime bad = t;
        bad.hour = 24;
        QVERIFY(!isValid(bad));
        bad = t; bad.minute = 60; QVERIFY(!isValid(bad));
        bad = t; bad.second = -1; QVERIFY(!isValid(bad));
        bad = t; bad.millisecond = 1000; QVERIFY(!isValid(bad));
        bad = t; bad.date.d = 31; QVERIFY(!isValid(bad));
    }

    void arithmetic() {
        QCOMPARE(addDays(CivilDate{2024, 2, 28}, 1), (CivilDate{2024, 2, 29}));
        QCOMPARE(addDays(CivilDate{2023, 2, 28}, 1), (CivilDate{2023, 3, 1}));
        QCOMPARE(addDays(CivilDate{2026, 12, 31}, 1), (CivilDate{2027, 1, 1}));
        QCOMPARE(addDays(CivilDate{2027, 1, 1}, -1), (CivilDate{2026, 12, 31}));
        QCOMPARE(addDays(CivilDate{2026, 1, 1}, 0), (CivilDate{2026, 1, 1}));
        QCOMPARE(qint64(daysBetween(CivilDate{2026, 1, 1}, CivilDate{2027, 1, 1})), qint64(365));
        QCOMPARE(qint64(daysBetween(CivilDate{2024, 1, 1}, CivilDate{2025, 1, 1})), qint64(366));
        QCOMPARE(qint64(daysBetween(CivilDate{2027, 1, 1}, CivilDate{2026, 1, 1})), qint64(-365));
        QCOMPARE(dayOfYear(CivilDate{2026, 1, 1}), 1);
        QCOMPARE(dayOfYear(CivilDate{2024, 12, 31}), 366);
        QCOMPARE(dayOfYear(CivilDate{2023, 12, 31}), 365);
        QCOMPARE(dayOfYear(CivilDate{2024, 3, 1}), 61);
    }

    void ordering() {
        QVERIFY((CivilDate{2026, 1, 2}) < (CivilDate{2026, 1, 3}));
        QVERIFY((CivilDate{2026, 1, 31}) < (CivilDate{2026, 2, 1}));
        QVERIFY((CivilDate{2025, 12, 31}) < (CivilDate{2026, 1, 1}));
        QVERIFY((CivilDate{2026, 1, 1}) <= (CivilDate{2026, 1, 1}));
        QVERIFY((CivilDate{2026, 1, 1}) >= (CivilDate{2026, 1, 1}));
        QVERIFY((CivilDate{2026, 1, 2}) > (CivilDate{2026, 1, 1}));
        QVERIFY((CivilDate{2026, 1, 2}) != (CivilDate{2026, 1, 1}));
    }

    void utcMsRoundTrip_data() {
        QTest::addColumn<qint64>("ms");
        QTest::addColumn<int>("y");
        QTest::addColumn<int>("mo");
        QTest::addColumn<int>("d");
        QTest::addColumn<int>("h");
        QTest::addColumn<int>("mi");
        QTest::addColumn<int>("s");
        QTest::addColumn<int>("msec");
        QTest::newRow("epoch") << qint64(0) << 1970 << 1 << 1 << 0 << 0 << 0 << 0;
        QTest::newRow("one-ms-before-epoch") << qint64(-1) << 1969 << 12 << 31 << 23 << 59 << 59 << 999;
        QTest::newRow("a-day-before") << qint64(-86400000) << 1969 << 12 << 31 << 0 << 0 << 0 << 0;
        QTest::newRow("y2k38") << qint64(2147483648000) << 2038 << 1 << 19 << 3 << 14 << 8 << 0;
        QTest::newRow("2026-12-11T17:50:53.123Z") << qint64(1797011453123) << 2026 << 12 << 11 << 17 << 50 << 53 << 123;
        QTest::newRow("pre-1900") << qint64(-2208988800000) << 1900 << 1 << 1 << 0 << 0 << 0 << 0;
    }
    void utcMsRoundTrip() {
        QFETCH(qint64, ms);
        QFETCH(int, y);
        QFETCH(int, mo);
        QFETCH(int, d);
        QFETCH(int, h);
        QFETCH(int, mi);
        QFETCH(int, s);
        QFETCH(int, msec);
        CivilDateTime want;
        want.date = CivilDate{y, mo, d};
        want.hour = h; want.minute = mi; want.second = s; want.millisecond = msec;
        const CivilDateTime got = utcFieldsFromUtcMs(UtcMs{ms});
        QCOMPARE(got, want);
        QCOMPARE(qint64(utcMsFromUtcFields(want).ms), ms);
        // independent oracle
        const QDateTime q = QDateTime::fromMSecsSinceEpoch(ms, Qt::UTC);
        QCOMPARE(q.date(), QDate(y, mo, d));
        QCOMPARE(q.time(), QTime(h, mi, s, msec));
    }

    void utcFieldsAgreeWithQDateTimeOverALongSweep() {
        // ~1.2 million instants, a prime step so every time of day and day of week is hit, across 1901..2099 including negatives.
        const qint64 start = qint64(-2177452800000);  // 1901-01-01
        const qint64 end = qint64(4102444800000);     // 2100-01-01
        for (qint64 ms = start; ms < end; ms += 5'234'567'891LL / 4 + 7) {
            const CivilDateTime f = utcFieldsFromUtcMs(UtcMs{ms});
            const QDateTime q = QDateTime::fromMSecsSinceEpoch(ms, Qt::UTC);
            if (f.date.y != q.date().year() || f.date.m != q.date().month() || f.date.d != q.date().day() || f.hour != q.time().hour() ||
                f.minute != q.time().minute() || f.second != q.time().second() || f.millisecond != q.time().msec())
                QFAIL(qPrintable(QStringLiteral("mismatch at %1").arg(ms)));
            if (utcMsFromUtcFields(f).ms != ms) QFAIL(qPrintable(QStringLiteral("round trip failed at %1").arg(ms)));
        }
    }

    void dayNumberOfInstant() {
        QCOMPARE(qint64(utcDayNumber(UtcMs{0})), qint64(0));
        QCOMPARE(qint64(utcDayNumber(UtcMs{86399999})), qint64(0));
        QCOMPARE(qint64(utcDayNumber(UtcMs{86400000})), qint64(1));
        QCOMPARE(qint64(utcDayNumber(UtcMs{-1})), qint64(-1));
        QCOMPARE(qint64(utcDayNumber(UtcMs{-86400000})), qint64(-1));
        QCOMPARE(qint64(utcDayNumber(UtcMs{-86400001})), qint64(-2));
    }

    void floorDivision() {
        QCOMPARE(qint64(floorDiv(7, 2)), qint64(3));
        QCOMPARE(qint64(floorDiv(-7, 2)), qint64(-4));
        QCOMPARE(qint64(floorDiv(-8, 2)), qint64(-4));
        QCOMPARE(qint64(floorMod(-7, 2)), qint64(1));
        QCOMPARE(qint64(floorMod(7, 2)), qint64(1));
        QCOMPARE(qint64(floorMod(-1, 7)), qint64(6));
    }

    void instantOperations() {
        const UtcMs a{1000};
        const UtcMs b = plusMs(a, 500);
        QCOMPARE(qint64(b.ms), qint64(1500));
        QCOMPARE(qint64(diffMs(b, a)), qint64(500));
        QVERIFY(a < b);
        QVERIFY(b > a);
        QVERIFY(a <= a);
        QVERIFY(a >= a);
        QVERIFY(a != b);
        QCOMPARE(a, (UtcMs{1000}));
    }

    // Total for any input: no UB (this binary also runs under UBSan). Saturation, not wrap-around.
    void extremeInputsDoNotMisbehave() {
        const int imin = std::numeric_limits<int>::min();
        const int imax = std::numeric_limits<int>::max();
        (void)daysFromCivil(CivilDate{imin, imin, imin});
        (void)daysFromCivil(CivilDate{imax, imax, imax});
        const CivilDate hi = civilFromDays(std::numeric_limits<std::int64_t>::max());
        const CivilDate lo = civilFromDays(std::numeric_limits<std::int64_t>::min());
        QVERIFY(hi.y > 900000);
        QVERIFY(lo.y < -900000);
        (void)utcFieldsFromUtcMs(UtcMs{std::numeric_limits<std::int64_t>::max()});
        (void)utcFieldsFromUtcMs(UtcMs{std::numeric_limits<std::int64_t>::min() + kMsPerDay});
        CivilDateTime huge;
        huge.date = CivilDate{imax, imax, imax};
        huge.hour = imax; huge.minute = imax; huge.second = imax; huge.millisecond = imax;
        (void)utcMsFromUtcFields(huge);
        QVERIFY(!isValid(huge));
        (void)weekday(CivilDate{imin, imin, imin});
        (void)dayOfYear(CivilDate{imax, imax, imax});
        (void)addDays(CivilDate{2026, 1, 1}, std::numeric_limits<std::int64_t>::max() / 2);
    }
};

QTEST_APPLESS_MAIN(TestCivilDate)
#include "test_civil_date.moc"
