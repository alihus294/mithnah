// The location line and the warnings are read from across a hall on a small screen: at 1280x720 they are drawn at 20 px or more, at every
// text size and with every optional row present (a crowded layout lowers the text scale, but not below this floor).
#include <QImage>
#include <QPainter>
#include <QtTest>

#include "fonts/font_set.h"
#include "theme/theme_controller.h"
#include "wall/wall_layout.h"
#include "wall/wall_painter.h"
#include "wall/wall_model.h"
#include "wall_test_support.h"

using namespace mithnah;
using namespace mithnah::wall;

namespace {

constexpr int kMinPx = 20;

int drawnPx(const QSize& size, double scale, const WallState& state, bool banner, bool logo, TextRole role) {
    theme::ThemeController theme;
    LayoutInput in = layoutInputFor(state, size, scale, banner, logo);
    const WallLayout layout = computeLayout(in);
    WallPainter painter;
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::black);
    QPainter p(&img);
    BannerFrame frame;
    frame.visible = banner;
    frame.text = QStringLiteral("اجتماع بعد صلاة المغرب");
    painter.paint(&p, state, layout, theme.palette(), scale, frame);
    p.end();
    return painter.lastPx(role);
}

/// A real state (prayer cells, countdown) with every optional line switched on.
WallState crowded(TimeWarning w) {
    const WallContext ctx = walltest::contextFor(walltest::najafConfig());
    WallState s = computeWall(ctx, walltest::momentAt(walltest::baghdadUtc(2027, 3, 15, 10, 0))).state;
    s.locationName = QStringLiteral("النجف الأشرف، العراق");
    s.defaultLocation = true;
    s.timeWarning = w;
    s.restoreWarning = true;   // all three warning rows: the hardest case for the 20 px floor
    s.hasEvent = true;
    s.event.today = true;
    s.event.kind = QStringLiteral("ولادة");
    s.event.title = QStringLiteral("ولادة الإمام الحسين عليه السلام");
    return s;
}

}  // namespace

class TestWallReadable : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(fonts::loadUiFont().ok()); }

    void locationAndWarningsAreAtLeast20pxAt720p_data() {
        QTest::addColumn<double>("scale");
        QTest::addColumn<int>("warning");
        QTest::addColumn<bool>("banner");
        QTest::addColumn<bool>("logo");
        for (double sc : {1.0, 1.25, 1.5})
            for (int w : {1, 2, 3, 4})
                for (int b : {0, 1})
                    for (int l : {0, 1})
                        QTest::newRow(qPrintable(QStringLiteral("scale %1 warning %2 banner %3 logo %4").arg(sc).arg(w).arg(b).arg(l)))
                            << sc << w << bool(b) << bool(l);
    }
    void locationAndWarningsAreAtLeast20pxAt720p() {
        QFETCH(double, scale);
        QFETCH(int, warning);
        QFETCH(bool, banner);
        QFETCH(bool, logo);
        const WallState s = crowded(static_cast<TimeWarning>(warning));
        const QSize size(1280, 720);
        const int loc = drawnPx(size, scale, s, banner, logo, TextRole::Location);
        const int warn = drawnPx(size, scale, s, banner, logo, TextRole::Warning);
        QVERIFY2(loc >= kMinPx, qPrintable(QStringLiteral("location line %1 px").arg(loc)));
        QVERIFY2(warn >= kMinPx, qPrintable(QStringLiteral("warning %1 px").arg(warn)));
    }

    void theDefaultLocationWarningAloneIsAlsoReadable() {
        const WallState s = crowded(TimeWarning::None);
        const int warn = drawnPx(QSize(1280, 720), 1.25, s, false, false, TextRole::Warning);
        QVERIFY2(warn >= kMinPx, qPrintable(QStringLiteral("warning %1 px").arg(warn)));
    }
};

QTEST_MAIN(TestWallReadable)
#include "test_wall_readable.moc"
