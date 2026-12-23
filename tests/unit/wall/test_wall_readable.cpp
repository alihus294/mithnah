// The location line and the warnings are read from across a hall on a small screen: at 1280x720 they are drawn at 20 px or more, at every
// text size and with every optional row present (a crowded layout lowers the text scale, but not below this floor).
#include <QImage>
#include <QPainter>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>

#include "common/clock.h"
#include "fonts/font_set.h"
#include "shell/corner_clock.h"
#include "theme/theme_controller.h"
#include "wall/ornaments.h"
#include "wall/wall_layout.h"
#include "wall/wall_painter.h"
#include "wall/wall_strings.h"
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

/// The warning lines a paint drew, in order: what the row says, not only that something is there.
QStringList drawnWarnings(const QSize& size, double scale, const WallState& state, bool banner, bool logo) {
    theme::ThemeController theme;
    const WallLayout layout = computeLayout(layoutInputFor(state, size, scale, banner, logo));
    WallPainter painter;
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::black);
    QPainter p(&img);
    BannerFrame frame;
    frame.visible = banner;
    frame.text = QStringLiteral("اجتماع بعد صلاة المغرب");
    painter.paint(&p, state, layout, theme.palette(), scale, frame);
    p.end();
    return painter.warningTexts();
}

/// The wall painted twice on ONE layout (the one the state's own notice row makes): `state` as it is, and the same state after `strip` changed it. The two
/// images differ only where the note is drawn, so a painter that draws nothing, or the wrong thing, in the row cannot hide behind a layout that moved.
struct NoteImages {
    QImage with, without;
    QRect row;
};

NoteImages paintNote(const QSize& size, double scale, const WallState& state, bool banner, bool logo, const std::function<void(WallState&)>& strip) {
    theme::ThemeController theme;
    const WallLayout layout = computeLayout(layoutInputFor(state, size, scale, banner, logo));
    auto paint = [&](const WallState& st) {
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
    NoteImages out;
    out.row = layout.restoreWarning.toAlignedRect().intersected(QRect(QPoint(0, 0), size));
    out.with = paint(state);
    WallState instead = state;
    strip(instead);
    out.without = paint(instead);
    return out;
}

/// Pixels inside `row` that differ between two images of one layout.
/// Strong differences only (a channel by more than 64): edge pixels of the text rasteriser are not bit-stable, a glyph that is there or not is.
int differingIn(const QImage& a, const QImage& b, const QRect& row) {
    int n = 0;
    for (int y = row.top(); y <= row.bottom(); ++y)
        for (int x = row.left(); x <= row.right(); ++x) {
            const QRgb p = a.pixel(x, y), q = b.pixel(x, y);
            if (std::max({std::abs(qRed(p) - qRed(q)), std::abs(qGreen(p) - qGreen(q)), std::abs(qBlue(p) - qBlue(q))}) > 64) ++n;
        }
    return n;
}

/// How many pixels of `row` have this colour (to within `tol` in each channel): text of one colour has its solid pixels in it.
int pixelsOfColour(const QImage& img, const QRect& row, const QColor& c, int tol = 2) {
    int n = 0;
    for (int y = row.top(); y <= row.bottom(); ++y)
        for (int x = row.left(); x <= row.right(); ++x) {
            const QRgb p = img.pixel(x, y);
            if (std::abs(qRed(p) - c.red()) <= tol && std::abs(qGreen(p) - c.green()) <= tol && std::abs(qBlue(p) - c.blue()) <= tol) ++n;
        }
    return n;
}

/// Pixels of `row` in `with` that are clearly the colour `c` and not what `without` (the same layout, nothing in the row) has in that place: the ink of text in that
/// colour. Antialiasing edges count for neither (an exact match of every pixel would flake with the rasteriser).
int inkNearerTo(const QImage& with, const QImage& without, const QRect& row, const QColor& c) {
    const auto dist = [](QRgb a, int r, int g, int b) { return std::abs(qRed(a) - r) + std::abs(qGreen(a) - g) + std::abs(qBlue(a) - b); };
    int n = 0;
    for (int y = row.top(); y <= row.bottom(); ++y)
        for (int x = row.left(); x <= row.right(); ++x) {
            const QRgb p = with.pixel(x, y), bg = without.pixel(x, y);
            const int toInk = dist(p, c.red(), c.green(), c.blue()), toBackground = dist(p, qRed(bg), qGreen(bg), qBlue(bg));
            if (toBackground > 96 && toInk * 2 < toBackground) ++n;   // far from the background and at least twice as near the ink
        }
    return n;
}

/// The note is drawn: the row differs from the same layout painted without it.
bool theNoteIsDrawn(const QSize& size, double scale, const WallState& state, bool banner, bool logo) {
    const NoteImages i = paintNote(size, scale, state, banner, logo, [](WallState& st) { st.updateNote = UpdateNote::None; });
    return !i.row.isEmpty() && differingIn(i.with, i.without, i.row) > 0;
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

    /// The note alone in the masthead's warning rows (no default-location row, no time row, no restore warning): its own size is what lastPx(Warning) says,
    /// and a painter that leaves the note out reads -1. Its sentence and colour: Updated and RolledBack differ from each other and from no note, and the
    /// calm colour (the secondary text colour) is in the row and the warning colour is not (the note is not an alarm).
    void theLastUpdateRowAloneIsDrawnAtLeast20pxInTheCalmColour_data() {
        QTest::addColumn<double>("scale");
        QTest::addColumn<int>("note");
        QTest::addColumn<bool>("banner");
        QTest::addColumn<bool>("logo");
        for (double sc : {1.0, 1.25, 1.5})
            for (int n : {1, 2})
                for (int b : {0, 1})
                    for (int l : {0, 1})
                        QTest::newRow(qPrintable(QStringLiteral("scale %1 note %2 banner %3 logo %4").arg(sc).arg(n).arg(b).arg(l))) << sc << n << bool(b) << bool(l);
    }
    void theLastUpdateRowAloneIsDrawnAtLeast20pxInTheCalmColour() {
        QFETCH(double, scale);
        QFETCH(int, note);
        QFETCH(bool, banner);
        QFETCH(bool, logo);
        WallState s = crowded(TimeWarning::None);
        s.restoreWarning = false;
        s.defaultLocation = false;   // the note is the only line of the warning role
        s.updateNote = static_cast<UpdateNote>(note);
        const QSize size(1280, 720);
        QVERIFY(theNoteIsDrawn(size, scale, s, banner, logo));
        const int px = drawnPx(size, scale, s, banner, logo, TextRole::Warning);
        QVERIFY2(px >= kMinPx, qPrintable(QStringLiteral("the note alone: %1 px (-1 = not drawn)").arg(px)));
        // the sentence: the other note is another picture in the same row, on the same layout
        const QString mine = s.updateNote == UpdateNote::Updated ? strings::updateDone() : strings::updateRolledBack();
        const QString notMine = s.updateNote == UpdateNote::Updated ? strings::updateRolledBack() : strings::updateDone();
        QVERIFY(!mine.isEmpty() && mine != notMine);
        QCOMPARE(drawnWarnings(size, scale, s, banner, logo), QStringList{mine});   // swapped sentences are red here
        const UpdateNote other = (s.updateNote == UpdateNote::Updated) ? UpdateNote::RolledBack : UpdateNote::Updated;
        const NoteImages both = paintNote(size, scale, s, banner, logo, [other](WallState& st) { st.updateNote = other; });
        QVERIFY2(differingIn(both.with, both.without, both.row) > 0, "Updated and RolledBack are not drawn alike");
        // the colour
        theme::ThemeController theme;
        const NoteImages i = paintNote(size, scale, s, banner, logo, [](WallState& st) { st.updateNote = UpdateNote::None; });
        QVERIFY(theme.palette().textSecondary.rgb() != theme.palette().dangerText.rgb());
        QVERIFY2(inkNearerTo(i.with, i.without, i.row, theme.palette().textSecondary) >= 20, "the calm colour is in the note's row");
        QCOMPARE(pixelsOfColour(i.with, i.row, theme.palette().dangerText), 0);
        QCOMPARE(pixelsOfColour(i.with, i.row, theme.palette().danger), 0);
    }

    /// UX-B6 (ruling 817): the security-file row keeps at least 20 px at 1280x720 in the crowded case, WITH a time warning (both rows drawn: the time row keeps its
    /// place), the banner, the logo, the location line and the default-location row, at every text size. It is checked as drawn: a painter that leaves it out
    /// shows no difference from the same layout without it.
    void theSecurityFileRowIsAtLeast20pxAt720pBesideATimeWarning_data() {
        QTest::addColumn<double>("scale");
        QTest::addColumn<int>("warning");
        QTest::addColumn<bool>("banner");
        QTest::addColumn<bool>("logo");
        for (double sc : {1.0, 1.25, 1.5})
            for (int w : {0, 1, 2, 3, 4})
                for (int b : {0, 1})
                    for (int l : {0, 1})
                        QTest::newRow(qPrintable(QStringLiteral("scale %1 warning %2 banner %3 logo %4").arg(sc).arg(w).arg(b).arg(l))) << sc << w << bool(b) << bool(l);
    }
    void theSecurityFileRowIsAtLeast20pxAt720pBesideATimeWarning() {
        QFETCH(double, scale);
        QFETCH(int, warning);
        QFETCH(bool, banner);
        QFETCH(bool, logo);
        WallState s = crowded(static_cast<TimeWarning>(warning));
        s.restoreWarning = false;
        s.securityFile = true;
        const QSize size(1280, 720);
        const LayoutInput in = layoutInputFor(s, size, scale, banner, logo);
        QVERIFY(in.securityFile && in.timeWarning == (warning != 0));
        const NoteImages i = paintNote(size, scale, s, banner, logo, [](WallState& st) { st.securityFile = false; });
        QVERIFY2(!i.row.isEmpty() && differingIn(i.with, i.without, i.row) > 0, "the row is drawn");
        const int warn = drawnPx(size, scale, s, banner, logo, TextRole::Warning);
        QVERIFY2(warn >= kMinPx, qPrintable(QStringLiteral("a warning row %1 px").arg(warn)));
        if (warning != 0) {   // the time row is drawn as well, in its place
            const WallLayout L = computeLayout(in);
            QVERIFY(!L.timeWarning.isEmpty() && !L.restoreWarning.isEmpty());
        }
        // the order, as drawn (row 24, ruling 834, 859 B2, 860): the time's row first, since it is the room's, then this row (the shared notice row), then the
        // default-location row; the time warning is never pushed out
        const QStringList said = drawnWarnings(size, scale, s, banner, logo);
        const QStringList want = warning != 0 ? QStringList{timeWarningText(s.timeWarning), strings::securityFile(), strings::defaultLocationWarning()}
                                              : QStringList{strings::securityFile(), strings::defaultLocationWarning()};
        QCOMPARE(said, want);
    }

    /// UX-B6: the «!» of the triangle can be seen on its fill, in every look of the wall. Row 25 (M-G2): the fill is the fixed `noticeText` token, the same in all four
    /// looks (it used to be the occasion's bright accent, which on a shahadah day is 1.57:1 against the danger red); the mark inside it must be far darker than it (the
    /// accent on the bright accent was about 1.26:1: invisible from across a hall). RED until the token exists (and then until the painter reads it).
    void theSecurityFileTrianglesMarkIsFarDarkerThanItsFillInEveryLook() {
        const QSize size(1280, 720);
        for (theme::Occasion occasion : {theme::Occasion::Normal, theme::Occasion::Shahadah, theme::Occasion::Wiladah, theme::Occasion::Eid})
            for (double scale : {1.0, 1.5}) {
                const theme::Palette& pal = theme::paletteFor(occasion);
                WallState s = crowded(TimeWarning::None);
                s.restoreWarning = false;
                s.defaultLocation = false;
                s.securityFile = true;
                const WallLayout layout = computeLayout(layoutInputFor(s, size, scale, false, true));
                WallPainter painter;
                QImage img(size, QImage::Format_ARGB32_Premultiplied);
                img.fill(Qt::black);
                QPainter p(&img);
                BannerFrame frame;
                painter.paint(&p, s, layout, pal, scale, frame);
                p.end();
                const QString why = QStringLiteral("look %1 scale %2").arg(int(occasion)).arg(scale);
                const QRect row = layout.restoreWarning.toAlignedRect().intersected(QRect(QPoint(0, 0), size));
                QVERIFY2(!row.isEmpty(), qPrintable(why));
                const auto lum = [](QRgb c) { return 0.2126 * qRed(c) + 0.7152 * qGreen(c) + 0.0722 * qBlue(c); };
                const auto isFill = [&](QRgb c) {
                    return std::abs(qRed(c) - pal.noticeText.red()) <= 3 && std::abs(qGreen(c) - pal.noticeText.green()) <= 3 && std::abs(qBlue(c) - pal.noticeText.blue()) <= 3;
                };
                // the triangle is the start (right) end of the row: the bright accent's right-most pixel is its corner; the text is further left, past the gap
                int right = -1;
                for (int x = row.right(); x >= row.left() && right < 0; --x)
                    for (int y = row.top(); y <= row.bottom(); ++y)
                        if (isFill(img.pixel(x, y))) { right = x; break; }
                QVERIFY2(right >= 0, qPrintable(why + QStringLiteral(": no triangle")));
                const double iconW = std::min(row.height() * 0.62, 44 * layout.unit);
                const int left = std::max(row.left(), int(right - iconW) - 1);
                double darkest = 1e9;
                for (int y = row.top(); y <= row.bottom(); ++y) {
                    int l = -1, r = -1;
                    for (int x = left; x <= right; ++x)
                        if (isFill(img.pixel(x, y))) { if (l < 0) l = x; r = x; }
                    if (l < 0 || r - l < 6) continue;   // the apex and the base's rows with nothing inside
                    for (int x = l + 2; x <= r - 2; ++x) darkest = std::min(darkest, lum(img.pixel(x, y)));
                }
                const double fill = lum(pal.noticeText.rgb());
                QVERIFY2(darkest < fill * 0.5, qPrintable(why + QStringLiteral(": the mark is %1 against a fill of %2").arg(darkest).arg(fill)));
            }
    }

    /// Row 25: the notice's warning colour does not follow the occasion. In all four looks the security-file row and the default-location line are drawn in the one
    /// fixed `noticeText` (its triangle's fill and both texts), and none of the occasion's own bright accent is in either row where it differs (shahadah's #c77474 sat
    /// 1.57:1 from the danger red). Red today: the rows are drawn in `accentBright` / `accent`.
    void theNoticeRowsDoNotFollowTheOccasion() {
        const QSize size(1280, 720);
        for (theme::Occasion occasion : {theme::Occasion::Normal, theme::Occasion::Shahadah, theme::Occasion::Wiladah, theme::Occasion::Eid}) {
            const theme::Palette& pal = theme::paletteFor(occasion);
            WallState s = crowded(TimeWarning::None);
            s.restoreWarning = false;
            s.securityFile = true;
            s.defaultLocation = true;
            const WallLayout layout = computeLayout(layoutInputFor(s, size, 1.0, false, true));
            WallPainter painter;
            QImage img(size, QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::black);
            QPainter p(&img);
            BannerFrame frame;
            painter.paint(&p, s, layout, pal, 1.0, frame);
            p.end();
            const QString why = QStringLiteral("look %1").arg(int(occasion));
            for (const QRectF& rowF : {layout.restoreWarning, layout.defaultWarning}) {
                const QRect row = rowF.toAlignedRect().intersected(QRect(QPoint(0, 0), size));
                QVERIFY2(!row.isEmpty(), qPrintable(why));
                QVERIFY2(pixelsOfColour(img, row, pal.noticeText, 3) >= 20, qPrintable(why + QStringLiteral(": the fixed notice colour is in the row")));
                if (pal.accentBright != pal.noticeText) QCOMPARE(pixelsOfColour(img, row, pal.accentBright, 3), 0);
                if (pal.accent != pal.noticeFill) QCOMPARE(pixelsOfColour(img, row, pal.accent, 3), 0);
            }
        }
    }

    /// UX-B6: the row alone (the only line of the warning role): its own size, its colour, its place in the order. The warning colour (the default-location line's),
    /// never the danger colour; an unfinished restore, which is the one with something to do on the wall, wins the row, and this row wins the older backup's warning
    /// and the update's note: a picture of the row with and without them is the same.
    void theSecurityFileRowAloneIsInTheWarningColourAndKeepsItsPlaceInTheOrder() {
        for (double scale : {1.0, 1.5}) {
            WallState s = crowded(TimeWarning::None);
            s.restoreWarning = false;
            s.defaultLocation = false;   // the only line of the warning role
            s.securityFile = true;
            const QSize size(1280, 720);
            const int px = drawnPx(size, scale, s, false, true, TextRole::Warning);
            QVERIFY2(px >= kMinPx, qPrintable(QStringLiteral("alone: %1 px (-1 = not drawn)").arg(px)));
            theme::ThemeController theme;
            const theme::Palette pal = theme.palette();
            const NoteImages i = paintNote(size, scale, s, false, true, [](WallState& st) { st.securityFile = false; });
            QVERIFY(differingIn(i.with, i.without, i.row) > 0);
            QVERIFY2(inkNearerTo(i.with, i.without, i.row, pal.noticeText) >= 20, "the warning colour is in the row");
            QCOMPARE(drawnWarnings(size, scale, s, false, true), QStringList{strings::securityFile()});   // its own sentence
            QCOMPARE(pixelsOfColour(i.with, i.row, pal.dangerText), 0);
            QCOMPARE(pixelsOfColour(i.with, i.row, pal.danger), 0);
            // the others give way to it: with the older-backup warning or the update's note due as well, the row is the same picture
            WallState more = s;
            more.restoreWarning = true;
            more.updateNote = UpdateNote::RolledBack;
            const NoteImages m = paintNote(size, scale, more, false, true, [](WallState& st) { st.securityFile = false; st.restoreWarning = false; st.updateNote = UpdateNote::None; });
            QVERIFY2(differingIn(m.with, i.with, m.row) == 0 && m.row == i.row, "the row says the same with the older backup and the update's note due");
            QCOMPARE(drawnWarnings(size, scale, more, false, true), QStringList{strings::securityFile()});   // and not the older backup's sentence nor the note's
            // and an unfinished restore wins it: this row is then not drawn (the picture equals the one of the restore alone)
            WallState restore = s;
            restore.restoreIncomplete = true;
            const NoteImages r = paintNote(size, scale, restore, false, true, [](WallState& st) { st.securityFile = false; });
            QVERIFY2(differingIn(r.with, r.without, r.row) == 0, "an unfinished restore keeps the row, with or without the security file");
            QVERIFY2(differingIn(r.with, i.with, r.row) > 0, "and what it says is not this row");
            QCOMPARE(drawnWarnings(size, scale, restore, false, true), QStringList{strings::restoreIncomplete()});
        }
    }

    /// M-G2 D3 (B8): the five times are drawn at one size, from one reference fit of «٠٠:٠٠» (+ the suffix at 0.6), and so are the five names. At 1080p
    /// the cells are wide enough that the fit does not cut the size the layout gave the times (r, not the secondary scale s), so they are as big as it says
    /// (12 h at x-large, where the cell's width may cap the fit: at least 1.10 times what 'كبير' draws).
    void theFiveTimesShareOneSize() {
        for (const QString& format : {QStringLiteral("12"), QStringLiteral("24")}) {
            int largePx = -1;   // the times' px at 'كبير' (1.25), for the step to 'كبير جداً'
            for (double scale : {1.0, 1.25, 1.5}) {
                config::Config cfg = walltest::najafConfig();
                cfg.clockFormat = format;
                const WallState s = computeWall(walltest::contextFor(cfg), walltest::momentAt(walltest::baghdadUtc(2027, 3, 15, 10, 0))).state;
                const QSize size(1920, 1080);
                const WallLayout L = computeLayout(layoutInputFor(s, size, scale, false, false));
                WallPainter painter;
                QImage img(size, QImage::Format_ARGB32_Premultiplied);
                img.fill(Qt::black);
                QPainter p(&img);
                painter.paint(&p, s, L, theme::paletteFor(s.occasion), scale, BannerFrame());
                p.end();
                const QString why = QStringLiteral("%1 h, scale %2").arg(format).arg(scale);
                const QList<int> times = painter.drawnPx(TextRole::CellTime), names = painter.drawnPx(TextRole::CellName);
                QCOMPARE(times.size(), 5);
                QCOMPARE(names.size(), 5);
                for (int px : times) QVERIFY2(px == times.first(), qPrintable(why + QStringLiteral(": times at %1 and %2 px").arg(px).arg(times.first())));
                for (int px : names) QVERIFY2(px == names.first(), qPrintable(why + QStringLiteral(": names at %1 and %2 px").arg(px).arg(names.first())));
                // the size the layout gave the times is drawn, except where the 12 h suffix makes x-large wider than the cell (plan Q3, plan section 4: 74 S
                // capped only by the cell's width, 104.6 design px at 12 h); there the step from 'كبير' still holds (plan section 2: x-large >= 1.10 x large, B9)
                const double target = L.designPx(TextRole::CellTime) * L.unit;
                if (format == QLatin1String("12") && scale > 1.25) {
                    QVERIFY(largePx > 0);
                    QVERIFY2(times.first() >= 1.10 * largePx - 1, qPrintable(why + QStringLiteral(": times at %1 px, 'كبير' at %2").arg(times.first()).arg(largePx)));
                } else {
                    QVERIFY2(times.first() >= std::floor(target) - 1, qPrintable(why + QStringLiteral(": times at %1 px, the layout gave %2").arg(times.first()).arg(target)));
                }
                if (scale == 1.25) largePx = times.first();
            }
        }
    }

    /// M-G2 B14: the clock is three runs, hours, colon, minutes, placed left to right as the digits read (no spaces inside the string: they would reorder the
    /// digit runs, and ١٠:٠٠ would show as 00:10), with at least 0.1 em clear on each side of the colon so ١٠:٠٠ is not one row of near-identical diamonds.
    void theClockIsThreeRunsInOrder() {
        const WallState s = computeWall(walltest::contextFor(walltest::najafConfig()), walltest::momentAt(walltest::baghdadUtc(2027, 3, 15, 10, 0))).state;
        QVERIFY2(s.clockTime.contains(QLatin1Char(':')), qPrintable(s.clockTime));
        for (const QSize& size : {QSize(1280, 720), QSize(1920, 1080)}) {
            const WallLayout L = computeLayout(layoutInputFor(s, size, 1.25, false, false));
            for (WallPainter::ClockColon style : {WallPainter::ClockColon::Plain, WallPainter::ClockColon::SpacedDim}) {
                WallPainter painter;
                painter.setClockColonStyle(style);
                QImage img(size, QImage::Format_ARGB32_Premultiplied);
                img.fill(Qt::black);
                QPainter p(&img);
                painter.paint(&p, s, L, theme::paletteFor(s.occasion), 1.25, BannerFrame());
                p.end();
                const QVector<QRectF> runs = painter.clockRuns();
                QCOMPARE(runs.size(), 3);
                const QRectF hours = runs[0], colon = runs[1], minutes = runs[2];
                const double em = painter.drawnPx(TextRole::Clock).value(0, -1);
                QVERIFY(em > 0);
                const QString why = QStringLiteral("%1x%2 style %3: hours %4..%5 colon %6..%7 minutes %8..%9").arg(size.width()).arg(size.height()).arg(int(style))
                                        .arg(hours.left()).arg(hours.right()).arg(colon.left()).arg(colon.right()).arg(minutes.left()).arg(minutes.right());
                QVERIFY2(hours.right() + 0.1 * em <= colon.left(), qPrintable(why));
                QVERIFY2(colon.right() + 0.1 * em <= minutes.left(), qPrintable(why));
                QVERIFY2(L.clock.contains(hours.united(minutes).adjusted(1, 1, -1, -1)), qPrintable(why + QStringLiteral(": inside the clock's box")));
            }
        }
    }

    /// 1.0.6: the arch goes round the digits, whatever the time (the widest, «١» at the edges, a one-digit hour), the size, the text size and the day, at every
    /// place of the drift; and the suffix is close to the hours and stands on their line.
    void theArchClearsTheDigitsAndTheSuffixStandsWithThem() {
        WallState s = computeWall(walltest::contextFor(walltest::najafConfig()), walltest::momentAt(walltest::baghdadUtc(2027, 3, 15, 10, 0))).state;
        for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080), QSize(3840, 2160)})
            for (double scale : {1.0, 1.25, 1.5})
                for (int event : {0, 1, 2})
                    for (const QString& time : {QStringLiteral("١٠:٠٠"), QStringLiteral("١١:١١"), QStringLiteral("٤:٣٥"), QStringLiteral("١٢:٥٨")})
                        for (const QString& suffix : {QStringLiteral("ص"), QStringLiteral("م"), QString()}) {
                            if (size.width() == 3840 && (scale != 1.25 || suffix != QStringLiteral("ص"))) continue;   // 4K: the default size only, for run time
                            s.clockTime = time;
                            s.clockSuffix = suffix;
                            s.twelveHour = !suffix.isEmpty();
                            s.hasEvent = event > 0;
                            s.event.today = event == 2;
                            s.event.title = QStringLiteral("مناسبة");
                            const WallLayout L = computeLayout(layoutInputFor(s, size, scale, false, false));
                            WallPainter painter;
                            QImage img(size, QImage::Format_ARGB32_Premultiplied);
                            img.fill(Qt::black);
                            QPainter p(&img);
                            p.setClipRect(L.clockZone);
                            painter.paint(&p, s, L, theme::paletteFor(s.occasion), scale, BannerFrame());
                            p.end();
                            const QString why = QStringLiteral("%1x%2 scale %3 event %4 %5").arg(size.width()).arg(size.height()).arg(scale).arg(event).arg(time);
                            const QRectF arch = painter.archBox();
                            QVERIFY2(!arch.isEmpty() && arch.top() > L.dates.bottom() && arch.bottom() < L.clockZone.bottom(), qPrintable(why + QStringLiteral(": the arch is there")));
                            QVector<QRectF> inks = painter.clockRuns();
                            QCOMPARE(inks.size(), 3);
                            const QRectF hours = inks[0];
                            if (!suffix.isEmpty()) {
                                const double em = painter.drawnPx(TextRole::Clock).value(0, -1);
                                const QRectF mark = painter.suffixInk();
                                const double gap = (hours.left() - mark.right()) / em;
                                QVERIFY2(gap > 0.05 && gap < 0.15, qPrintable(why + QStringLiteral(": the suffix %1 em from the hours").arg(gap)));
                                QVERIFY2(std::abs(mark.bottom() - hours.bottom()) <= 0.03 * em + 1, qPrintable(why + QStringLiteral(": the suffix ends at %1, the hours at %2").arg(mark.bottom()).arg(hours.bottom())));
                                inks << mark;
                            }
                            const double drift = kDriftAmplitude * L.unit, inset = ornament::kArchInsetDesignPx * L.unit, half = arch.width() / 2 - inset;
                            for (const QRectF& ink : inks)
                                for (double x : {ink.left(), ink.right()}) {
                                    const double off = std::abs(x - arch.center().x()) + drift;
                                    QVERIFY2(off < half - 4 * L.unit, qPrintable(why + QStringLiteral(": a side crosses the ink")));
                                    QVERIFY2(ink.bottom() + drift < L.nextBlock.top() + 2 * L.unit, qPrintable(why + QStringLiteral(": the ink reaches the pill")));
                                    QVERIFY2(ink.top() - drift > arch.top() + inset + ornament::archDepth(half, painter.archRise(), off) + 4 * L.unit,
                                             qPrintable(why + QStringLiteral(": the head crosses the ink")));
                                }
                        }
    }

    /// 1.0.6: the feet of the arch stand on the pill of the large line, on its straight top edge, however short the line is.
    void theArchStandsOnThePillOfAShortLine() {
        WallState s = computeWall(walltest::contextFor(walltest::najafConfig()), walltest::momentAt(walltest::baghdadUtc(2027, 3, 15, 10, 0))).state;
        s.nextName = QStringLiteral("الفجر");
        s.countdown = QStringLiteral("بعد ٧ دقائق");
        for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (double scale : {1.0, 1.25, 1.5})
                for (bool event : {false, true}) {
                    s.hasEvent = event;
                    s.event.today = event;
                    s.event.title = QStringLiteral("مناسبة");
                    const WallLayout L = computeLayout(layoutInputFor(s, size, scale, false, false));
                    WallPainter painter;
                    QImage img(size, QImage::Format_ARGB32_Premultiplied);
                    img.fill(Qt::black);
                    QPainter p(&img);
                    painter.paint(&p, s, L, theme::paletteFor(s.occasion), scale, BannerFrame());
                    p.end();
                    const QRectF arch = painter.archBox(), pill = painter.nextLineArea(s, L, scale);
                    const QString why = QStringLiteral("%1x%2 scale %3 event %4: arch %5..%6 pill %7..%8").arg(size.width()).arg(size.height()).arg(scale).arg(event)
                                            .arg(arch.left()).arg(arch.right()).arg(pill.left()).arg(pill.right());
                    QVERIFY2(!arch.isEmpty(), qPrintable(why));
                    QVERIFY2(pill.left() + pill.height() / 2 <= arch.left() + 0.5 && pill.right() - pill.height() / 2 >= arch.right() - 0.5, qPrintable(why));
                    QVERIFY2(pill.left() >= L.nextBlock.left() - 0.5 && pill.right() <= L.nextBlock.right() + 0.5, qPrintable(why));
                }
    }

    /// 1.0.6: the corner clock of the dua and rakah screens is at least as tall as the wall's cell names, and its ink stays in its own box at the top (which the
    /// 1.0.6: the pill stands still. At the two ends of the drift its rows are the same pixels, the digits have moved, and at their lowest they end above it:
    /// on the ordinary wall, and on the most crowded one, where there is no arch.
    void theLargeLineStandsStillWhileTheDigitsDrift() {
        WallState s = computeWall(walltest::contextFor(walltest::najafConfig()), walltest::momentAt(walltest::baghdadUtc(2027, 3, 15, 10, 0))).state;
        for (bool crowded : {false, true})
            for (const QSize& size : {QSize(1280, 720), QSize(1920, 1080)}) {
                const double scale = crowded ? 1.5 : 1.25;
                if (crowded) {
                    s.hasEvent = true;
                    s.event.today = true;
                    s.event.title = QStringLiteral("مناسبة");
                    s.defaultLocation = s.securityFile = true;
                    s.timeWarning = TimeWarning::ClockDoubt;
                } else {
                    s.hasEvent = false;
                    s.defaultLocation = s.securityFile = false;
                    s.timeWarning = TimeWarning::None;
                }
                const WallLayout L = computeLayout(layoutInputFor(s, size, scale, crowded, crowded));
                const QString why = QStringLiteral("%1x%2 crowded %3").arg(size.width()).arg(size.height()).arg(crowded);
                QImage images[2];
                for (int end = 0; end < 2; ++end) {
                    const int d = end == 0 ? -kDriftAmplitude : kDriftAmplitude;
                    s.drift = QPoint(d, d);
                    WallPainter painter;
                    images[end] = QImage(size, QImage::Format_ARGB32_Premultiplied);
                    images[end].fill(Qt::black);
                    QPainter p(&images[end]);
                    painter.paint(&p, s, L, theme::paletteFor(s.occasion), scale, BannerFrame());
                    p.end();
                    QCOMPARE(painter.clockRuns().size(), 3);
                    for (const QRectF& ink : painter.clockRuns())
                        QVERIFY2(ink.bottom() + kDriftAmplitude * L.unit < L.nextBlock.top() + 2 * L.unit, qPrintable(why + QStringLiteral(": the digits reach the pill")));
                }
                const QRect line = L.nextBlock.adjusted(0, 2 * L.unit, 0, 0).toAlignedRect();
                QVERIFY2(images[0].copy(line) == images[1].copy(line), qPrintable(why + QStringLiteral(": the large line moved")));
                QVERIFY2(images[0].copy(L.clock.toAlignedRect()) != images[1].copy(L.clock.toAlignedRect()), qPrintable(why + QStringLiteral(": the digits did not move")));
            }
    }

    /// screens keep free: the title's band is narrowed by it and the text starts below), at every size, text size and hour form.
    void theCornerClockIsAsTallAsTheCellNames() {
        for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080), QSize(3840, 2160)})
            for (double scale : {1.0, 1.25, 1.5})
                for (bool twelve : {true, false})
                    for (int minute : {4 * 60 + 35, 11 * 60 + 11, 12 * 60 + 58, 22 * 60}) {
                        const common::FakeClock clock(common::UtcMs{minute * 60000LL}, 0);
                        const shell::CornerClock corner{&clock, [twelve] { return twelve; }, {}};
                        const theme::Metrics m(size, scale);
                        LayoutInput in;
                        in.size = size;
                        in.textScale = scale;
                        in.hasEvent = false;
                        const WallLayout L = computeLayout(in);
                        const int px = shell::cornerClockPx(shell::cornerClockText(corner), m);
                        const QString why = QStringLiteral("%1x%2 scale %3 minute %4: %5 px").arg(size.width()).arg(size.height()).arg(scale).arg(minute).arg(px);
                        QVERIFY2(px >= std::floor(L.designPx(TextRole::CellName) * L.unit), qPrintable(why));
                        QCOMPARE(px, static_cast<int>(m.textPx(74)));
                        QVERIFY2(shell::cornerClockBox(m).bottom() < m.px(150), qPrintable(why));   // the dua page's text starts there
                        const QRect box = shell::cornerClockBox(m).toAlignedRect();
                        QImage img(box.right() + 200, box.bottom() + 200, QImage::Format_ARGB32_Premultiplied);
                        img.fill(Qt::transparent);
                        QPainter p(&img);
                        shell::paintCornerClock(&p, corner, m, Qt::white);
                        p.end();
                        int inside = 0, outside = 0;
                        for (int y = 0; y < img.height(); ++y)
                            for (int x = 0; x < img.width(); ++x)
                                if (qAlpha(img.pixel(x, y)) > 8) ++(box.contains(x, y) ? inside : outside);
                        QVERIFY2(inside > 100 && outside == 0, qPrintable(why + QStringLiteral(", %1 px of ink outside the box").arg(outside)));
                    }
    }

    /// M-G2 B13 (addendum section 2): text in the accent uses the text tokens. On a shahadah day they differ from the ornament tokens (#d98a8a / #e6a6a6 against
    /// #b25656 / #c77474), so the pixels say which one drew: the Hijri date and the next prayer's name
    /// (accentBrightText); none of their solid pixels is the ornament colour.
    void theShahadahTextUsesTheTextTokens() {
        const WallState s = computeWall(walltest::contextFor(walltest::najafConfig()), walltest::momentAt(walltest::baghdadUtc(2027, 1, 3, 10, 0))).state;
        const theme::Palette& pal = theme::paletteFor(s.occasion);
        QVERIFY2(pal.accentBrightText != pal.accentBright && pal.accentText != pal.accent, "the shahadah look tells the two tokens apart");
        const QSize size(1920, 1080);
        const WallLayout L = computeLayout(layoutInputFor(s, size, 1.25, false, false));
        WallPainter painter;
        QImage img(size, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::black);
        QPainter p(&img);
        painter.paint(&p, s, L, pal, 1.25, BannerFrame());
        p.end();
        const QRect line = L.nextBlock.toAlignedRect();   // the large line stands still (1.0.6): only the digits drift
        const QRect hijri = QRectF(L.dates.center().x(), L.dates.top(), L.dates.width() / 2, L.dates.height()).toAlignedRect();
        QVERIFY2(pixelsOfColour(img, hijri, pal.accentBrightText) >= 20, "the Hijri date in accentBrightText");
        QCOMPARE(pixelsOfColour(img, hijri, pal.accentBright), 0);
        QVERIFY2(pixelsOfColour(img, line, pal.accentBrightText) >= 20, "the next prayer's name in accentBrightText");
        QCOMPARE(pixelsOfColour(img, line, pal.accentBright), 0);
    }

    /// M-G2 row 22 (addendum section 4.2, ruling 772): text does not stand on a drawn line. When the prayers are not available, the sentence that says so sits in the
    /// clock zone, so the mihrab's arch is not drawn behind it (the halo stays). Seen against the same layout with the sentence's box taken away: the arch then
    /// comes back, so the two pictures differ outside the sentence's box too, where only the arch can be.
    void theArchIsNotDrawnBehindTheUnavailableSentence() {
        config::Config cfg = walltest::najafConfig();
        cfg.location.lat = 78.2;   // no prayer times at this latitude (the scene "unavailable")
        cfg.location.lng = 15.6;
        const WallState s = computeWall(walltest::contextFor(cfg), walltest::momentAt(walltest::baghdadUtc(2027, 6, 21, 12, 0))).state;
        QVERIFY(s.prayers != PrayerAvailability::Available);
        const QSize size(1366, 768);
        const WallLayout L = computeLayout(layoutInputFor(s, size, 1.25, false, false));
        QVERIFY(!L.unavailable.isEmpty());
        WallLayout bare = L;
        bare.unavailable = QRectF();   // nothing to say there: the arch is drawn as on any wall
        auto paint = [&](const WallLayout& layout) {
            WallPainter painter;
            QImage img(size, QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::black);
            QPainter p(&img);
            painter.paint(&p, s, layout, theme::paletteFor(s.occasion), 1.25, BannerFrame());
            p.end();
            return img;
        };
        const QImage with = paint(L), without = paint(bare);
        const QRect zone = L.clockZone.toAlignedRect(), sentence = L.unavailable.adjusted(-24, -24, 24, 24).toAlignedRect();
        int differ = 0;
        for (int y = zone.top(); y <= zone.bottom(); ++y)
            for (int x = zone.left(); x <= zone.right(); ++x) {
                if (sentence.contains(x, y)) continue;
                const QRgb a = with.pixel(x, y), b = without.pixel(x, y);
                if (std::max({std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)), std::abs(qBlue(a) - qBlue(b))}) > 24) ++differ;
            }
        QVERIFY2(differ >= 50, qPrintable(QStringLiteral("%1 pixels of the arch differ outside the sentence's box").arg(differ)));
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
