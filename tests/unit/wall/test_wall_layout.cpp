// The approved wall's geometry (ruling 887): the design's own numbers at 1920x1080, and for every window and text size, with and without a warning, that nothing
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

/// Days of Al-Ahsa in the 12-hour clock: the approved picture's, midsummer's whose digits are the widest of the year, and midwinter's.
const QStringList kDays[] = {{QStringLiteral("٤:٣٥"), QStringLiteral("٥:٥١"), QStringLiteral("١١:٥١"), QStringLiteral("٦:٠٤"), QStringLiteral("١١:١٩")},
                             {QStringLiteral("٣:٣٢"), QStringLiteral("٤:٤٩"), QStringLiteral("١١:٣٦"), QStringLiteral("٦:٣٧"), QStringLiteral("١٠:٥٧")},
                             {QStringLiteral("٥:١٥"), QStringLiteral("٦:٢٧"), QStringLiteral("١١:٤٥"), QStringLiteral("٥:١٨"), QStringLiteral("١١:٠٩")}};

QVector<double> widths(const QStringList& times) {
    QVector<double> out;
    for (const QString& t : times) out << timeEm(t);
    return out;
}

bool isNear(double a, double b, double tol = 1.0) { return std::abs(a - b) <= tol; }

QString nameOf(const LayoutInput& in) {
    return QStringLiteral("%1x%2 scale %3 next %4 notice %5 announcement %6")
        .arg(in.size.width()).arg(in.size.height()).arg(in.textScale).arg(in.next).arg(int(in.notice))
        .arg(in.announcement ? in.announcementLines : 0);
}

/// Every input the wall can have at the sizes above.
template <class Check>
void everyWall(Check check) {
    for (const QSize& size : kSizes)
        for (double scale : kScales)
            for (int next = -1; next < 5; ++next)
                for (int bits = 0; bits < 4; ++bits)
                    for (int lines = 0; lines < 3; ++lines) {
                        LayoutInput in;
                        in.size = size;
                        in.textScale = scale;
                        in.next = next;
                        in.notice = bits & 1;
                        in.cells = 5;
                        in.hasLogo = bits & 2;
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
        in.timeEms = widths(kDays[0]);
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
        for (int i = 0; i < 5; ++i) {
            QVERIFY(isNear(L.cells[i].time.px, i == 2 ? 192 : 136));
            QVERIFY(isNear(L.cells[i].name.px, i == 2 ? 88 : 72));
            QVERIFY(isNear(L.cells[i].time.base, 779, 0.1));                 // one baseline for the five times
            QVERIFY(isNear(L.cells[i].name.base, i == 2 ? 617 : 635, 0.1));
        }
        QVERIFY(isNear(L.remaining.px, 74));
        QVERIFY(isNear(L.remaining.base, 869, 0.1));
        QVERIFY(isNear(L.cells[2].box.center().x(), 1005, 3));                // the next one stands about the middle, as in the approved picture
        QVERIFY(isNear(L.bottomLine.base, 1008.7));
        QVERIFY(isNear(L.bottomLarge.base, 1004.7));
        QVERIFY(isNear(L.bottomLine.box.right(), 1824));
    }

    /// Whichever prayer is next, it has the large time and what remains under it; without a next prayer the five are one size.
    void theNextPrayerIsTheLargeOne() {
        LayoutInput in;
        in.size = QSize(1920, 1080);
        in.timeEms = widths(kDays[0]);
        for (int next = 0; next < 5; ++next) {
            in.next = next;
            const WallLayout L = computeLayout(in);
            QVERIFY(!L.remaining.isEmpty());
            QVERIFY(isNear(L.remaining.box.center().x(), L.cells[next].time.box.center().x(), 0.01));
            for (int i = 0; i < 5; ++i) QCOMPARE(L.cells[i].next, i == next);
        }
        in.next = -1;
        const WallLayout L = computeLayout(in);
        QVERIFY(L.remaining.isEmpty());
        for (const WallLayout::Cell& c : L.cells) QVERIFY(!c.next && isNear(c.time.px, 136, 0.01));
    }

    /// Ruling 896: neighbouring times stand at least 0.35 of the waiting size apart and neighbouring names 24 px, at every size and text size.
    void theTimesAndNamesNeverCrowd() {
        QString bad;
        everyWall([&](const LayoutInput& wall, const WallLayout&) {
            LayoutInput in = wall;
            for (const auto& day : kDays) {
                in.timeEms = widths(day);
                const WallLayout L = computeLayout(in);
                for (int i = 0; i < 4; ++i) {
                    const auto edge = [&](int at, bool name, int side) {
                        const Slot& s = name ? L.cells[at].name : L.cells[at].time;
                        return s.box.center().x() + side * s.px * (name ? nameEm(at) : in.timeEms[at]) / 2;
                    };
                    const double times = edge(i, false, -1) - edge(i + 1, false, 1), names = edge(i, true, -1) - edge(i + 1, true, 1);
                    const double waiting = L.cells[in.next == 0 ? 1 : 0].time.px;
                    if (times < 0.35 * waiting - 0.01) bad = nameOf(in) + QStringLiteral(": times %1 and the next are %2 apart, waiting %3").arg(i).arg(times).arg(waiting);
                    if (names < 24 * L.unit - 0.01) bad = nameOf(in) + QStringLiteral(": names %1 and the next are %2 apart").arg(i).arg(names);
                }
            }
        });
        QVERIFY2(bad.isEmpty(), qPrintable(bad));
    }

    /// Ruling 896: the largest text size is larger where it matters. Every time, waiting and next, is at least 1.15 of its size at "large"
    /// with the 12-hour clock. More hours of two digits leave less room: at least 1.08 with the 24-hour clock.
    void xLargeEnlargesTheTimes() {
        for (const QSize& size : kSizes)
            for (const auto& day : kDays)
                for (int next = -1; next < 5; ++next) {
                    LayoutInput in;
                    in.size = size;
                    in.next = next;
                    in.timeEms = widths(day);
                    const double large24Scale = in.textScale;
                    const WallLayout large = computeLayout(in);
                    in.textScale = 1.5;
                    const WallLayout most = computeLayout(in);
                    QCOMPARE(large.content, 1.0);
                    for (int i = 0; i < 5; ++i)
                        QVERIFY2(most.cells[i].time.px >= 1.15 * large.cells[i].time.px,
                                 qPrintable(nameOf(in) + QStringLiteral(": time %1 is %2 against %3").arg(i).arg(most.cells[i].time.px).arg(large.cells[i].time.px)));
                    in.timeEms = widths(QStringList{QStringLiteral("٤:٢٨"), QStringLiteral("٥:٤٦"), QStringLiteral("١١:٤٤"), QStringLiteral("١٨:٣٨"), QStringLiteral("٢٣:٠٦")});
                    const WallLayout most24 = computeLayout(in);
                    in.textScale = large24Scale;
                    const WallLayout large24 = computeLayout(in);
                    for (int i = 0; i < 5; ++i)
                        QVERIFY2(most24.cells[i].time.px >= 1.08 * large24.cells[i].time.px,
                                 qPrintable(nameOf(in) + QStringLiteral(": 24-hour time %1 is %2 against %3").arg(i).arg(most24.cells[i].time.px).arg(large24.cells[i].time.px)));
                }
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
            // the painted water is as large as the plate, which a window taller than 16:9 scales more than the texts
            const double clear = 14 * scale - 2 * L.unit - 0.01;
            if (L.prayerRow.top() < L.channel + clear || (!L.notice.isEmpty() && L.notice.box.top() < L.channel + clear)) bad = nameOf(in) + QStringLiteral(": a text is on the water");
        });
        QVERIFY2(bad.isEmpty(), qPrintable(bad));
    }

    /// Rule R1 and the readable floor: the clock is never the one to yield, and beside a warning the smallest text is 20 px on a 720p wall.
    void nothingBecomesTooSmall() {
        QString bad;
        double least = 1e9;
        everyWall([&](const LayoutInput& in, const WallLayout& L) {
            if (L.clock.px < 349 * L.unit || L.clock.px < kClockMinDesignPx * L.unit) bad = nameOf(in) + QStringLiteral(": the clock yielded");
            const double floorPx = 38 * L.unit;
            if (!L.notice.isEmpty() && !isNear(L.notice.px, 64 * L.unit, 0.01)) bad = nameOf(in) + QStringLiteral(": a warning of %1 px").arg(L.notice.px);
            // at the default text size the times keep nine tenths of their size, whatever else is on the wall
            if (in.textScale == 1.25 && in.prayersAvailable && L.content < 0.90) bad = nameOf(in) + QStringLiteral(": the prayers at %1 of their size").arg(L.content);
            for (const Slot& s : {L.date, L.gregorian, L.bottomLine})
                if (!s.isEmpty() && s.px < floorPx) bad = nameOf(in) + QStringLiteral(": a text of %1 px").arg(s.px);
            for (const WallLayout::Cell& c : L.cells) {
                least = std::min(least, c.name.px / L.unit);
                if (c.name.px < floorPx || c.time.px <= c.name.px) bad = nameOf(in) + QStringLiteral(": a cell's name of %1 px").arg(c.name.px);
            }
        });
        qInfo("smallest name of a prayer: %.1f design px", least);
        QVERIFY2(bad.isEmpty(), qPrintable(bad));
    }

    /// The one warning row stands right under the channel, above the prayers (ruling 896); it never takes the bottom line (ruling 893).
    void theWarningStandsUnderTheChannel() {
        QString bad;
        everyWall([&](const LayoutInput& in, const WallLayout& L) {
            if (L.notice.isEmpty() == in.notice) bad = nameOf(in) + QStringLiteral(": the warning's row");
            if (in.notice && (L.notice.box.top() < L.channel + 10 * L.unit || L.notice.box.bottom() > L.prayerRow.top() + 0.01)) bad = nameOf(in) + QStringLiteral(": the warning's place");
            if (L.bottomLine.isEmpty()) bad = nameOf(in) + QStringLiteral(": the bottom line is gone");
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
        in.notice = true;
        in.textScale = 1.5;
        const WallLayout L = computeLayout(in);
        QVERIFY(L.cells.isEmpty() && L.remaining.isEmpty());
        QVERIFY(L.unavailable.height() > 2.2 * L.unavailablePx / 1.2);
        QVERIFY(L.prayerRow.contains(L.unavailable));
    }
};

QTEST_APPLESS_MAIN(TestWallLayout)
#include "test_wall_layout.moc"
