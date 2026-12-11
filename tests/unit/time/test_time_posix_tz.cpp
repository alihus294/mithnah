// POSIX TZ footer rules: the years after the bundled table (2038+). Expected instants were computed twice, independently: with
// tests/data/tzif.py's footer evaluator and with Python's zoneinfo on the host tz database (both agree).
#include <QtTest>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

#include "common/civil_date.h"
#include "time/posix_tz.h"

using namespace mithnah;
using namespace mithnah::time;

namespace {

std::int64_t utcSec(int y, int m, int d, int hh, int mi, int ss) {
    common::CivilDateTime f;
    f.date = common::CivilDate{y, m, d};
    f.hour = hh;
    f.minute = mi;
    f.second = ss;
    return common::utcMsFromUtcFields(f).ms / 1000;
}

PosixTz mustParse(const char* s) {
    common::Result<PosixTz> r = PosixTz::parse(s);
    if (!r.ok()) qFatal("parse failed for %s: %s", s, r.error().code.c_str());
    return std::move(r).value();
}

}  // namespace

class TestPosixTz : public QObject {
    Q_OBJECT
private slots:
    void fixedOffsets() {
        QCOMPARE(mustParse("UTC0").offsetAt(0), 0);
        QCOMPARE(mustParse("<+03>-3").offsetAt(0), 10800);
        QCOMPARE(mustParse("<+0545>-5:45").offsetAt(0), 20700);
        QCOMPARE(mustParse("<-0330>3:30").offsetAt(0), -12600);
        QCOMPARE(mustParse("<+14>-14").offsetAt(0), 50400);
        QVERIFY(!mustParse("AST4").hasDst());
    }

    void footerTransitions2040_data() {
        QTest::addColumn<QString>("rule");
        QTest::addColumn<qint64>("t1");
        QTest::addColumn<int>("before1");
        QTest::addColumn<int>("after1");
        QTest::addColumn<qint64>("t2");
        QTest::addColumn<int>("after2");
        QTest::newRow("New_York") << "EST5EDT,M3.2.0,M11.1.0" << qint64(utcSec(2040, 3, 11, 7, 0, 0)) << -18000 << -14400
                                  << qint64(utcSec(2040, 11, 4, 6, 0, 0)) << -18000;
        QTest::newRow("Sydney (south)") << "AEST-10AEDT,M10.1.0,M4.1.0/3" << qint64(utcSec(2040, 3, 31, 16, 0, 0)) << 39600 << 36000
                                        << qint64(utcSec(2040, 10, 6, 16, 0, 0)) << 39600;
        QTest::newRow("Dublin (negative DST)") << "IST-1GMT0,M10.5.0,M3.5.0/1" << qint64(utcSec(2040, 3, 25, 1, 0, 0)) << 0 << 3600
                                               << qint64(utcSec(2040, 10, 28, 1, 0, 0)) << 0;
        QTest::newRow("Nuuk (negative rule time)") << "<-02>2<-01>,M3.5.0/-1,M10.5.0/0" << qint64(utcSec(2040, 3, 25, 1, 0, 0)) << -7200
                                                   << -3600 << qint64(utcSec(2040, 10, 28, 1, 0, 0)) << -7200;
        QTest::newRow("Santiago (24h rule time)") << "<-04>4<-03>,M9.1.6/24,M4.1.6/24" << qint64(utcSec(2040, 4, 8, 3, 0, 0)) << -10800
                                                  << -14400 << qint64(utcSec(2040, 9, 2, 4, 0, 0)) << -10800;
        QTest::newRow("Gaza (50h rule time)") << "EET-2EEST,M3.4.4/50,M10.4.4/50" << qint64(utcSec(2040, 3, 24, 0, 0, 0)) << 7200 << 10800
                                              << qint64(utcSec(2040, 10, 26, 23, 0, 0)) << 7200;
        QTest::newRow("Chatham (minutes)") << "<+1245>-12:45<+1345>,M9.5.0/2:45,M4.1.0/3:45" << qint64(utcSec(2040, 3, 31, 14, 0, 0))
                                           << 49500 << 45900 << qint64(utcSec(2040, 9, 29, 14, 0, 0)) << 49500;
    }
    void footerTransitions2040() {
        QFETCH(QString, rule);
        QFETCH(qint64, t1);
        QFETCH(int, before1);
        QFETCH(int, after1);
        QFETCH(qint64, t2);
        QFETCH(int, after2);
        const PosixTz tz = mustParse(rule.toLatin1().constData());
        QCOMPARE(tz.offsetAt(t1 - 1), before1);
        QCOMPARE(tz.offsetAt(t1), after1);
        QCOMPARE(tz.offsetAt(t2 - 1), after1);
        QCOMPARE(tz.offsetAt(t2), after2);
        // The event list over the year contains both instants.
        const std::vector<std::int64_t> ev = tz.eventInstants(utcSec(2040, 1, 1, 0, 0, 0), utcSec(2041, 1, 1, 0, 0, 0));
        QVERIFY(std::find(ev.begin(), ev.end(), t1) != ev.end());
        QVERIFY(std::find(ev.begin(), ev.end(), t2) != ev.end());
    }

    void farYearsAreTotal() {
        const PosixTz ny = mustParse("EST5EDT,M3.2.0,M11.1.0");
        QCOMPARE(ny.offsetAt(utcSec(9999, 7, 1, 12, 0, 0)), -14400);
        QCOMPARE(ny.offsetAt(utcSec(9999, 1, 15, 12, 0, 0)), -18000);
        // Extreme instants: no overflow / UB (the sanitizer build checks), and a value from the two possible offsets.
        for (const std::int64_t t : {std::numeric_limits<std::int64_t>::min(), std::numeric_limits<std::int64_t>::max(),
                                     -kPosixTzMaxAbsSeconds - 1, kPosixTzMaxAbsSeconds + 1}) {
            const int o = ny.offsetAt(t);
            QVERIFY(o == -18000 || o == -14400);
        }
        QVERIFY(ny.eventInstants(std::numeric_limits<std::int64_t>::min(), std::numeric_limits<std::int64_t>::max()).size() <= 20004u);
        QVERIFY(ny.eventInstants(10, 10).empty());
    }

    void malformedRejected_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("code");
        QTest::newRow("empty") << "" << "posixtz.empty";
        QTest::newRow("short name") << "ES5" << "posixtz.bad_name";
        QTest::newRow("no offset") << "EST" << "posixtz.bad_offset";
        QTest::newRow("offset hour 25") << "EST25" << "posixtz.bad_offset";
        QTest::newRow("minutes 60") << "EST5:60" << "posixtz.bad_offset";
        QTest::newRow("long digits") << "EST99999999999" << "posixtz.bad_offset";
        QTest::newRow("quoted too short") << "<AB>5" << "posixtz.bad_name";
        QTest::newRow("quoted unterminated") << "<+03" << "posixtz.bad_name";
        QTest::newRow("quoted bad char") << "<+0 3>-3" << "posixtz.bad_name";
        QTest::newRow("dst without rule") << "EST5EDT" << "posixtz.missing_rule";
        QTest::newRow("missing end rule") << "EST5EDT,M3.2.0" << "posixtz.missing_rule";
        QTest::newRow("month 13") << "EST5EDT,M13.2.0,M11.1.0" << "posixtz.bad_rule";
        QTest::newRow("week 6") << "EST5EDT,M3.6.0,M11.1.0" << "posixtz.bad_rule";
        QTest::newRow("weekday 7") << "EST5EDT,M3.2.7,M11.1.0" << "posixtz.bad_rule";
        QTest::newRow("J0") << "EST5EDT,J0,M11.1.0" << "posixtz.bad_rule";
        QTest::newRow("J366") << "EST5EDT,J366,M11.1.0" << "posixtz.bad_rule";
        QTest::newRow("n366") << "EST5EDT,366,M11.1.0" << "posixtz.bad_rule";
        QTest::newRow("time 168h") << "EST5EDT,M3.2.0/168,M11.1.0" << "posixtz.bad_rule";
        QTest::newRow("trailing") << "EST5EDT,M3.2.0,M11.1.0x" << "posixtz.trailing_text";
        QTest::newRow("trailing after std") << "EST5 " << "posixtz.bad_name";
        QTest::newRow("dot missing") << "EST5EDT,M3,M11.1.0" << "posixtz.bad_rule";
        QTest::newRow("too long") << QString(300, QLatin1Char('A')) << "posixtz.too_long";
    }
    void malformedRejected() {
        QFETCH(QString, text);
        QFETCH(QString, code);
        const common::Result<PosixTz> r = PosixTz::parse(text.toStdString());
        QVERIFY2(!r.ok(), qPrintable(text));
        QCOMPARE(QString::fromStdString(r.error().code), code);
    }

    void edgeRulesAccepted() {
        QVERIFY(PosixTz::parse("EST5EDT,M3.2.0/-167,M11.1.0/167:59:59").ok());
        QVERIFY(PosixTz::parse("<-03>3<-02>,M3.2.0,M11.1.0").ok());
        QVERIFY(PosixTz::parse("XXX-24").ok());
        // n-form counts 29 February, J-form never does: day 59 of a leap year is 29 Feb (n) but J60 is 1 March.
        const PosixTz n = mustParse("AAA0BBB,59/0,365/0");
        const PosixTz j = mustParse("AAA0BBB,J60/0,J365/0");
        QCOMPARE(n.offsetAt(utcSec(2040, 2, 29, 0, 0, 0)), 3600);
        QCOMPARE(n.offsetAt(utcSec(2040, 2, 28, 23, 59, 59)), 0);
        QCOMPARE(j.offsetAt(utcSec(2040, 2, 29, 23, 59, 59)), 0);
        QCOMPARE(j.offsetAt(utcSec(2040, 3, 1, 0, 0, 0)), 3600);
    }
};

QTEST_APPLESS_MAIN(TestPosixTz)
#include "test_time_posix_tz.moc"
