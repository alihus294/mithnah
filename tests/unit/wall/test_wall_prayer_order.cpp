// The prayer cards read from the right, as Arabic does (the old app's grid is dir="rtl"): fajr is the rightmost card and the night (الليل) the
// leftmost, with sunrise in between on a wide screen. The "next prayer" highlight must follow its own prayer to its new place.
#include <QImage>
#include <QPainter>
#include <QtTest>

#include "fonts/font_set.h"
#include "theme/theme_controller.h"
#include "wall/wall_layout.h"
#include "wall/wall_model.h"
#include "wall/wall_painter.h"
#include "wall_test_support.h"

using namespace mithnah;
using namespace mithnah::wall;

namespace {
double luminance(const QColor& c) { return 0.3 * c.redF() + 0.59 * c.greenF() + 0.11 * c.blueF(); }
}  // namespace

class TestWallPrayerOrder : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(fonts::loadUiFont().ok()); }

    void fajrIsOnTheRightAndTheNightOnTheLeft_data() {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<int>("cells");
        QTest::newRow("narrow, 4 cards") << QSize(1280, 720) << 4;
        QTest::newRow("narrow 1366") << QSize(1366, 768) << 4;
        QTest::newRow("wide, 5 cards") << QSize(1920, 1080) << 5;
    }
    void fajrIsOnTheRightAndTheNightOnTheLeft() {
        QFETCH(QSize, size);
        QFETCH(int, cells);
        theme::ThemeController theme;
        const WallContext ctx = walltest::contextFor(walltest::najafConfig());
        const WallState s = computeWall(ctx, walltest::momentAt(walltest::baghdadUtc(2027, 3, 15, 10, 0))).state;   // before dhuhr
        const WallLayout L = computeLayout(layoutInputFor(s, size, 1.25, false, false));
        QCOMPARE(L.cells.size(), cells);
        // the cards the painter shows, in order (a narrow screen drops sunrise)
        QVector<PrayerCell> shown;
        for (const PrayerCell& c : s.cells)
            if (!(L.narrow && c.key == QLatin1String("sunrise"))) shown.push_back(c);
        QCOMPARE(shown.size(), cells);
        QCOMPARE(shown.first().key, QStringLiteral("fajr"));
        QCOMPARE(shown.last().key, QStringLiteral("midnight"));
        if (cells == 5) QCOMPARE(shown[1].key, QStringLiteral("sunrise"));
        // geometry: x decreases with the cell index
        for (int i = 0; i + 1 < cells; ++i) QVERIFY(L.cells[i].center().x() > L.cells[i + 1].center().x());

        // the picture: the highlighted card (a brighter border) is the one of the next prayer, wherever it now sits
        WallPainter painter;
        QImage img(size, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::black);
        QPainter p(&img);
        painter.paint(&p, s, L, theme.palette(), 1.25, BannerFrame());
        p.end();
        int nextIndex = -1;
        for (int i = 0; i < shown.size(); ++i)
            if (shown[i].next) nextIndex = i;
        QVERIFY(nextIndex > 0);
        int brightest = -1;
        double best = -1;
        for (int i = 0; i < cells; ++i) {
            // the left border line of the card, mid height (the card's own pen colour, not the glow beyond it)
            const QRectF c = L.cells[i];
            double sum = 0;
            for (int dx = -2; dx <= 2; ++dx) sum += luminance(img.pixelColor(static_cast<int>(c.left()) + dx, static_cast<int>(c.center().y())));
            if (sum > best) {
                best = sum;
                brightest = i;
            }
        }
        QCOMPARE(brightest, nextIndex);
        // and it is in the right place: dhuhr is third from the right on a wide screen with sunrise, second on a narrow one
        QCOMPARE(shown[nextIndex].key, QStringLiteral("dhuhr"));
        QCOMPARE(nextIndex, cells == 5 ? 2 : 1);
    }
};

QTEST_MAIN(TestWallPrayerOrder)
#include "test_wall_prayer_order.moc"
