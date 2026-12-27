// The clock in the corner of the dua pages and the rakah counter: the wall's own words, one repaint for a new minute, nothing when no time is set.
#include <QImage>
#include <QPainter>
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

    /// Finding 7: at ten o'clock the zeros are diamonds, so the colon is two round dots, between the hour and the minutes.
    void theColonIsRound() {
        common::FakeClock clock{walltest::baghdadUtc(2027, 3, 15, 10, 0), 10800};
        wall::CornerClock c([] {});
        c.feed(&clock, [] { return true; }, nullptr);
        QImage img(1920, 1080, QImage::Format_RGB32);
        img.fill(Qt::black);
        {
            QPainter p(&img);
            c.paint(&p, theme::Metrics(img.size()), Qt::white);
        }
        auto ink = [&](int x, int y) { return qRed(img.pixel(x, y)) >= 128; };
        // the marks, left to right: columns with ink, parted by empty ones
        QVector<QPair<int, int>> marks;
        for (int x = 0; x < 600; ++x) {
            bool any = false;
            for (int y = 0; y < 300 && !any; ++y) any = ink(x, y);
            if (!any) continue;
            if (!marks.isEmpty() && marks.last().second == x - 1) marks.last().second = x;
            else marks.append(qMakePair(x, x));
        }
        QCOMPARE(marks.size(), 5);   // ١ ٠ : ٠ ٠
        const QPair<int, int> colon = marks[2];
        int top = -1, bottom = -1, area = 0;   // the upper dot
        for (int y = 0; y < 300; ++y) {
            int row = 0;
            for (int x = colon.first; x <= colon.second; ++x) row += ink(x, y) ? 1 : 0;
            if (row == 0 && top >= 0) break;
            if (row == 0) continue;
            if (top < 0) top = y;
            bottom = y;
            area += row;
        }
        QVERIFY(top >= 0);
        const double filled = double(area) / ((bottom - top + 1) * (colon.second - colon.first + 1));
        QVERIFY2(filled > 0.65, qPrintable(QStringLiteral("a disc fills 0.79 of its square, a diamond 0.5: %1").arg(filled)));
        QVERIFY2(marks[2].first > marks[1].second + 1 && marks[3].first > marks[2].second + 1, "the colon touches no digit");
    }
};

QTEST_MAIN(TestCornerClock)
#include "test_corner_clock.moc"
