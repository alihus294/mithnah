// «القائمة» on the wall (ruling 887): the rectangle a hand can press, one pure function of the window, and the word in it, plain text with nothing behind it,
// in the colour the wall sets for its plate.
#include <QtTest>

#include <QImage>
#include <QPainter>

#include <cstdlib>

#include "fonts/font_set.h"
#include "shell/floating_menu.h"
#include "theme/tokens.h"

using namespace mithnah;

class TestMenuPill : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(fonts::loadUiFont().ok()); }   // paintMenuLabel draws in the app's font, as every text-painting test does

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

    /// The word is drawn in the colour it is given, inside the rectangle at every window and text size, and nothing else is painted: every changed pixel lies
    /// between the background and that colour.
    void theWordIsPlainTextInsideTheRectangle() {
        const QColor ground(0x10, 0x30, 0x28), colour(0xcf, 0xdc, 0xcd);
        for (const QSize& size : {QSize(1920, 1080), QSize(1280, 720), QSize(1024, 768), QSize(3840, 2160)})
            for (double scale : {1.0, 1.25, 1.5}) {
                QImage img(size, QImage::Format_RGB32);
                img.fill(ground);
                const QRect r = shell::menuPillRect(size);
                QPainter painter(&img);
                shell::paintMenuLabel(&painter, QRectF(r), colour, scale);
                painter.end();
                int solid = 0, outside = 0, foreign = 0;
                for (int y = size.height() / 2; y < size.height(); ++y)
                    for (int x = 0; x < size.width() / 2; ++x) {
                        const QRgb p = img.pixel(x, y);
                        if (p == ground.rgb()) continue;
                        if (!r.contains(x, y)) ++outside;
                        if (std::abs(qRed(p) - colour.red()) <= 3 && std::abs(qGreen(p) - colour.green()) <= 3 && std::abs(qBlue(p) - colour.blue()) <= 3) ++solid;
                        if (qRed(p) < ground.red() - 2 || qGreen(p) < ground.green() - 2 || qBlue(p) < ground.blue() - 2 || qRed(p) > colour.red() + 2 || qGreen(p) > colour.green() + 2 || qBlue(p) > colour.blue() + 2) ++foreign;
                    }
                const QString why = QStringLiteral("%1x%2 scale %3: %4 solid, %5 outside, %6 foreign").arg(size.width()).arg(size.height()).arg(scale).arg(solid).arg(outside).arg(foreign);
                QVERIFY2(solid >= 30 && outside == 0 && foreign == 0, qPrintable(why));
            }
    }
};

QTEST_MAIN(TestMenuPill)
#include "test_app_menu_pill.moc"
