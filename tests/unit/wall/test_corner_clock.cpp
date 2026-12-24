// The clock in the corner of the dua pages and the rakah counter: the wall's own words, one repaint for a new minute, nothing when no time is set.
#include <QTest>

#include "wall/corner_clock.h"
#include "wall/wall_format.h"
#include "wall_test_support.h"

using namespace mithnah;

class TestCornerClock : public QObject {
    Q_OBJECT
private slots:
    void itSaysWhatTheWallSays() {
        common::FakeClock clock{walltest::baghdadUtc(2027, 3, 15, 19, 5), 10800};
        bool twelve = true;
        time::TimeTrust trust = time::TimeTrust::Trusted;
        wall::CornerClock c([] {});
        QVERIFY(c.text().isEmpty());   // not fed
        c.feed(&clock, [&] { return twelve; }, [&] { return trust; });
        QCOMPARE(c.text(), wall::wallTimeText(19, 5, true));
        twelve = false;
        QCOMPARE(c.text(), wall::wallTimeText(19, 5, false));
        trust = time::TimeTrust::Doubt;
        QVERIFY(!c.text().isEmpty());   // the wall goes on showing it then, too
        trust = time::TimeTrust::Unset;
        QVERIFY(c.text().isEmpty());
    }

    void itRepaintsAtTheNewMinuteAndOnlyThen() {
        common::FakeClock clock{walltest::baghdadUtc(2027, 3, 15, 10, 24, 59, 900), 10800};
        int ticks = 0;
        wall::CornerClock c([&] { ++ticks; });
        c.feed(&clock, [] { return true; }, nullptr);
        QCOMPARE(ticks, 1);
        QTest::qWait(350);   // it looked, and the time is the same
        QCOMPARE(ticks, 1);
        clock.advanceMs(200);
        QTRY_COMPARE(ticks, 2);
        QCOMPARE(c.text(), wall::wallTimeText(10, 25, true));
    }

    /// Somebody sets the PC's clock, or it slept: nobody tells the corner, so it looks again within seconds.
    void aClockThatIsSetIsSeenWithinSeconds() {
        common::FakeClock clock{walltest::baghdadUtc(2027, 3, 15, 10, 24, 1), 10800};
        int ticks = 0;
        wall::CornerClock c([&] { ++ticks; });
        c.feed(&clock, [] { return true; }, nullptr);
        clock.setUtc(walltest::baghdadUtc(2027, 3, 15, 13, 40, 1));
        QTRY_COMPARE_WITH_TIMEOUT(ticks, 2, 9000);
        QCOMPARE(c.text(), wall::wallTimeText(13, 40, true));
    }
};

QTEST_MAIN(TestCornerClock)
#include "test_corner_clock.moc"
