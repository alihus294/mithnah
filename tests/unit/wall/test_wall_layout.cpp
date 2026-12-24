// The approved wall's geometry (ruling 887): the design's own numbers at 1920x1080, and for every window, text size and combination of notices that nothing
// overlaps, nothing leaves the window, the clock keeps its size and every text keeps a size that can be read.
#include <QtTest>

#include <cmath>

#include "shell/floating_menu.h"
#include "wall/wall_layout.h"
#include "wall/wall_looks.h"

using namespace mithnah;
using namespace mithnah::wall;

namespace {

const QSize kSizes[] = {QSize(1920, 1080), QSize(1366, 768), QSize(1360, 768), QSize(1280, 720), QSize(1600, 900), QSize(1280, 1024), QSize(1024, 768), QSize(1440, 900), QSize(2560, 1080), QSize(3840, 2160)};
const double kScales[] = {1.0, 1.25, 1.5};

bool isNear(double a, double b, double tol = 1.0) { return std::abs(a - b) <= tol; }

QString nameOf(const LayoutInput& in) {
    return QStringLiteral("%1x%2 scale %3 next %4 notices %5%6 today %7 announcement %8")
        .arg(in.size.width()).arg(in.size.height()).arg(in.textScale).arg(in.next).arg(int(in.timeWarning)).arg(int(in.notice))
        .arg(int(in.eventToday)).arg(in.announcement ? in.announcementLines : 0);
}

/// Every input the wall can have at the sizes above.
template <class Check>
void everyWall(Check check) {
    for (const QSize& size : kSizes)
        for (double scale : kScales)
            for (int next = -1; next < 5; ++next)
                for (int bits = 0; bits < 32; bits += (bits & 3) == 3 ? 5 : 1)
                    for (int lines = 0; lines < 3; ++lines) {
                        LayoutInput in;
                        in.size = size;
                        in.textScale = scale;
                        in.next = next;
                        in.timeWarning = bits & 1;
                        in.notice = bits & 2;
                        in.cells = 5;
                        in.eventToday = bits & 8;
                        in.hasLogo = bits & 16;
                        in.logoAspect = next == 0 ? 3.0 : 1.0;
                        in.announcement = lines > 0;
                        in.announcementLines = lines > 1 ? 2 : 1;
                        check(in, computeLayout(in));
                    }
}

}  // namespace

class TestWallLayout : public QObject {
    Q_OBJECT
private slots:
    /// The approved pages' own numbers.
    void theDesignAt1080() {
        LayoutInput in;
        in.size = QSize(1920, 1080);
        in.next = 2;
        const WallLayout L = computeLayout(in);
        QVERIFY(isNear(L.channel, 500));
        QVERIFY(isNear(L.content, 1.0, 0.0001));
        QVERIFY(isNear(L.clock.px, 350));
        QVERIFY(isNear(L.clock.box.center().x(), 830, 3));
        QVERIFY(isNear(L.clock.base, 339.1));
        QVERIFY(isNear(L.mosque.px, 72));
        QVERIFY(isNear(L.mosque.box.right(), 1824));
        QVERIFY(isNear(L.mosque.base, 107.7));
        QVERIFY(isNear(L.date.base, 277.7));
        QVERIFY(isNear(L.gregorian.base, 365.7));
        QCOMPARE(L.cells.size(), 5);
        QVERIFY(isNear(L.cells[2].box.width(), 610));
        QVERIFY(isNear(L.cells[4].box.width(), 320));
        QVERIFY(isNear(L.cells[4].box.left(), 72));
        QVERIFY(isNear(L.cells[0].box.right(), 1848));
        QVERIFY(isNear(L.cells[0].box.width(), L.cells[1].box.width(), 0.01));
        QVERIFY(isNear(L.cells[0].name.base, 652.8));
        QVERIFY(isNear(L.cells[0].time.base, 775.6));
        QVERIFY(isNear(L.cells[2].name.base, 613.1));
        QVERIFY(isNear(L.cells[2].time.base, 756.3));
        QVERIFY(isNear(L.remaining.base, 864.1));
        QVERIFY(isNear(L.bottomLine.base, 1008.7));
        QVERIFY(isNear(L.bottomLarge.base, 1004.7));
        QVERIFY(isNear(L.bottomLine.box.right(), 1824));
    }

    /// Midnight takes the wide column when it is the next one, and without a next prayer no column is wide.
    void theColumnsFollowTheNextPrayer() {
        LayoutInput in;
        in.size = QSize(1920, 1080);
        in.next = 4;
        WallLayout L = computeLayout(in);
        QVERIFY(isNear(L.cells[4].box.width(), 610));
        QVERIFY(isNear(L.cells[0].box.width(), (1776 - 610) / 4.0));
        QVERIFY(!L.remaining.isEmpty());
        in.next = -1;
        L = computeLayout(in);
        QVERIFY(L.remaining.isEmpty());
        for (const WallLayout::Cell& c : L.cells) QVERIFY(!c.next && c.box.width() < 400);
    }

    void nothingOverlapsOrLeavesTheWindow() {
        QString bad;
        everyWall([&](const LayoutInput& in, const WallLayout& L) {
            if (!bad.isEmpty()) return;
            const QRectF window = QRectF(QPointF(0, 0), QSizeF(in.size)).adjusted(-0.5, -0.5, 0.5, 0.5);
            const QVector<QRectF> z = L.zones();
            for (int i = 0; i < z.size(); ++i) {
                if (!window.contains(z[i])) bad = nameOf(in) + QStringLiteral(": zone %1 leaves the window").arg(i);
                for (int j = i + 1; j < z.size(); ++j) {
                    const QRectF both = z[i].intersected(z[j]);
                    if (both.width() > 1 && both.height() > 1) bad = nameOf(in) + QStringLiteral(": zones %1 and %2 overlap by %3 x %4").arg(i).arg(j).arg(both.width()).arg(both.height());
                }
            }
            for (const WallLayout::Cell& c : L.cells) {
                const QRectF row = L.prayerRow.adjusted(-1, -1, 1, 1);
                if (!row.contains(c.name.box) || !row.contains(c.time.box) || (c.next && !row.contains(L.remaining.box))) bad = nameOf(in) + QStringLiteral(": a cell leaves the prayers' zone");
                if (c.name.box.bottom() > c.time.box.top() + 0.5) bad = nameOf(in) + QStringLiteral(": a name's box meets its time's");
            }
        });
        QVERIFY2(bad.isEmpty(), qPrintable(bad));
    }

    /// The star of the plate and the channel stay clear of the texts.
    void thePlateStaysClear() {
        QString bad;
        everyWall([&](const LayoutInput& in, const WallLayout& L) {
            const double scale = std::max(in.size.width() / 1920.0, in.size.height() / 1080.0);
            if (in.size.width() <= in.size.height() * 16 / 9 + 2 && L.clock.box.left() < 285 * scale) bad = nameOf(in) + QStringLiteral(": the clock's box is on the star");
            if (L.clock.box.bottom() > L.channel - 10 * L.unit || L.gregorian.box.bottom() > L.channel - 10 * L.unit) bad = nameOf(in) + QStringLiteral(": a text is on the channel");
            if (L.prayerRow.top() < L.channel + 10 * L.unit) bad = nameOf(in) + QStringLiteral(": the prayers are on the channel");
        });
        QVERIFY2(bad.isEmpty(), qPrintable(bad));
    }

    /// Rule R1 and the readable floor: the clock is never the one to yield, and with every notice at once the smallest text is 20 px on a 720p wall.
    void nothingBecomesTooSmall() {
        QString bad;
        double least = 1e9;
        everyWall([&](const LayoutInput& in, const WallLayout& L) {
            if (L.clock.px < 349 * L.unit || L.clock.px < kClockMinDesignPx * L.unit) bad = nameOf(in) + QStringLiteral(": the clock yielded");
            const double floorPx = 38 * L.unit;
            for (const Slot& s : {L.timeWarning, L.notice})
                if (!s.isEmpty() && s.px < 39.9 * L.unit) bad = nameOf(in) + QStringLiteral(": a notice of %1 px").arg(s.px);
            // At the default text size the times keep nine tenths of their approved size. One case takes more: the time's warning (817: never pushed out), another
            // notice and what stays on the bottom line (887), all at once; then three quarters.
            const bool all = in.timeWarning && in.notice && (in.eventToday || in.announcement);
            if (in.textScale == 1.25 && in.prayersAvailable && L.content < (all ? 0.75 : 0.90)) bad = nameOf(in) + QStringLiteral(": the prayers at %1 of their size").arg(L.content);
            for (const Slot& s : {L.timeWarning, L.notice, L.date, L.gregorian, L.bottomLine})
                if (!s.isEmpty() && s.px < floorPx) bad = nameOf(in) + QStringLiteral(": a text of %1 px").arg(s.px);
            for (const WallLayout::Cell& c : L.cells) {
                least = std::min(least, c.name.px / L.unit);
                if (c.name.px < floorPx || c.time.px <= c.name.px) bad = nameOf(in) + QStringLiteral(": a cell's name of %1 px").arg(c.name.px);
            }
        });
        qInfo("smallest name of a prayer: %.1f design px", least);
        QVERIFY2(bad.isEmpty(), qPrintable(bad));
    }

    /// Every notice that is due has its row, in the order of ruling 834, and so has what stays on the bottom line.
    void theNoticesAreAllThereAndInOrder() {
        QString bad;
        everyWall([&](const LayoutInput& in, const WallLayout& L) {
            if (L.timeWarning.isEmpty() == in.timeWarning || L.notice.isEmpty() == in.notice) bad = nameOf(in) + QStringLiteral(": a notice has no row");
            double y = 0;
            for (const Slot& s : {L.timeWarning, L.notice, L.bottomUpper, L.bottomLine}) {
                if (s.isEmpty()) continue;
                if (s.base <= y) bad = nameOf(in) + QStringLiteral(": the order of the lines");
                y = s.base;
            }
            const bool stays = in.eventToday || in.announcement;
            if (stays && L.bottomLine.isEmpty()) bad = nameOf(in) + QStringLiteral(": what must stay has no line");
            if (in.announcement == L.bottomClose.isEmpty()) bad = nameOf(in) + QStringLiteral(": the close mark");
        });
        QVERIFY2(bad.isEmpty(), qPrintable(bad));
    }

    /// The menu's rectangle has one source, the shell's.
    void theMenuIsTheShells() {
        LayoutInput in;
        in.size = QSize(1366, 768);
        QCOMPARE(computeLayout(in).menu, QRectF(shell::menuPillRect(in.size)));
    }

    /// Without prayer times the sentence has the whole zone.
    void theSentenceTakesThePrayersPlace() {
        LayoutInput in;
        in.size = QSize(1280, 720);
        in.prayersAvailable = false;
        in.timeWarning = in.notice = in.eventToday = true;
        in.textScale = 1.5;
        const WallLayout L = computeLayout(in);
        QVERIFY(L.cells.isEmpty() && L.remaining.isEmpty());
        QVERIFY(L.unavailable.height() > 2.2 * L.unavailablePx / 1.2);
        QVERIFY(L.prayerRow.contains(L.unavailable));
    }
};

QTEST_APPLESS_MAIN(TestWallLayout)
#include "test_wall_layout.moc"
