// The prayer cards read from the right, as Arabic does (the old app's grid is dir="rtl"): fajr is the rightmost card and the night (الليل) the
// leftmost, with sunrise in between on every screen (B11). The "next prayer" highlight must follow its own prayer to its new place.
#include <QImage>
#include <QPainter>
#include <QtTest>

#include "fonts/font_set.h"
#include "wall/wall_layout.h"
#include "wall/wall_model.h"
#include "wall/wall_painter.h"
#include "wall_test_support.h"

using namespace mithnah;
using namespace mithnah::wall;

class TestWallPrayerOrder : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(fonts::loadUiFont().ok()); }

    void fajrIsOnTheRightAndTheNightOnTheLeft_data() {
        QTest::addColumn<QSize>("size");
        QTest::newRow("1280x720") << QSize(1280, 720);
        QTest::newRow("1366x768") << QSize(1366, 768);
        QTest::newRow("1024x768") << QSize(1024, 768);
        QTest::newRow("1920x1080") << QSize(1920, 1080);
    }
    void fajrIsOnTheRightAndTheNightOnTheLeft() {
        QFETCH(QSize, size);
        const int cells = 5;   // B11: five cards at every width
        const WallContext ctx = walltest::contextFor(walltest::najafConfig());
        const WallState s = computeWall(ctx, walltest::momentAt(walltest::baghdadUtc(2027, 3, 15, 10, 0))).state;   // before dhuhr
        const WallLayout L = computeLayout(layoutInputFor(s, size, 1.25, false, false));
        QCOMPARE(L.cells.size(), cells);
        // the cards the painter shows, in order: all five at every width (B11)
        const QVector<PrayerCell>& shown = s.cells;
        QCOMPARE(shown.size(), cells);
        QCOMPARE(shown.first().key, QStringLiteral("fajr"));
        QCOMPARE(shown.last().key, QStringLiteral("midnight"));
        QCOMPARE(shown[1].key, QStringLiteral("sunrise"));
        // geometry: x decreases with the cell index
        for (int i = 0; i + 1 < cells; ++i) QVERIFY(L.cells[i].box.center().x() > L.cells[i + 1].box.center().x());

        // the picture: the column drawn in the highlight colour is the one of the next prayer, wherever it now sits
        WallPainter painter;
        QImage img(size, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::black);
        QPainter p(&img);
        painter.paint(&p, s, L, BannerFrame());
        p.end();
        int nextIndex = -1;
        for (int i = 0; i < shown.size(); ++i)
            if (shown[i].next) nextIndex = i;
        QVERIFY(nextIndex > 0);
        int brightest = -1, best = 0;
        const QRgb highlight = wallPalette(s.look).highlight.rgb();
        for (int i = 0; i < cells; ++i) {
            const QRect box = L.cells[i].time.box.toAlignedRect();
            int n = 0;
            for (int y = box.top(); y <= box.bottom(); ++y)
                for (int x = box.left(); x <= box.right(); ++x) n += (img.pixel(x, y) & 0xffffff) == (highlight & 0xffffff);
            if (n > best) {
                best = n;
                brightest = i;
            }
        }
        QCOMPARE(brightest, nextIndex);
        // and it is in the right place: dhuhr is third from the right (fajr, sunrise, dhuhr), at every width
        QCOMPARE(shown[nextIndex].key, QStringLiteral("dhuhr"));
        QCOMPARE(nextIndex, 2);
    }
};

QTEST_MAIN(TestWallPrayerOrder)
#include "test_wall_prayer_order.moc"
