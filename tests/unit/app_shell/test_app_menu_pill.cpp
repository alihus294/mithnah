// The «القائمة» pill's one rectangle and its faded look (M-G2 plan Phase 1C: B15, D20; ruling 864 point 3).
//
// RED until Phase 1C: `shell::menuPillRect`, `shell::paintMenuPill` and `shell::kMenuPillFadedOpacity` do not exist yet (a compile error today), and when they do
// the faded label must read: at today's 0.45 it is 3.73-3.92:1 on its own faded fill (addendum section 4.2 row D20), at 0.70 it is 6.69-7.04:1.
#include <QtTest>

#include <QImage>
#include <QPainter>

#include <cmath>
#include <cstdlib>

#include "fonts/font_set.h"
#include "shell/floating_menu.h"
#include "theme/tokens.h"

using namespace mithnah;

namespace {

const theme::Occasion kLooks[] = {theme::Occasion::Normal, theme::Occasion::Shahadah, theme::Occasion::Wiladah, theme::Occasion::Eid};

double luminance(const QColor& c) {
    auto f = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * f(c.redF()) + 0.7152 * f(c.greenF()) + 0.0722 * f(c.blueF());
}
double ratio(const QColor& a, const QColor& b) {
    const double l1 = std::max(luminance(a), luminance(b)), l2 = std::min(luminance(a), luminance(b));
    return (l1 + 0.05) / (l2 + 0.05);
}
QColor over(const QColor& top, double a, const QColor& under) {
    auto mix = [&](double t, double u) { return t * a + u * (1 - a); };
    return QColor::fromRgbF(mix(top.redF(), under.redF()), mix(top.greenF(), under.greenF()), mix(top.blueF(), under.blueF()));
}

}  // namespace

class TestMenuPill : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(fonts::loadUiFont().ok()); }   // paintMenuPill draws the label: in the app's font, as every text-painting test does

    /// The rectangle is the pill of FloatingMenu::relayout, as a pure function of the window: 280 x 96 design px, space::k5 from the left and bottom edges, each
    /// size cut to whole pixels (the widget's geometry is integers). It stays inside the window at every size the wall runs at and at the clamped extremes.
    void theRectangleIsThePillAndStaysInsideTheWindow() {
        const QSize sizes[] = {QSize(1920, 1080), QSize(1366, 768), QSize(1280, 720), QSize(2560, 1440), QSize(3840, 2160), QSize(1024, 768), QSize(800, 600), QSize(480, 270)};
        for (const QSize& size : sizes) {
            const QRect r = shell::menuPillRect(size);
            const QString why = QStringLiteral("%1x%2").arg(size.width()).arg(size.height());
            const theme::Metrics m(size);
            QCOMPARE(r.width(), static_cast<int>(m.px(280)));
            QCOMPARE(r.height(), static_cast<int>(m.px(96)));
            QCOMPARE(r.left(), static_cast<int>(m.px(theme::space::k5)));
            QCOMPARE(r.top() + r.height(), size.height() - static_cast<int>(m.px(theme::space::k5)));   // the bottom edge, as a size would add up
            QVERIFY2(QRect(QPoint(0, 0), size).contains(r), qPrintable(why));
            QVERIFY2(r.right() < size.width() / 2, qPrintable(why + QStringLiteral(": the pill is a corner thing")));
        }
        const QRect wall = shell::menuPillRect(QSize(1920, 1080));   // the design size: the numbers of the design
        QCOMPARE(wall, QRect(24, 1080 - 96 - 24, 280, 96));
    }

    /// The pill's rectangle depends on the window and nothing else: no widget, no text scale (the text size setting acts on text, not on chrome).
    void theRectangleIsPure() {
        QCOMPARE(shell::menuPillRect(QSize(1366, 768)), shell::menuPillRect(QSize(1366, 768)));
        QVERIFY(shell::menuPillRect(QSize(1366, 768)) != shell::menuPillRect(QSize(1280, 720)));
    }

    /// D20: the faded pill. The fade is per primitive (paintMenuPill sets the opacity, then draws the fill, then the text), so the label sits on the already
    /// faded fill. Over bgBase and bgInset (the two backdrops a wall puts there), in all four looks, the faded label reads 4.5:1 on that fill.
    /// Today (0.45): 3.73-3.92. At 0.70: 6.69-7.04.
    void theFadedLabelReads() {
        QVERIFY2(shell::kMenuPillFadedOpacity >= 0.70, "D20: the faded opacity is 0.70, not 0.45");
        QVERIFY(shell::kMenuPillFadedOpacity < 1.0);   // still faded: the pill is meant to sit back after 12 s
        for (theme::Occasion o : kLooks) {
            const theme::Palette& p = theme::paletteFor(o);
            for (const QColor& under : {p.bgBase, p.bgInset}) {
                const QColor fill = over(p.bgSurface, shell::kMenuPillFadedOpacity, under);
                const QColor label = over(p.textPrimary, shell::kMenuPillFadedOpacity, fill);
                const double r = ratio(label, fill);
                QVERIFY2(r >= 4.5, qPrintable(QStringLiteral("look %1 over %2: %3").arg(QLatin1String(theme::occasionName(o)), under.name()).arg(r)));
            }
        }
    }

    /// The painter really uses the constant: the faded pill's fill, off the label, is bgSurface at kMenuPillFadedOpacity over what is behind it; the awake pill's
    /// is bgSurface itself. (paintEvent and this test call one function, paintMenuPill, so what is tested is what is shown.)
    void theFadedPillIsPaintedAtThatOpacity() {
        const QSize size(1280, 720);
        const QRect r = shell::menuPillRect(size);
        const theme::Metrics m(size);
        const auto close = [](QRgb a, const QColor& b) {
            return std::abs(qRed(a) - b.red()) <= 3 && std::abs(qGreen(a) - b.green()) <= 3 && std::abs(qBlue(a) - b.blue()) <= 3;
        };
        for (theme::Occasion o : kLooks) {
            const theme::Palette& p = theme::paletteFor(o);
            for (bool faded : {false, true}) {
                QImage img(size, QImage::Format_ARGB32_Premultiplied);
                img.fill(p.bgBase);
                QPainter painter(&img);
                shell::paintMenuPill(&painter, QRectF(r), p, m, faded);
                painter.end();
                // the left half-circle's centre: well clear of the label in the middle and of the 2 px hairline at the edge
                const QPoint at(r.left() + r.height() / 2, r.center().y());
                const QColor want = faded ? over(p.bgSurface, shell::kMenuPillFadedOpacity, p.bgBase) : p.bgSurface;
                QVERIFY2(close(img.pixel(at), want), qPrintable(QStringLiteral("look %1 faded %2: %3 vs %4").arg(QLatin1String(theme::occasionName(o))).arg(int(faded)).arg(QColor(img.pixel(at)).name(), want.name())));
                QVERIFY2(img.pixel(QPoint(r.left() - 4, r.center().y())) == QColor(p.bgBase).rgb(), "nothing is painted outside the rectangle");
                // the label's own fade (review 1C minor 3): its solid ink is textPrimary at the same opacity over the faded fill, never textPrimary itself
                const QColor ink = faded ? over(p.textPrimary, shell::kMenuPillFadedOpacity, want) : p.textPrimary;
                const auto dist = [](QRgb a, const QColor& b) { return std::abs(qRed(a) - b.red()) + std::abs(qGreen(a) - b.green()) + std::abs(qBlue(a) - b.blue()); };
                int nearInk = 0, fullInk = 0;
                const QRect label = r.adjusted(r.width() / 4, r.height() / 4, -r.width() / 4, -r.height() / 4);
                for (int y = label.top(); y <= label.bottom(); ++y)
                    for (int x = label.left(); x <= label.right(); ++x) {
                        const QRgb px = img.pixel(x, y);
                        if (dist(px, ink) <= 9) ++nearInk;
                        if (faded && dist(px, p.textPrimary) <= 9) ++fullInk;
                    }
                QVERIFY2(nearInk >= 10, qPrintable(QStringLiteral("look %1 faded %2: %3 pixels of the label's ink %4").arg(QLatin1String(theme::occasionName(o))).arg(int(faded)).arg(nearInk).arg(ink.name())));
                QVERIFY2(fullInk == 0, qPrintable(QStringLiteral("look %1: %2 label pixels drawn at full opacity").arg(QLatin1String(theme::occasionName(o))).arg(fullInk)));
            }
        }
    }
};

QTEST_MAIN(TestMenuPill)
#include "test_app_menu_pill.moc"
