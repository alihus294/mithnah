// The layout is a pure function of (size, text scale, which rows exist). Every text-bearing zone stays inside the window and the inner
// frame, no two overlap, five prayer cells at every width (B11), the banner pushes the content down, the logo keeps clear.
#include <QtTest>

#include "wall/wall_layout.h"

using namespace mithnah;
using namespace mithnah::wall;

namespace {

struct Case {
    QSize size;
    double scale;
    bool banner, logo, location, defaultWarn, timeWarn, event, available, next;
};

QVector<Case> cases() {
    QVector<Case> out;
    const QSize sizes[] = {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080), QSize(1024, 768), QSize(2560, 1440), QSize(1440, 900), QSize(1439, 810)};
    for (const QSize& sz : sizes)
        for (double sc : {1.0, 1.25, 1.5})
            for (int mask = 0; mask < 64; ++mask)   // banner, logo, defaultWarn, timeWarn, event, location (always together with available/next)
                out.push_back({sz, sc, bool(mask & 1), bool(mask & 2), bool(mask & 32), bool(mask & 4), bool(mask & 8), bool(mask & 16), true, true});
    for (const QSize& sz : sizes) {   // no prayer times
        out.push_back({sz, 1.25, false, false, true, false, false, true, false, false});
        out.push_back({sz, 1.5, true, true, true, true, true, true, false, false});
        out.push_back({sz, 1.25, false, false, true, false, false, true, true, false});   // available but nothing left (tomorrow unknown)
    }
    return out;
}

LayoutInput inputOf(const Case& c) {
    LayoutInput in;
    in.size = c.size;
    in.textScale = c.scale;
    in.bannerVisible = c.banner;
    in.hasLogo = c.logo;
    in.hasLocation = c.location;
    in.defaultLocationWarning = c.defaultWarn;
    in.timeWarning = c.timeWarn;
    in.hasEvent = c.event;
    in.prayersAvailable = c.available;
    in.hasNext = c.next;
    return in;
}

QString describe(const Case& c) {
    return QStringLiteral("%1x%2 scale=%3 banner=%4 logo=%5 loc=%6 dw=%7 tw=%8 ev=%9 avail=%10 next=%11")
        .arg(c.size.width()).arg(c.size.height()).arg(c.scale).arg(c.banner).arg(c.logo).arg(c.location).arg(c.defaultWarn).arg(c.timeWarn)
        .arg(c.event).arg(c.available).arg(c.next);
}

}  // namespace

class TestWallLayout : public QObject {
    Q_OBJECT
private slots:
    void zonesStayInsideAndNeverOverlap() {
        int checked = 0;
        for (const Case& c : cases()) {
            const WallLayout L = computeLayout(inputOf(c));
            const QString why = describe(c);
            const QRectF window(QPointF(0, 0), QSizeF(c.size));
            const QVector<QRectF> zones = L.zones();
            for (int i = 0; i < zones.size(); ++i) {
                QVERIFY2(window.contains(zones[i]), qPrintable(why + QStringLiteral(" zone %1 outside the window").arg(i)));
                QVERIFY2(L.frameInner.contains(zones[i].adjusted(0.5, 0.5, -0.5, -0.5)), qPrintable(why + QStringLiteral(" zone %1 outside the frame").arg(i)));
                for (int j = i + 1; j < zones.size(); ++j)
                    QVERIFY2(!zones[i].adjusted(0.01, 0.01, -0.01, -0.01).intersects(zones[j]),
                             qPrintable(why + QStringLiteral(" zones %1 and %2 overlap: %3 / %4").arg(i).arg(j).arg(zones[i].y()).arg(zones[j].y())));
            }
            ++checked;
        }
        QVERIFY(checked > 1000);
    }

    /// The restore warning is a row of its own: above the default-location and clock warnings, below the location line, and with every
    /// row present at once nothing overlaps or leaves the frame (ruling 84).
    void theRestoreWarningIsTheTopmostWarningRow() {
        int checked = 0;
        for (const QSize sz : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (double scale : {1.0, 1.25, 1.5})
                for (int banner = 0; banner < 2; ++banner)
                    for (int logo = 0; logo < 2; ++logo) {
                        LayoutInput in;
                        in.size = sz;
                        in.textScale = scale;
                        in.bannerVisible = banner;
                        in.hasLogo = logo;
                        in.restoreWarning = true;
                        in.defaultLocationWarning = true;
                        in.timeWarning = true;
                        const WallLayout L = computeLayout(in);
                        const QString why = QStringLiteral("%1x%2 scale %3 banner %4 logo %5").arg(sz.width()).arg(sz.height()).arg(scale).arg(banner).arg(logo);
                        QVERIFY2(!L.restoreWarning.isEmpty() && !L.defaultWarning.isEmpty() && !L.timeWarning.isEmpty(), qPrintable(why));
                        QVERIFY2(L.location.bottom() <= L.restoreWarning.top() + 0.01, qPrintable(why));
                        QVERIFY2(L.restoreWarning.bottom() <= L.defaultWarning.top() + 0.01, qPrintable(why));
                        QVERIFY2(L.defaultWarning.bottom() <= L.timeWarning.top() + 0.01, qPrintable(why));
                        QVERIFY2(L.timeWarning.bottom() <= L.dates.top() + 0.01, qPrintable(why));
                        const QVector<QRectF> zones = L.zones();
                        for (int i = 0; i < zones.size(); ++i) {
                            QVERIFY2(L.frameInner.contains(zones[i].adjusted(0.5, 0.5, -0.5, -0.5)), qPrintable(why + QStringLiteral(" zone %1 outside").arg(i)));
                            for (int j = i + 1; j < zones.size(); ++j)
                                QVERIFY2(!zones[i].adjusted(0.01, 0.01, -0.01, -0.01).intersects(zones[j]), qPrintable(why + QStringLiteral(" zones %1 and %2 overlap").arg(i).arg(j)));
                        }
                        in.restoreWarning = false;   // without the input there is no row and nothing moves for the others
                        QVERIFY2(computeLayout(in).restoreWarning.isEmpty(), qPrintable(why));
                        ++checked;
                    }
        QCOMPARE(checked, 36);
    }

    /// D8: the note of the last update is no row of its own. It takes the place of the restore warning's row, byte for byte (the same rectangle), also
    /// when both are due; without either there is no row and nothing moves. With every other row present nothing overlaps or leaves the frame.
    void theLastUpdateNoteTakesTheRowOfTheRestoreWarning() {
        int checked = 0;
        for (const QSize sz : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (double scale : {1.0, 1.25, 1.5})
                for (int banner = 0; banner < 2; ++banner)
                    for (int logo = 0; logo < 2; ++logo)
                        for (int others = 0; others < 4; ++others) {
                            LayoutInput base;
                            base.size = sz;
                            base.textScale = scale;
                            base.bannerVisible = banner;
                            base.hasLogo = logo;
                            base.defaultLocationWarning = others & 1;
                            base.timeWarning = others & 2;
                            const QString why = QStringLiteral("%1x%2 scale %3 banner %4 logo %5 others %6").arg(sz.width()).arg(sz.height()).arg(scale).arg(banner).arg(logo).arg(others);
                            const WallLayout without = computeLayout(base);
                            QVERIFY2(without.restoreWarning.isEmpty(), qPrintable(why));
                            LayoutInput restore = base, update = base, both = base;
                            restore.restoreWarning = true;
                            update.updateNotice = true;
                            both.restoreWarning = both.updateNotice = true;
                            const WallLayout r = computeLayout(restore), u = computeLayout(update), b = computeLayout(both);
                            QVERIFY2(!u.restoreWarning.isEmpty(), qPrintable(why));
                            QVERIFY2(u.restoreWarning == r.restoreWarning, qPrintable(why));   // the same row, not a taller one
                            QVERIFY2(b.restoreWarning == r.restoreWarning && b.clock == r.clock && b.dates == r.dates, qPrintable(why));   // both due: still one row
                            QVERIFY2(u.location.bottom() <= u.restoreWarning.top() + 0.01 && u.restoreWarning.bottom() <= u.dates.top() + 0.01, qPrintable(why));
                            if (base.defaultLocationWarning) QVERIFY2(u.restoreWarning.bottom() <= u.defaultWarning.top() + 0.01, qPrintable(why));
                            if (base.timeWarning) QVERIFY2(u.restoreWarning.bottom() <= u.timeWarning.top() + 0.01, qPrintable(why));
                            const QVector<QRectF> zones = u.zones();
                            for (int i = 0; i < zones.size(); ++i) {
                                QVERIFY2(u.frameInner.contains(zones[i].adjusted(0.5, 0.5, -0.5, -0.5)), qPrintable(why + QStringLiteral(" zone %1 outside").arg(i)));
                                for (int j = i + 1; j < zones.size(); ++j)
                                    QVERIFY2(!zones[i].adjusted(0.01, 0.01, -0.01, -0.01).intersects(zones[j]), qPrintable(why + QStringLiteral(" zones %1 and %2 overlap").arg(i).arg(j)));
                            }
                            ++checked;
                        }
        QCOMPARE(checked, 144);
    }

    /// UX-B6 (ruling 817): the unreadable security file is no row of its own either: the same rectangle as the restore warning's, with and without every other
    /// row (the time row included: both are drawn then, and nothing overlaps or leaves the frame).
    void theSecurityFileRowTakesTheRowOfTheRestoreWarning() {
        int checked = 0;
        for (const QSize sz : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (double scale : {1.0, 1.25, 1.5})
                for (int banner = 0; banner < 2; ++banner)
                    for (int logo = 0; logo < 2; ++logo)
                        for (int others = 0; others < 4; ++others) {
                            LayoutInput base;
                            base.size = sz;
                            base.textScale = scale;
                            base.bannerVisible = banner;
                            base.hasLogo = logo;
                            base.defaultLocationWarning = others & 1;
                            base.timeWarning = others & 2;
                            const QString why = QStringLiteral("%1x%2 scale %3 banner %4 logo %5 others %6").arg(sz.width()).arg(sz.height()).arg(scale).arg(banner).arg(logo).arg(others);
                            QVERIFY2(computeLayout(base).restoreWarning.isEmpty(), qPrintable(why));
                            LayoutInput restore = base, security = base, all = base;
                            restore.restoreWarning = true;
                            security.securityFile = true;
                            all.restoreWarning = all.securityFile = all.updateNotice = true;
                            const WallLayout r = computeLayout(restore), s = computeLayout(security), a = computeLayout(all);
                            QVERIFY2(!s.restoreWarning.isEmpty() && s.restoreWarning == r.restoreWarning, qPrintable(why));
                            QVERIFY2(a.restoreWarning == r.restoreWarning && a.clock == r.clock && a.dates == r.dates, qPrintable(why));   // three due: still one row
                            if (base.timeWarning) QVERIFY2(!s.timeWarning.isEmpty() && s.restoreWarning.bottom() <= s.timeWarning.top() + 0.01, qPrintable(why));
                            const QVector<QRectF> zones = s.zones();
                            for (int i = 0; i < zones.size(); ++i) {
                                QVERIFY2(s.frameInner.contains(zones[i].adjusted(0.5, 0.5, -0.5, -0.5)), qPrintable(why + QStringLiteral(" zone %1 outside").arg(i)));
                                for (int j = i + 1; j < zones.size(); ++j)
                                    QVERIFY2(!zones[i].adjusted(0.01, 0.01, -0.01, -0.01).intersects(zones[j]), qPrintable(why + QStringLiteral(" zones %1 and %2 overlap").arg(i).arg(j)));
                            }
                            ++checked;
                        }
        QCOMPARE(checked, 144);
    }

    /// The clock keeps its room: the text size is honoured only as far as the clock zone allows (WallLayout::textScale is what was used).
    void theClockKeepsItsRoomWhateverTheTextSize() {
        int reduced = 0;
        for (const Case& c : cases()) {
            if (!c.available || !c.next) continue;
            const WallLayout L = computeLayout(inputOf(c));
            const double clockMin = kClockMinDesignPx * L.unit;
            QVERIFY2(L.textScale <= c.scale + 1e-9, qPrintable(describe(c)));
            QVERIFY2(L.clock.height() >= clockMin - 0.01 || L.textScale <= kLowestTextScale + 1e-9,
                     qPrintable(describe(c) + QStringLiteral(" clock=%1 min=%2 scale=%3").arg(L.clock.height()).arg(clockMin).arg(L.textScale)));
            if (L.textScale < c.scale - 1e-9) ++reduced;
        }
        QVERIFY(reduced > 0);   // the crowded cases really are reduced, the plain ones are not
        for (const QSize sz : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
            LayoutInput plain;
            plain.size = sz;
            plain.hasEvent = false;
            plain.textScale = 1.0;
            QCOMPARE(computeLayout(plain).textScale, 1.0);   // "normal" on a plain wall is used as asked
            plain.textScale = 1.25;
            QCOMPARE(computeLayout(plain).textScale, 1.25);   // nothing else on the wall: the default size is used as asked
            plain.hasEvent = true;
            QVERIFY2(computeLayout(plain).textScale >= 1.09, "with the event strip the default size loses little");   // 1.096 at 720p: the readable floor of the location line costs 0.013
        }
        LayoutInput crowded;
        crowded.size = QSize(1280, 720);
        crowded.textScale = 1.5;
        crowded.hasLogo = true;
        crowded.bannerVisible = true;
        crowded.defaultLocationWarning = true;
        crowded.timeWarning = true;
        const WallLayout C = computeLayout(crowded);
        QVERIFY(C.textScale < 1.5 && C.textScale >= kLowestTextScale);
    }

    /// Reported for the record (the numbers behind the "plain wall keeps its text size" rule), and pinned so a layout change that makes
    /// the three text sizes collapse into one is noticed: with the event strip (always there in practice) the sizes may be reduced, but
    /// "normal" must stay below "large" and "large" at or below "x-large"'s effective value.
    void reportEffectiveScales() {
        for (const QSize sz : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (bool ev : {false, true}) {
                double eff[3];
                int i = 0;
                for (double req : {1.0, 1.25, 1.5}) {
                    LayoutInput in;
                    in.size = sz;
                    in.textScale = req;
                    in.hasEvent = ev;
                    const WallLayout L = computeLayout(in);
                    eff[i++] = L.textScale;
                    qInfo("%dx%d event=%d requested %.2f effective %.3f clock %.0f px", sz.width(), sz.height(), ev, req, L.textScale, L.clock.height());
                }
                QVERIFY(eff[0] <= eff[1] + 1e-3 && eff[1] <= eff[2] + 1e-3);   // the bisection lands on slightly different grid points per request (about 1e-4)
                QVERIFY2(eff[0] < eff[1], "normal and large must differ");
            }
    }

    /// B11: five prayer cells at every width, none dropped. The three sizes the wall meets on small panels, plus both sides of the old
    /// 1440 px breakpoint and a 4K. Every cell lies inside its row and inside the frame, the zones (including the row) do not overlap, at
    /// all three text sizes.
    void fiveCellsAtEveryWidth() {
        const QSize sizes[] = {QSize(1366, 768), QSize(1280, 720), QSize(1024, 768), QSize(1439, 810), QSize(1440, 900), QSize(1920, 1080), QSize(2560, 1440)};
        for (const QSize& sz : sizes)
            for (double scale : {1.0, 1.25, 1.5}) {
                LayoutInput in;
                in.size = sz;
                in.textScale = scale;
                const WallLayout L = computeLayout(in);
                const QString why = QStringLiteral("%1x%2 scale %3").arg(sz.width()).arg(sz.height()).arg(scale);
                QCOMPARE(L.cellCount, 5);
                QCOMPARE(L.cells.size(), 5);
                QVERIFY2(!L.prayerRow.isEmpty(), qPrintable(why));
                for (int i = 0; i < L.cells.size(); ++i) {
                    const QRectF c = L.cells[i];
                    QVERIFY2(c.width() > 0 && c.height() > 0, qPrintable(why + QStringLiteral(" cell %1 empty").arg(i)));
                    QVERIFY2(L.prayerRow.adjusted(-0.01, -0.01, 0.01, 0.01).contains(c), qPrintable(why + QStringLiteral(" cell %1 outside its row").arg(i)));
                    QVERIFY2(L.frameInner.contains(c.adjusted(0.5, 0.5, -0.5, -0.5)), qPrintable(why + QStringLiteral(" cell %1 outside the frame").arg(i)));
                    if (i + 1 < L.cells.size()) QVERIFY2(L.cells[i + 1].right() < c.left(), qPrintable(why + QStringLiteral(" cells %1 and %2 touch or overlap").arg(i).arg(i + 1)));
                }
                const QVector<QRectF> zones = L.zones();
                const QRectF window(QPointF(0, 0), QSizeF(sz));
                for (int i = 0; i < zones.size(); ++i) {
                    QVERIFY2(window.contains(zones[i]), qPrintable(why + QStringLiteral(" zone %1 outside the window").arg(i)));
                    QVERIFY2(L.frameInner.contains(zones[i].adjusted(0.5, 0.5, -0.5, -0.5)), qPrintable(why + QStringLiteral(" zone %1 outside the frame").arg(i)));
                    for (int j = i + 1; j < zones.size(); ++j)
                        QVERIFY2(!zones[i].adjusted(0.01, 0.01, -0.01, -0.01).intersects(zones[j]), qPrintable(why + QStringLiteral(" zones %1 and %2 overlap").arg(i).arg(j)));
                }
            }
        LayoutInput none;
        none.size = QSize(1920, 1080);
        none.prayersAvailable = false;
        none.hasNext = false;
        const WallLayout L = computeLayout(none);
        QCOMPARE(L.cellCount, 0);
        QVERIFY(L.prayerRow.isEmpty());
        QVERIFY(!L.unavailable.isEmpty());
    }

    void cellsTileTheRow() {
        LayoutInput in;
        in.size = QSize(1920, 1080);
        const WallLayout L = computeLayout(in);
        // cell 0 is the rightmost (Arabic reads from the right), the last cell the leftmost
        for (int i = 0; i + 1 < L.cells.size(); ++i) QVERIFY(L.cells[i + 1].right() < L.cells[i].left());
        QVERIFY(std::abs(L.cells.last().left() - L.prayerRow.left()) < 0.01);
        QVERIFY(std::abs(L.cells.first().right() - L.prayerRow.right()) < 0.01);
        for (const QRectF& c : L.cells) QCOMPARE(c.height(), L.prayerRow.height());
    }

    void thePrayerCellsReadFromTheRight() {
        for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1440, 900), QSize(1920, 1080)}) {
            LayoutInput in;
            in.size = size;
            const WallLayout L = computeLayout(in);
            QCOMPARE(L.cellCount, 5);
            QCOMPARE(L.cells.size(), L.cellCount);
            for (int i = 0; i + 1 < L.cells.size(); ++i) {
                QVERIFY2(L.cells[i].center().x() > L.cells[i + 1].center().x(), qPrintable(QStringLiteral("cell %1 is not right of cell %2 at %3x%4").arg(i).arg(i + 1).arg(size.width()).arg(size.height())));
                QCOMPARE(L.cells[i].top(), L.cells[i + 1].top());
            }
            // the first cell is nearer to the right edge than the last cell is to the left one: nothing is mirrored off-centre
            QVERIFY(std::abs((L.prayerRow.right() - L.cells.first().right()) - (L.cells.last().left() - L.prayerRow.left())) < 0.01);
        }
    }

    void theBannerPushesTheContentDown() {
        LayoutInput in;
        in.size = QSize(1920, 1080);
        const WallLayout without = computeLayout(in);
        in.bannerVisible = true;
        const WallLayout with = computeLayout(in);
        QVERIFY(!with.banner.isEmpty());
        QVERIFY(without.banner.isEmpty());
        QVERIFY(with.banner.bottom() <= with.masthead.top());
        QVERIFY(with.mastheadTitle.top() > without.mastheadTitle.top());
        QVERIFY(with.dates.top() > without.dates.top());
        // the close button is at the start-of-line end opposite the reading start: the left in RTL
        QVERIFY(with.bannerClose.left() <= with.bannerText.left());
        QVERIFY(with.banner.contains(with.bannerClose));
        QVERIFY(with.banner.contains(with.bannerText));
    }

    void theLogoTakesTheTopRightCornerAndTheOrnamentYields() {
        LayoutInput in;
        in.size = QSize(1920, 1080);
        const WallLayout none = computeLayout(in);
        QVERIFY(!none.corners[1].isEmpty());
        in.hasLogo = true;
        const WallLayout with = computeLayout(in);
        QVERIFY(with.corners[1].isEmpty());
        QVERIFY(!with.corners[0].isEmpty() && !with.corners[2].isEmpty() && !with.corners[3].isEmpty());
        QVERIFY(with.logo.right() > with.size.width() / 2.0);
        QVERIFY(with.logo.top() < with.size.height() / 4.0);
        QVERIFY(!with.logo.intersects(with.mastheadTitle));
        QVERIFY(!with.logo.intersects(with.corners[3]));
    }

    void isAPureFunction() {
        LayoutInput in;
        in.size = QSize(1366, 768);
        in.bannerVisible = true;
        in.hasLogo = true;
        const WallLayout a = computeLayout(in), b = computeLayout(in);
        QCOMPARE(a.clock, b.clock);
        QCOMPARE(a.cells, b.cells);
        QCOMPARE(a.salawat, b.salawat);
        QCOMPARE(a.zones(), b.zones());
    }

    void largerTextMakesRowsTallerAndTheClockZoneSmaller() {
        LayoutInput in;
        in.size = QSize(1920, 1080);
        in.textScale = 1.0;
        const WallLayout n = computeLayout(in);
        in.textScale = 1.5;
        const WallLayout x = computeLayout(in);
        QVERIFY(x.dates.height() > n.dates.height());
        QVERIFY(x.prayerRow.height() > n.prayerRow.height());
        QVERIFY(x.clockZone.height() < n.clockZone.height());
    }
};

QTEST_GUILESS_MAIN(TestWallLayout)
#include "test_wall_layout.moc"
