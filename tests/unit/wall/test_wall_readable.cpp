// The approved wall as it is drawn (ruling 887): every text can be read from across a hall on a small screen (20 px or more at 1280x720, whatever else is on
// the wall), every text colour keeps 7:1 on the plate under it, the notices are drawn in their order and in the wall's highlight, and the clock and the times
// keep one size and their digits' order.
#include <QImage>
#include <QPainter>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "fonts/font_set.h"
#include "shell/paint_util.h"
#include "text/text_layout.h"
#include "text/text_style.h"
#include "theme/tokens.h"
#include "wall/wall_layout.h"
#include "wall/wall_model.h"
#include "wall/wall_painter.h"
#include "wall/wall_plates.h"
#include "wall/wall_strings.h"
#include "wall_test_support.h"

using namespace mithnah;
using namespace mithnah::wall;

namespace {

constexpr int kMinPx = 20;
const Look kLooks[] = {Look::Day, Look::Maghrib, Look::Night, Look::Mourning};
const QSize kSizes[] = {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080), QSize(1280, 1024), QSize(1024, 768), QSize(2560, 1080)};

QString shortNotice() { return QStringLiteral("اجتماع بعد صلاة المغرب"); }
/// Longer than one line and longer than two.
QString twoLineNotice() { return QStringLiteral("يُقام مجلس العزاء بعد صلاة المغرب والعشاء في القاعة الكبيرة، والدعوة عامة للرجال والنساء"); }

struct Shot {
    QImage image;
    WallLayout layout;
};

Shot paint(WallPainter* painter, const WallState& state, const QSize& size, double scale, const QString& announcement = QString(), bool logo = false) {
    Shot out;
    out.layout = painter->layoutFor(layoutInputFor(state, size, scale, !announcement.isEmpty(), logo), announcement);
    out.image = QImage(size, QImage::Format_RGB32);
    out.image.fill(Qt::black);
    QPainter p(&out.image);
    BannerFrame frame;
    frame.visible = !announcement.isEmpty();
    frame.text = announcement;
    painter->paint(&p, state, out.layout, frame);
    return out;
}

double luminance(QRgb c) {
    auto f = [](int v) { const double s = v / 255.0; return s <= 0.03928 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4); };
    return 0.2126 * f(qRed(c)) + 0.7152 * f(qGreen(c)) + 0.0722 * f(qBlue(c));
}
double ratio(double a, double b) { return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05); }

/// Row 25: one warning colour in every look.
QColor warningColour() { return theme::paletteFor(theme::Occasion::Normal).noticeText; }

int pixelsOfColour(const QImage& img, const QRectF& box, const QColor& c, int tol = 3) {
    int n = 0;
    const QRect r = box.toAlignedRect().intersected(img.rect());
    for (int y = r.top(); y <= r.bottom(); ++y)
        for (int x = r.left(); x <= r.right(); ++x) {
            const QRgb p = img.pixel(x, y);
            if (std::abs(qRed(p) - c.red()) <= tol && std::abs(qGreen(p) - c.green()) <= tol && std::abs(qBlue(p) - c.blue()) <= tol) ++n;
        }
    return n;
}

QString noticeText(NoticeRow row) {
    return row == NoticeRow::RestoreIncomplete ? strings::restoreIncomplete() : row == NoticeRow::SecurityFile ? strings::securityFile() : strings::restoreWarning();
}

WallState ordinary() { return computeWall(walltest::contextFor(walltest::najafConfig()), walltest::momentAt(walltest::baghdadUtc(2027, 3, 15, 10, 0))).state; }

}  // namespace

class TestWallReadable : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(fonts::loadUiFont().ok()); }

    /// Every combination of notices, a long announcement, the logo and the text sizes at 1280x720: no text under 20 px, and every notice that is due is drawn, in
    /// the order of ruling 834.
    void everyTextIsAtLeast20pxAt720pAndEveryNoticeIsDrawn() {
        const TextRole roles[] = {TextRole::MosqueName, TextRole::Date, TextRole::Gregorian, TextRole::CellName, TextRole::CellTime, TextRole::NextName, TextRole::NextTime,
                                  TextRole::Remaining, TextRole::Bottom, TextRole::Notice};
        WallPainter painter;
        int smallest = 1000;
        for (double scale : {1.0, 1.25, 1.5})
            for (int bits = 0; bits < 8; ++bits)
                for (const QString& announcement : {QString(), shortNotice(), twoLineNotice()})
                    for (NoticeRow row : {NoticeRow::RestoreIncomplete, NoticeRow::SecurityFile, NoticeRow::RestoreWarning}) {
                        WallState s = ordinary();
                        s.mosqueName = QStringLiteral("مسجد ومجمع الإمام الحسين عليه السلام الثقافي");
                        QStringList want;
                        if (bits & 1) {
                            s.timeWarning = TimeWarning::ClockDoubt;
                            want << timeWarningText(s.timeWarning);
                        }
                        if (bits & 2) {
                            s.restoreIncomplete = row == NoticeRow::RestoreIncomplete;
                            s.securityFile = row == NoticeRow::SecurityFile;
                            s.restoreWarning = row == NoticeRow::RestoreWarning;
                            QCOMPARE(int(noticeRowFor(s)), int(row));
                            want << noticeText(row);
                        }
                        if (bits & 4) {   // it shares the line above: alone it has it, else in its turn
                            s.defaultLocation = true;
                            if (bits & 2) want.removeLast();
                            for (bool minor : {true, false}) {
                                s.minorNoticeTurn = minor;
                                QCOMPARE(visibleNotice(s) == NoticeRow::DefaultLocation, !(bits & 2) || minor);
                            }
                            want << (bits & 2 ? noticeText(row) : strings::defaultLocationWarning());
                        }
                        s.secondTurn = !announcement.isEmpty();   // the minute of the announcement
                        const Shot shot = paint(&painter, s, QSize(1280, 720), scale, announcement);
                        QCOMPARE(painter.warningTexts(), want);
                        for (TextRole r : roles) {
                            const int px = painter.lastPx(r);
                            if (px < 0) continue;
                            smallest = std::min(smallest, px);
                            QVERIFY2(px >= kMinPx, qPrintable(QStringLiteral("scale %1 notices %2 role %3: %4 px").arg(scale).arg(bits).arg(int(r)).arg(px)));
                        }
                        for (const Slot& slot : {shot.layout.timeWarning, shot.layout.notice})
                            if (!slot.isEmpty()) QVERIFY(pixelsOfColour(shot.image, slot.box, warningColour()) >= 20);
                    }
        qInfo("smallest text at 1280x720: %d px", smallest);
    }

    /// Whatever stands on a plate keeps 7:1 against the lightest pixel of the plate under it, in every look and window.
    void everyColourKeepsSevenToOneOnItsPlate() {
        double worst = 100;
        for (Look look : kLooks)
            for (const QSize& size : kSizes) {
                const QImage plate = platePixmap(look, size).toImage().convertToFormat(QImage::Format_RGB32);
                QCOMPARE(plate.size(), size);
                WallState s = ordinary();
                const WallLayout L = computeLayout(layoutInputFor(s, size, 1.5, false, false));
                const WallPalette pal = wallPalette(look);
                // where letters stand: from the top of the tall ones to the depth of the marks, within the slot
                auto text = [](const Slot& at) { return QRectF(at.box.left(), at.base - 0.95 * at.px, at.box.width(), 1.4 * at.px).intersected(at.box); };
                QVector<QPair<QRectF, QColor>> parts = {{text(L.clock), pal.ink}, {text(L.clock), pal.soft}, {text(L.mosque), pal.ink}, {text(L.date), pal.ink}, {text(L.gregorian), pal.soft}, {text(L.remaining), pal.ink},
                                                        {text(L.bottomLine), pal.ink}, {text(L.bottomLarge), pal.highlight}, {L.menu, pal.soft}};
                for (const WallLayout::Cell& c : L.cells) {
                    parts << qMakePair(text(c.name), c.next ? pal.highlight : pal.ink);
                    parts << qMakePair(text(c.time), c.next ? pal.highlight : pal.ink);
                    parts << qMakePair(text(c.time), c.next ? pal.highlight : pal.soft);   // its colon
                }
                s.timeWarning = TimeWarning::ClockDoubt;
                s.securityFile = true;   // both rows a warning can stand on
                const WallLayout W = computeLayout(layoutInputFor(s, size, 1.5, false, false));
                QVERIFY(!W.timeWarning.isEmpty() && !W.notice.isEmpty());
                parts << qMakePair(text(W.timeWarning), warningColour()) << qMakePair(text(W.notice), warningColour());
                for (const auto& part : parts) {
                    const double text = luminance(part.second.rgb());
                    const QRect r = part.first.toAlignedRect().intersected(plate.rect());
                    double light = 0;
                    for (int y = r.top(); y <= r.bottom(); y += 2)
                        for (int x = r.left(); x <= r.right(); x += 2) light = std::max(light, luminance(plate.pixel(x, y)));
                    const double got = ratio(text, light);
                    worst = std::min(worst, got);
                    QVERIFY2(got >= 7.0, qPrintable(QStringLiteral("look %1 %2x%3: %4:1 in the box at %5,%6").arg(int(look)).arg(size.width()).arg(size.height()).arg(got).arg(r.x()).arg(r.y())));
                }
            }
        qInfo("worst contrast on a plate: %.1f:1", worst);
    }

    /// The triangle stands before a warning; its mark can be seen on it in every look.
    void aWarningHasATriangleAndItsMarkReads() {
        WallPainter painter;
        for (Look look : kLooks) {
            WallState s = ordinary();
            s.look = look;
            const QColor pal = warningColour();
            s.securityFile = true;
            const Shot shot = paint(&painter, s, QSize(1920, 1080), 1.25);
            const Slot& slot = shot.layout.notice;
            // the middle column of where a triangle stands: solid highlight with the dark mark inside it
            const double side = slot.px * 0.95;
            const int x = static_cast<int>(slot.box.right() - side / 2);
            int solid = 0, dark = 0;
            for (int y = static_cast<int>(slot.base - side * 0.88); y < static_cast<int>(slot.base + side * 0.12); ++y) {
                const QRgb p = shot.image.pixel(x, y);
                if (std::abs(qRed(p) - pal.red()) <= 6 && std::abs(qBlue(p) - pal.blue()) <= 6) ++solid;
                if (ratio(luminance(p), luminance(pal.rgb())) >= 7) ++dark;
            }
            QVERIFY2(solid >= 6 && dark >= 8, qPrintable(QStringLiteral("look %1: %2 solid, %3 dark").arg(int(look)).arg(solid).arg(dark)));
        }
    }

    /// The columns that wait share one size of time and one of name, whatever the digits; the next prayer is larger than all of them.
    void theWaitingTimesShareOneSize() {
        WallPainter painter;
        for (const QSize& size : kSizes)
            for (double scale : {1.0, 1.25, 1.5}) {
                const WallState s = ordinary();
                paint(&painter, s, size, scale);
                const QList<int> times = painter.drawnPx(TextRole::CellTime), names = painter.drawnPx(TextRole::CellName);
                QCOMPARE(times.size(), 4);
                QCOMPARE(names.size(), 4);
                for (int px : times) QCOMPARE(px, times.first());
                for (int px : names) QCOMPARE(px, names.first());
                QVERIFY(painter.lastPx(TextRole::NextTime) > times.first());
                QVERIFY(painter.lastPx(TextRole::NextName) > names.first());
            }
    }

    /// The layout's table of widths (wall_layout.cpp, which knows no font) is the bold font's own: a time and a name are never wider than it says.
    void theTableOfWidthsIsTheFonts() {
        text::TextStyle st = text::uiStyle(200);
        st.weight = text::kStrong;
        const auto em = [&](const QString& s) { return text::layoutText(s, st, 100000.0, 1).lineWidth(0) / 200; };
        const double colon = timeEm(QStringLiteral("٣:٣٣")) - 3 * em(QStringLiteral("٣"));
        QVERIFY2(std::abs(colon - shell::kColonEm) < 0.02, qPrintable(QString::number(colon)));
        for (int d = 0; d < 10; ++d) {
            const QString digit = QString(QChar(0x0660 + d));
            QVERIFY2(std::abs(timeEm(digit + QLatin1Char(':') + digit) - colon - 2 * em(digit)) < 0.02, qPrintable(digit));
        }
        QCOMPARE(timeEm(strings::noTime()), timeEm(QStringLiteral("٣٣:٣٣")));   // a text that is no time counts as the widest
        const QVector<PrayerCell> cells = ordinary().cells;
        for (int i = 0; i < cells.size(); ++i) {
            const double w = em(cells[i].wallName);
            QVERIFY2(w <= nameEm(i) + 0.005 && w > nameEm(i) - 0.03, qPrintable(cells[i].wallName + QStringLiteral(": %1 em").arg(w)));
        }
    }

    /// The clock is three runs, hours, colon, minutes, left to right as a time is read, the colon clear of the digits; it stays inside its box with its drift.
    /// The colon is two round dots in the soft colour, much smaller than a zero («١٠:٠٠»).
    void theClockIsThreeRunsInOrder() {
        WallPainter painter;
        painter.setReportOverflow(true);
        for (const QSize& size : kSizes)
            for (const QString& time : {QStringLiteral("١٠:٠٠"), QStringLiteral("٣:٣٣"), QStringLiteral("١٢:٥٩"), QStringLiteral("٢٣:٣٣")}) {
                WallState s = ordinary();
                s.wallClock = time;
                s.drift = QPoint(8, -8);
                const Shot shot = paint(&painter, s, size, 1.25);
                const QVector<QRectF> runs = painter.clockRuns();
                QCOMPARE(runs.size(), 3);
                const QString why = QStringLiteral("%1x%2 %3").arg(size.width()).arg(size.height()).arg(time);
                QVERIFY2(runs[0].right() < runs[1].left() && runs[1].right() < runs[2].left(), qPrintable(why));
                const QPointF drift(8 * shot.layout.unit, -8 * shot.layout.unit);
                const int px = painter.lastPx(TextRole::Clock);
                QVERIFY2(std::abs(runs[1].width() - 0.095 * px) < 0.5 && std::abs(runs[1].height() - 0.365 * px) < 0.5, qPrintable(why + QStringLiteral(": the colon's dots")));
                QVERIFY2(pixelsOfColour(shot.image, runs[1].translated(drift), wallPalette(s.look).soft) > 0.6 * 2 * 0.785 * std::pow(0.095 * px, 2), qPrintable(why + QStringLiteral(": the colon's colour")));
                QVERIFY2(shot.layout.clock.box.adjusted(-1, -1, 1, 1).contains(runs[0].united(runs[2]).translated(drift)), qPrintable(why + QStringLiteral(": outside its box")));
                QVERIFY2(painter.lastPx(TextRole::Clock) >= std::floor(design::kClock * 0.98 * shot.layout.unit), qPrintable(why + QStringLiteral(": smaller than the design")));
            }
    }

    /// Without prayer times the sentence stands in their place, in two lines at most, and no time is drawn.
    void theSentenceStandsInThePrayersPlace() {
        WallPainter painter;
        painter.setReportOverflow(true);
        for (const QSize& size : kSizes)
            for (PrayerAvailability why : {PrayerAvailability::UnavailableHere, PrayerAvailability::NoData, PrayerAvailability::ClockUnset}) {
                WallState s = ordinary();
                s.prayers = why;
                s.cells.clear();
                paint(&painter, s, size, 1.5);
                QVERIFY(painter.lastPx(TextRole::Unavailable) >= kMinPx);
                QCOMPARE(painter.lastPx(TextRole::NextTime), -1);
                QVERIFY2(painter.overflows().isEmpty(), qPrintable(painter.overflows().join(QLatin1Char('\n'))));
                painter.clearOverflows();
            }
    }

    /// A long announcement is cut into lines once; every word of it is on one of its pages, and a short one is never cut.
    void everyWordOfAnAnnouncementIsOnAPage() {
        WallPainter painter;
        const QString text = QStringLiteral("يُقام مجلس العزاء بعد صلاة المغرب والعشاء في القاعة الكبيرة من المسجد، والدعوة عامة للرجال والنساء، ويبدأ المجلس بقراءة القرآن الكريم ثم كلمة الخطيب، ويليها العشاء في "
                                            "الساحة الخارجية، ونرجو من الإخوة إيقاف السيارات في المواقف المخصصة خلف المسجد");
        for (const QSize& size : kSizes) {
            WallState s = ordinary();
            s.secondTurn = true;   // the minute of the announcement
            const Shot shot = paint(&painter, s, size, 1.25, text);
            const AnnouncementLines a = painter.announcement(text, shot.layout.bottomLine.box.width(), shot.layout.bottomLine.px * design::kBottom / design::kBottomTwoLines, 2);
            QVERIFY(a.pages() >= 2);
            QCOMPARE(a.lines.join(QLatin1Char(' ')).simplified(), text.simplified());
            QCOMPARE(painter.bottomTexts(), a.lines.mid(0, 2));
            paint(&painter, s, size, 1.25, shortNotice());
            QCOMPARE(painter.bottomTexts(), QStringList{shortNotice()});
        }
    }
};

QTEST_MAIN(TestWallReadable)
#include "test_wall_readable.moc"
