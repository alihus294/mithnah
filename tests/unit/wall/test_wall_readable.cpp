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

/// Whether painting `state` puts anything in the notice row that painting it without the note does not (the row is drawn, and by the note).
bool theNoteIsDrawn(const QSize& size, double scale, WallState state, bool banner, bool logo) {
    auto paint = [&](const WallState& st, QRectF* row) {
        theme::ThemeController theme;
        const WallLayout layout = computeLayout(layoutInputFor(st, size, scale, banner, logo));
        if (row) *row = layout.restoreWarning;
        WallPainter painter;
        QImage img(size, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::black);
        QPainter p(&img);
        BannerFrame frame;
        frame.visible = banner;
        frame.text = QStringLiteral("اجتماع بعد صلاة المغرب");
        painter.paint(&p, st, layout, theme.palette(), scale, frame);
        p.end();
        return img;
    };
    QRectF row, none;
    const QImage with = paint(state, &row);
    state.updateNote = UpdateNote::None;
    const QImage without = paint(state, &none);
    if (row.isEmpty() || !none.isEmpty()) return false;   // the row exists with the note and only then
    const QRect r = row.toAlignedRect().intersected(with.rect());
    for (int y = r.top(); y <= r.bottom(); ++y)
        for (int x = r.left(); x <= r.right(); ++x)
            if (with.pixel(x, y) != without.pixel(x, y)) return true;
    return false;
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

    /// D8 (ruling 569, plan B test 15): the row of the last update keeps at least 20 px at 1280x720, in the crowded case: the logo, the banner, the
    /// location line, the default-location row and the time row all shown, at every text size. The wall never draws the time row together with the
    /// note (computeWall hides the note then), but the layout must still hold if that rule is ever changed, so this is the worst case it could meet.
    /// Before the change there is no such row.
    void theLastUpdateRowIsAtLeast20pxAt720pInTheCrowdedCase_data() {
        QTest::addColumn<double>("scale");
        QTest::addColumn<int>("note");
        QTest::addColumn<int>("warning");
        QTest::addColumn<bool>("banner");
        QTest::addColumn<bool>("logo");
        for (double sc : {1.0, 1.25, 1.5})
            for (int n : {1, 2})
                for (int w : {0, 1, 2, 3, 4})
                    for (int b : {0, 1})
                        for (int l : {0, 1})
                            QTest::newRow(qPrintable(QStringLiteral("scale %1 note %2 warning %3 banner %4 logo %5").arg(sc).arg(n).arg(w).arg(b).arg(l)))
                                << sc << n << w << bool(b) << bool(l);
    }
    void theLastUpdateRowIsAtLeast20pxAt720pInTheCrowdedCase() {
        QFETCH(double, scale);
        QFETCH(int, note);
        QFETCH(int, warning);
        QFETCH(bool, banner);
        QFETCH(bool, logo);
        WallState s = crowded(static_cast<TimeWarning>(warning));
        s.restoreWarning = false;   // the note has the row
        s.updateNote = static_cast<UpdateNote>(note);
        const QSize size(1280, 720);
        QVERIFY(theNoteIsDrawn(size, scale, s, banner, logo));
        QVERIFY2(layoutInputFor(s, size, scale, banner, logo).updateNotice, "the note, not a restore warning, is what the row holds");
        const int warn = drawnPx(size, scale, s, banner, logo, TextRole::Warning);   // the smallest of the lines in the masthead's rows
        const int loc = drawnPx(size, scale, s, banner, logo, TextRole::Location);
        QVERIFY2(warn >= kMinPx, qPrintable(QStringLiteral("a warning row %1 px").arg(warn)));
        QVERIFY2(loc >= kMinPx, qPrintable(QStringLiteral("location line %1 px").arg(loc)));
    }

    /// The same through the model, as it ships: a note with the logo, the banner and the default location, and a clock that is trusted.
    void theLastUpdateRowOfTheModelIsReadable() {
        for (UpdateNote note : {UpdateNote::Updated, UpdateNote::RolledBack})
            for (double scale : {1.0, 1.25, 1.5})
                for (int banner = 0; banner < 2; ++banner) {
                    WallContext ctx = walltest::contextFor(config::defaultConfig());   // the factory location: its warning row is there too
                    ctx.updateNote = note;
                    WallState s = computeWall(ctx, walltest::momentAt(walltest::baghdadUtc(2027, 3, 15, 10, 0))).state;
                    s.hasEvent = true;
                    s.event.today = true;
                    s.event.kind = QStringLiteral("ولادة");
                    s.event.title = QStringLiteral("ولادة الإمام الحسين عليه السلام");
                    QVERIFY(s.updateNote == note && s.defaultLocation && s.timeWarning == TimeWarning::None);
                    const QSize size(1280, 720);
                    QVERIFY(theNoteIsDrawn(size, scale, s, banner, true));
                    QVERIFY2(drawnPx(size, scale, s, banner, true, TextRole::Warning) >= kMinPx, qPrintable(QStringLiteral("scale %1 banner %2").arg(scale).arg(banner)));
                }
    }

    void theDefaultLocationWarningAloneIsAlsoReadable() {
        const WallState s = crowded(TimeWarning::None);
        const int warn = drawnPx(QSize(1280, 720), 1.25, s, false, false, TextRole::Warning);
        QVERIFY2(warn >= kMinPx, qPrintable(QStringLiteral("warning %1 px").arg(warn)));
    }
};

QTEST_MAIN(TestWallReadable)
#include "test_wall_readable.moc"
