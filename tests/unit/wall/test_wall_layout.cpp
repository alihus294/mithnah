// The layout is a pure function of (size, text scale, which rows exist). Every text-bearing zone stays inside the window and the inner
// frame, no two overlap, five prayer cells at every width (B11), the banner pushes the content down, the logo keeps clear. When room runs
// out the wall yields in one order (M-G2 section 3, ruling 382): tile band, secondary text to its soft floors, an upcoming strip, the gaps,
// the clock's emergency step, the five times to their floor, the soft floors; the five times, the 31 floor of the warning rows and the strip
// on its own day never yield.
#include <QtTest>

#include "shell/floating_menu.h"
#include "wall/wall_layout.h"

using namespace mithnah;
using namespace mithnah::wall;

namespace {

struct Case {
    QSize size;
    double scale;
    bool banner, logo, location, defaultWarn, timeWarn, event, available, next;
    bool shared = false;   ///< the masthead's one shared notice row: restoreWarning || updateNotice || securityFile (one geometry, so set through restoreWarning)
    bool today = false;    ///< the event is today's (only with `event`)
    int warnings() const { return int(shared) + int(defaultWarn) + int(timeWarn); }
};

/// The window sizes of the domain: the three of ruling 359, the 4:3 and 5:4 panels, 16:10, the old 1440 breakpoint, 4K and an ultra-wide.
const QSize kSizes[] = {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080), QSize(1024, 768), QSize(2560, 1440), QSize(1440, 900),
                        QSize(1439, 810), QSize(1280, 1024), QSize(1600, 900), QSize(1680, 1050), QSize(1360, 768), QSize(1920, 1200),
                        QSize(3840, 2160), QSize(1280, 800), QSize(1536, 864), QSize(1600, 1200), QSize(800, 600), QSize(2560, 1080)};

QVector<Case> cases() {
    QVector<Case> out;
    for (const QSize& sz : kSizes)
        for (double sc : {1.0, 1.25, 1.5})
            for (int mask = 0; mask < 256; ++mask) {   // banner, logo, defaultWarn, timeWarn, event, location, shared row, event today
                if ((mask & 128) && !(mask & 16)) continue;   // "today" is a property of an event
                Case c{sz, sc, bool(mask & 1), bool(mask & 2), bool(mask & 32), bool(mask & 4), bool(mask & 8), bool(mask & 16), true, true};
                c.shared = mask & 64;
                c.today = mask & 128;
                out.push_back(c);
            }
    for (const QSize& sz : kSizes) {   // no prayer times
        out.push_back({sz, 1.25, false, false, true, false, false, true, false, false});
        out.push_back({sz, 1.5, true, true, true, true, true, true, false, false});
        out.push_back({sz, 1.25, false, false, true, false, false, true, true, false});   // available but nothing left (tomorrow unknown)
        Case all{sz, 1.5, true, true, true, true, true, true, false, false};
        all.shared = all.today = true;
        out.push_back(all);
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
    in.eventToday = c.event && c.today;
    in.restoreWarning = c.shared;
    in.prayersAvailable = c.available;
    in.hasNext = c.next;
    return in;
}

QString describe(const Case& c) {
    return QStringLiteral("%1x%2 scale=%3 banner=%4 logo=%5 loc=%6 dw=%7 tw=%8 ev=%9 avail=%10 next=%11")
        .arg(c.size.width()).arg(c.size.height()).arg(c.scale).arg(c.banner).arg(c.logo).arg(c.location).arg(c.defaultWarn).arg(c.timeWarn)
        .arg(c.event).arg(c.available).arg(c.next) + QStringLiteral(" shared=%1 today=%2").arg(c.shared).arg(c.today);
}

/// Every zone lies inside the inner frame, except the menu pill: the shell's widget, which owns the bottom-left corner over the frame (B15), and
/// must lie inside the window.
bool framed(const WallLayout& L, const QRectF& zone) {
    if (zone == L.menuPill) return QRectF(QPointF(0, 0), QSizeF(L.size)).contains(zone);
    return L.frameInner.contains(zone.adjusted(0.5, 0.5, -0.5, -0.5));
}

// The plan's numbers (M-G2 sections 2-4, rulings 382 R1, R2, R4), written here and not read from the allocator.
constexpr double kTimesDesignPx = 74;      // CellTime at text scale 1.0 (D2)
constexpr double kWarningFloor = 31;       // location and warnings, whatever happens (D6)
constexpr double kWordBand = 0.92 + 0.45;  // a word row's ink band (em)
constexpr double kEps = 1e-6;

/// The five times' floor for a setting: 74 x (1 + 0.5 (S - 1)) = 74 / 83.25 / 92.5 (D2).
double timesFloorScale(double setting) { return 1.0 + 0.5 * (setting - 1.0); }

/// The design height a word row of `role` would need at `designPx`, plus its padding: what the layout reserves.
double wordRowDesign(double designPx, double pad) { return designPx * kWordBand + pad; }

/// The knobs at the end of stage 5: every yield but the five times' and the soft floors' (the oracle for "the times yield last").
LayoutKnobs everyYieldButTheTimes(const LayoutInput& in, double setting) {
    LayoutKnobs k;
    k.s = kLowestTextScale;   // with the full soft floors this is every secondary role at its soft floor
    k.r = setting;
    k.event = in.eventToday;   // an upcoming strip has yielded; today's never does
    k.pillRoom = false;        // the pill's room went first of all (ruling 864)
    k.gap = 5;
    k.nextPad = 18;
    k.softFloorScale = 1;
    return k;
}

/// Ruling 382 R1 (plan section 2): the clock goes below 150 only with a banner and three warning rows at x-large, or with an event today and
/// at least one warning row.
bool clockEmergencyCorner(const Case& c) { return (c.banner && c.warnings() == 3 && c.scale > 1.49) || (c.event && c.today && c.warnings() >= 1); }

/// Two families that B15's room for the menu pill once moved (ruling 864): the pill's room is the first thing the ladder gives up, so neither
/// family loses what rules R1 and R3 give it. The banner, the location line and three warning rows at 'كبير' (no event today): the clock keeps 150.
bool pillReservationCorner(const Case& c) { return c.banner && c.location && c.warnings() == 3 && c.scale > 1.24 && c.scale < 1.26 && !(c.event && c.today); }

/// The banner and the location line with no warning row at 'كبير جداً': an upcoming strip stays.
bool pillReservationStripCase(const Case& c) { return c.banner && c.location && c.warnings() == 0 && c.scale > 1.49; }

/// Rule R4: the soft floors are crossed only on the event's own day with two or three warning rows.
bool softFloorCorner(const Case& c) { return c.event && c.today && c.warnings() >= 2; }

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
                QVERIFY2(framed(L, zones[i]), qPrintable(why + QStringLiteral(" zone %1 outside the frame").arg(i)));
                for (int j = i + 1; j < zones.size(); ++j)
                    QVERIFY2(!zones[i].adjusted(0.01, 0.01, -0.01, -0.01).intersects(zones[j]),
                             qPrintable(why + QStringLiteral(" zones %1 and %2 overlap: %3 / %4").arg(i).arg(j).arg(zones[i].y()).arg(zones[j].y())));
            }
            ++checked;
        }
        QVERIFY(checked > 1000);
    }

    /// The masthead's rows in their order (ruling 84 for the shared row; ruling 834 for the time's row, "the room's", first; ruling 859 B2): the
    /// location line, the time warning, the shared notice row (the restore warning here), the default-location warning, the dates. Each is a row of
    /// its own, and with every row present at once nothing overlaps or leaves the frame.
    void theTimeRowIsAboveTheSharedNoticeRow() {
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
                        QVERIFY2(L.location.bottom() <= L.timeWarning.top() + 0.01, qPrintable(why));
                        QVERIFY2(L.timeWarning.bottom() <= L.restoreWarning.top() + 0.01, qPrintable(why));
                        QVERIFY2(L.restoreWarning.bottom() <= L.defaultWarning.top() + 0.01, qPrintable(why));
                        QVERIFY2(L.defaultWarning.bottom() <= L.dates.top() + 0.01, qPrintable(why));
                        // adjacent: one row gap between neighbours, nothing else in between
                        const double gapPx = L.restoreWarning.top() - L.timeWarning.bottom();
                        QVERIFY2(gapPx > 0 && std::abs((L.defaultWarning.top() - L.restoreWarning.bottom()) - gapPx) < 0.01 &&
                                     std::abs((L.dates.top() - L.defaultWarning.bottom()) - gapPx) < 0.01 && std::abs((L.timeWarning.top() - L.location.bottom()) - gapPx) < 0.01,
                                 qPrintable(why));
                        const QVector<QRectF> zones = L.zones();
                        for (int i = 0; i < zones.size(); ++i) {
                            QVERIFY2(framed(L, zones[i]), qPrintable(why + QStringLiteral(" zone %1 outside").arg(i)));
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
                            if (base.timeWarning) QVERIFY2(u.timeWarning.bottom() <= u.restoreWarning.top() + 0.01, qPrintable(why));   // the time's row above (ruling 834)
                            const QVector<QRectF> zones = u.zones();
                            for (int i = 0; i < zones.size(); ++i) {
                                QVERIFY2(framed(u, zones[i]), qPrintable(why + QStringLiteral(" zone %1 outside").arg(i)));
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
                            if (base.timeWarning) QVERIFY2(!s.timeWarning.isEmpty() && s.timeWarning.bottom() <= s.restoreWarning.top() + 0.01, qPrintable(why));   // the time's row above (ruling 834)
                            const QVector<QRectF> zones = s.zones();
                            for (int i = 0; i < zones.size(); ++i) {
                                QVERIFY2(framed(s, zones[i]), qPrintable(why + QStringLiteral(" zone %1 outside").arg(i)));
                                for (int j = i + 1; j < zones.size(); ++j)
                                    QVERIFY2(!zones[i].adjusted(0.01, 0.01, -0.01, -0.01).intersects(zones[j]), qPrintable(why + QStringLiteral(" zones %1 and %2 overlap").arg(i).arg(j)));
                            }
                            ++checked;
                        }
        QCOMPARE(checked, 144);
    }

    /// The clock keeps its room (rule R1): 150 design px, or 132 on the emergency step, and the emergency only in the named corners. The text
    /// size is honoured as far as the clock allows; the five times are not part of that bargain (rule R2).
    void theClockKeepsItsRoomWhateverTheTextSize() {
        int reduced = 0, emergencies = 0;
        for (const Case& c : cases()) {
            if (!c.available || !c.next) continue;
            const WallLayout L = computeLayout(inputOf(c));
            const QString why = describe(c) + QStringLiteral(" clock=%1 s=%2 r=%3 stage=%4").arg(L.clock.height()).arg(L.textScale).arg(L.timesScale).arg(L.stage);
            QVERIFY2(L.textScale <= c.scale + kEps && L.timesScale <= c.scale + kEps, qPrintable(why));
            const bool full = L.clock.height() >= kClockMinDesignPx * L.unit - 0.01;
            QVERIFY2(full || L.clock.height() >= kClockEmergencyDesignPx * L.unit - 0.01, qPrintable(why + QStringLiteral(" below the emergency floor")));
            if (!full) {
                ++emergencies;
                QVERIFY2(clockEmergencyCorner(c), qPrintable(why + QStringLiteral(" the clock dips outside the named corners")));
            }
            if (L.textScale < c.scale - kEps) ++reduced;
        }
        QVERIFY(reduced > 0);   // the crowded cases really are reduced, the plain ones are not
        qInfo("clock below 150 design px in %d cases", emergencies);
        for (const QSize sz : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
            LayoutInput plain;
            plain.size = sz;
            plain.hasEvent = false;
            plain.textScale = 1.0;
            QCOMPARE(computeLayout(plain).textScale, 1.0);   // "normal" on a plain wall is used as asked
            plain.textScale = 1.25;
            QCOMPARE(computeLayout(plain).textScale, 1.25);   // nothing else on the wall: the default size is used as asked
            plain.hasEvent = true;
            const WallLayout E = computeLayout(plain);
            QVERIFY2(std::abs(E.timesScale - 1.25) < kEps, "with the event strip the five times keep the default size (R2)");
            QVERIFY2(E.textScale >= 1.0 - kEps, "and the secondary text loses little");   // the plan's model: 1.08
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
        QVERIFY(!C.degraded);
    }

    /// B9 (rule R2): the text-size setting visibly changes the five times. For every input, at every size, the times' design size grows by at
    /// least 1.10 per step of the setting: with the strip, with the shared notice row of every update day (B10's trigger), in the crowded corners.
    void theTextSizeStepsTheFiveTimes() {
        int checked = 0;
        for (const Case& c : cases()) {
            if (!c.available || c.scale != 1.0) continue;
            double times[3];
            int i = 0;
            for (double setting : {1.0, 1.25, 1.5}) {
                LayoutInput in = inputOf(c);
                in.textScale = setting;
                times[i++] = kTimesDesignPx * computeLayout(in).timesScale;
            }
            const QString why = describe(c) + QStringLiteral(" times %1 / %2 / %3").arg(times[0]).arg(times[1]).arg(times[2]);
            QVERIFY2(times[1] >= 1.10 * times[0] - kEps && times[2] >= 1.10 * times[1] - kEps, qPrintable(why));
            ++checked;
        }
        QVERIFY(checked > 2000);
    }

    /// Reported for the record (the numbers behind the rules), at the three sizes of ruling 359: with no shared row, one, two and three, and the
    /// banner with three; the upcoming strip and the event's own day.
    void reportEffectiveScales() {
        for (const QSize sz : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (int rows = 0; rows <= 4; ++rows)
                for (bool today : {false, true})
                    for (double req : {1.0, 1.25, 1.5}) {
                        LayoutInput in;
                        in.size = sz;
                        in.textScale = req;
                        in.eventToday = today;
                        in.restoreWarning = rows >= 1;
                        in.defaultLocationWarning = rows >= 2;
                        in.timeWarning = rows >= 3;
                        in.bannerVisible = rows == 4;
                        const WallLayout L = computeLayout(in);
                        qInfo("%dx%d rows=%d%s today=%d requested %.2f: s %.3f r %.3f stage %d clock %.0f design px%s%s", sz.width(), sz.height(), rows > 3 ? 3 : rows,
                              rows == 4 ? "+banner" : "", int(today), req, L.textScale, L.timesScale, L.stage, L.clock.height() / L.unit,
                              L.eventHidden ? " strip hidden" : "", L.crowded ? " crowded" : "");
                        QVERIFY(L.timesScale >= timesFloorScale(req) - kEps);
                    }
    }

    /// B8 (rule R2, D2): the five times never go below their floor for the setting (74 / 83.25 / 92.5 design px), whatever else is on the wall,
    /// and their row keeps the room for it. The warning rows and the location line keep their 31 (D6).
    void theFiveTimesKeepTheirFloor() {
        for (const Case& c : cases()) {
            if (!c.available) continue;
            const WallLayout L = computeLayout(inputOf(c));
            const QString why = describe(c) + QStringLiteral(" r=%1 times %2 design px").arg(L.timesScale).arg(L.designPx(TextRole::CellTime));
            QVERIFY2(L.designPx(TextRole::CellTime) >= kTimesDesignPx * timesFloorScale(c.scale) - kEps, qPrintable(why));
            const RoleSpec time = roleSpec(TextRole::CellTime);
            QVERIFY2(L.prayerRow.height() >= (kTimesDesignPx * timesFloorScale(c.scale) * time.bandEm() + 40) * L.unit - 0.01, qPrintable(why + QStringLiteral(" the row has no room for them")));
            for (const QRectF& r : {L.location, L.restoreWarning, L.defaultWarning, L.timeWarning})
                if (!r.isEmpty()) QVERIFY2(r.height() >= wordRowDesign(kWarningFloor, 8) * L.unit - 0.01, qPrintable(why + QStringLiteral(" a warning row under 31")));
        }
    }

    /// B10: a warning row never takes the five times' floor. The same wall with all three warning rows added keeps the times at their floor and
    /// each row at its 31; the rows take the room of the yielding roles and, last, of the clock's emergency step, never of the times.
    void warningRowsNeverTakeTheTimesFloor() {
        int checked = 0;
        for (const Case& c : cases()) {
            if (!c.available || c.warnings() != 0) continue;
            Case all = c;
            all.shared = all.defaultWarn = all.timeWarn = true;
            const WallLayout without = computeLayout(inputOf(c)), with = computeLayout(inputOf(all));
            const QString why = describe(c) + QStringLiteral(" r %1 -> %2").arg(without.timesScale).arg(with.timesScale);
            QVERIFY2(with.timesScale >= timesFloorScale(c.scale) - kEps, qPrintable(why));
            QVERIFY2(with.timesScale <= without.timesScale + kEps, qPrintable(why));   // more rows never give the times more
            QVERIFY2(!with.restoreWarning.isEmpty() && !with.defaultWarning.isEmpty() && !with.timeWarning.isEmpty(), qPrintable(why));
            for (const QRectF& r : {with.restoreWarning, with.defaultWarning, with.timeWarning})
                QVERIFY2(r.height() >= wordRowDesign(kWarningFloor, 8) * with.unit - 0.01, qPrintable(why));
            ++checked;
        }
        QVERIFY(checked > 1000);
    }

    /// B10, the wall of the day after every update or rollback and of every unreadable security file (1.0.3): one shared row with the upcoming
    /// strip. The five times keep their target, the strip stays, the clock keeps 150 (addendum section 1.3: stage 2 alone absorbs it).
    void oneSharedRowKeepsTheTimesAndTheStrip() {
        for (const QSize sz : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (double setting : {1.0, 1.25, 1.5})
                for (int which = 0; which < 3; ++which) {
                    LayoutInput in;
                    in.size = sz;
                    in.textScale = setting;
                    in.restoreWarning = which == 0;
                    in.updateNotice = which == 1;
                    in.securityFile = which == 2;
                    const WallLayout L = computeLayout(in);
                    const QString why = QStringLiteral("%1x%2 setting %3 flag %4: r=%5 s=%6 stage %7").arg(sz.width()).arg(sz.height()).arg(setting).arg(which)
                                            .arg(L.timesScale).arg(L.textScale).arg(L.stage);
                    QVERIFY2(std::abs(L.timesScale - setting) < kEps, qPrintable(why));
                    QVERIFY2(!L.eventHidden && !L.eventStrip.isEmpty(), qPrintable(why));
                    QVERIFY2(L.clock.height() >= kClockMinDesignPx * L.unit - 0.01 && !L.emergency, qPrintable(why));
                }
    }

    /// D5: the strip is never hidden on the event's own day.
    void theStripStaysOnItsDay() {
        for (const Case& c : cases()) {
            if (!c.event || !c.today) continue;
            const WallLayout L = computeLayout(inputOf(c));
            QVERIFY2(!L.eventStrip.isEmpty() && !L.eventHidden, qPrintable(describe(c)));
        }
    }

    /// Rule R3: an upcoming strip yields only after the secondary text has reached its soft floors (the plan's correction 1): when it is hidden, the
    /// same wall with the strip, no tile band and every secondary role at its soft floor leaves the clock less than 150. Three warning rows at
    /// 720p hide it; with no warning row it is never hidden (the plan's "0 warnings never"), the banner included.
    void theUpcomingStripYieldsAfterSecondaryText() {
        int hidden = 0;
        for (const Case& c : cases()) {
            if (!c.available || !c.event) continue;
            const LayoutInput in = inputOf(c);
            const WallLayout L = computeLayout(in);
            const QString why = describe(c);
            if (L.eventStrip.isEmpty()) {
                ++hidden;
                QVERIFY2(L.eventHidden && !c.today, qPrintable(why));
                LayoutKnobs k;
                k.s = kLowestTextScale;
                k.r = c.scale;
                k.pillRoom = false;   // given up before the tile band (ruling 864)
                k.softFloorScale = 1;
                QVERIFY2(layoutWith(in, k).clock.height() < kClockMinDesignPx * L.unit, qPrintable(why + QStringLiteral(" hidden while the secondary text could still yield")));
            }
            if (c.warnings() == 0) QVERIFY2(!L.eventStrip.isEmpty(), qPrintable(why + QStringLiteral(" hidden on a wall with no warning row")));
        }
        QVERIFY(hidden > 0);
        for (double setting : {1.25, 1.5}) {
            LayoutInput in;
            in.size = QSize(1280, 720);
            in.textScale = setting;
            in.bannerVisible = true;   // the one-line strip (1.0.6) is so low that three rows alone hide it no more at 1.25
            in.restoreWarning = in.defaultLocationWarning = in.timeWarning = true;
            const WallLayout L = computeLayout(in);
            QVERIFY2(L.eventHidden && L.eventStrip.isEmpty(), qPrintable(QStringLiteral("three rows at 720p, setting %1").arg(setting)));
        }
    }

    /// The ladder's last steps (rules R1, R2, R4). The five times yield only when every other yield (tile band, secondary text at its soft floors, an
    /// upcoming strip, the gaps, the clock's emergency step) still leaves the clock less than 132. The soft floors are crossed only after that and
    /// only in R4's corner; there the dates stay at or above today's lowest size and the times at their floor.
    void theFiveTimesYieldLastAndTheSoftFloorsOnlyInTheCorner() {
        int timesYielded = 0, crossed = 0;
        const RoleSpec dates = roleSpec(TextRole::Dates);
        for (const Case& c : cases()) {
            if (!c.available) continue;
            const LayoutInput in = inputOf(c);
            const WallLayout L = computeLayout(in);
            const QString why = describe(c) + QStringLiteral(" r=%1 stage=%2").arg(L.timesScale).arg(L.stage);
            if (L.timesScale < c.scale - kEps) {
                ++timesYielded;
                QVERIFY2(layoutWith(in, everyYieldButTheTimes(in, c.scale)).clock.height() < kClockEmergencyDesignPx * L.unit, qPrintable(why + QStringLiteral(" the times yielded first")));
            }
            const double datesDesign = (L.dates.height() / L.unit - 12) / dates.bandEm();   // read from the geometry, not from a flag
            if (datesDesign < 30 - 1e-3) {   // below the dates' soft floor
                ++crossed;
                QVERIFY2(L.timesScale <= timesFloorScale(c.scale) + kEps, qPrintable(why + QStringLiteral(" the soft floors were crossed before the times reached their floor")));
                QVERIFY2(softFloorCorner(c), qPrintable(why + QStringLiteral(" dates at %1 design px outside R4's corner").arg(datesDesign)));
                QVERIFY2(datesDesign >= 30 * kLowestTextScale - 1e-3, qPrintable(why + QStringLiteral(" dates below today's lowest size")));
                LayoutKnobs k = everyYieldButTheTimes(in, c.scale);
                k.r = timesFloorScale(c.scale);
                QVERIFY2(layoutWith(in, k).clock.height() < kClockEmergencyDesignPx * L.unit, qPrintable(why + QStringLiteral(" the soft floors went before the times")));
            }
        }
        qInfo("the times yielded in %d cases, the soft floors were crossed in %d", timesYielded, crossed);
    }

    /// No layout of the domain is degraded (the plan's invariant over every combination): the end of the ladder always leaves the clock 132. The
    /// tight case is named: the banner with one shared row and today's strip at 1080p (addendum section 1.3: 156 against 150 in the model).
    /// The next line is one box, all of it, and its size is never under its soft floor (56) before stage 7 (PLAN-106, draft-2 section 2 lane B).
    void theNextLineKeepsItsFloor() {
        for (const Case& c : cases()) {
            const WallLayout L = computeLayout(inputOf(c));
            if (!c.next) continue;
            const QString why = describe(c) + QStringLiteral(" stage %1").arg(L.stage);
            QCOMPARE(L.countdown, L.nextBlock);
            if (L.stage < 7) QVERIFY2(L.designPx(TextRole::NextLine) >= 56 - kEps, qPrintable(why));
            QVERIFY2(L.nextBlock.height() >= wordRowDesign(L.designPx(TextRole::NextLine), 12) * L.unit - kEps, qPrintable(why));
        }
    }

    void neverDegradedInDomain() {
        for (const Case& c : cases()) {
            const WallLayout L = computeLayout(inputOf(c));
            QVERIFY2(!L.degraded, qPrintable(describe(c) + QStringLiteral(" clock %1").arg(L.clock.height())));
        }
        for (double setting : {1.0, 1.25, 1.5}) {
            LayoutInput tight;
            tight.size = QSize(1920, 1080);
            tight.textScale = setting;
            tight.bannerVisible = true;
            tight.securityFile = true;
            tight.eventToday = true;
            const WallLayout L = computeLayout(tight);
            QVERIFY2(!L.degraded && !L.eventStrip.isEmpty() && L.timesScale >= timesFloorScale(setting) - kEps, qPrintable(QStringLiteral("setting %1").arg(setting)));
            QVERIFY2(L.clock.height() >= kClockEmergencyDesignPx * L.unit - 0.01, qPrintable(QStringLiteral("setting %1").arg(setting)));
        }
    }

    /// 1.0.6: the pill of the large line, an event's strip and the cells stand evenly, by the same gap as the tile band of an ordinary day, so nothing seems to
    /// jump when the strip appears. The pill is drawn 2 design px inside its box, and its place at rest is what counts.
    void thePillTheStripAndTheCellsStandEvenly() {
        for (const QSize& sz : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080), QSize(3840, 2160)})
            for (int event : {0, 1, 2}) {
                LayoutInput in;
                in.size = sz;
                in.hasEvent = event > 0;
                in.eventToday = event == 2;
                const WallLayout L = computeLayout(in);
                const QString why = QStringLiteral("%1x%2 event=%3").arg(sz.width()).arg(sz.height()).arg(event);
                QCOMPARE(L.eventStrip.isEmpty(), event == 0);
                // with no strip the pill stands straight above the cells, with one above the strip, and the strip above the cells: the same gap
                const double above = ((event > 0 ? L.eventStrip.top() : L.prayerRow.top()) - L.nextBlock.bottom()) / L.unit + 2;
                const double below = event > 0 ? (L.prayerRow.top() - L.eventStrip.bottom()) / L.unit : above;
                QVERIFY2(std::abs(above - below) < 0.01 && std::abs(below - 12) < 0.01, qPrintable(why + QStringLiteral(" above %1 below %2").arg(above).arg(below)));
                LayoutKnobs k;   // and compacted (stage 4): the pill follows the rows' gap
                k.s = k.r = in.textScale;
                k.softFloorScale = 1;
                k.gap = 5;
                const WallLayout C = layoutWith(in, k);
                const double tight = ((event > 0 ? C.eventStrip.top() : C.prayerRow.top()) - C.nextBlock.bottom()) / C.unit + 2;
                QVERIFY2(std::abs(tight - 5) < 0.01, qPrintable(why + QStringLiteral(" compacted: %1").arg(tight)));
            }
    }

    /// 1.0.6: the date belongs to the head, under the place: its row is lifted to the place's and cut by 6, and the clock zone (with its arch) stays where
    /// it was: the row gap, the lift and the cut under the date.
    void theDateStandsNearerThePlaceThanTheArch() {
        for (const QSize& sz : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080), QSize(3840, 2160)})
            for (double scale : {1.0, 1.25, 1.5}) {
                LayoutInput in;
                in.size = sz;
                in.textScale = scale;
                const WallLayout L = computeLayout(in);
                const double toPlace = (L.dates.top() - L.location.bottom()) / L.unit, toZone = (L.clockZone.top() - L.dates.bottom()) / L.unit;
                // the gaps between the rows may shrink at a large text: what holds everywhere is no gap above the date and more than one under it
                const bool ok = scale > 1.25 ? toZone > 6 : std::abs(toZone - 30) < 0.01;
                QVERIFY2(std::abs(toPlace) < 0.01 && ok, qPrintable(QStringLiteral("%1 px at %2: %3 above, %4 under").arg(sz.width()).arg(scale).arg(toPlace).arg(toZone)));
            }
    }

    /// 1.0.6: the place and the date are read from the hall too: at the default size at least 40 design px each, beside the cell names' 55, on the ordinary wall
    /// and on one with an event.
    void thePlaceAndTheDateAreNearTheCellNames() {
        for (int event : {0, 1, 2}) {
            LayoutInput in;
            in.size = QSize(1920, 1080);
            in.hasEvent = event > 0;
            in.eventToday = event == 2;
            const WallLayout L = computeLayout(in);
            for (TextRole role : {TextRole::Location, TextRole::Dates})
                QVERIFY2(L.designPx(role) >= 0.72 * L.designPx(TextRole::CellName) && L.designPx(role) < L.designPx(TextRole::CellName), qPrintable(QStringLiteral("event=%1 %2").arg(event).arg(L.designPx(role))));
        }
    }

    /// The clock stays the biggest thing on the wall: its type is at least 1.4 x the five times' in every layout of the domain.
    void theClockStaysTheBiggest() {
        const double clockBand = roleSpec(TextRole::Clock).bandEm();
        for (const Case& c : cases()) {
            if (!c.available || !c.next) continue;
            const WallLayout L = computeLayout(inputOf(c));
            QVERIFY2(L.clock.height() / clockBand >= 1.4 * L.designPx(TextRole::CellTime) * L.unit - 0.01, qPrintable(describe(c)));
        }
    }

    /// The flags a layout reports follow the stage that gave it: the emergency from stage 5, crowded from 7, degraded only at 8, a hidden strip
    /// only for an upcoming event from stage 3, the five times below the setting only from stage 6.
    void theReportedFlagsFollowTheStage() {
        for (const Case& c : cases()) {
            if (c.size != QSize(1280, 720) && c.size != QSize(1920, 1080)) continue;
            const LayoutInput in = inputOf(c);
            const WallLayout L = computeLayout(in);
            const QString why = describe(c) + QStringLiteral(" stage %1").arg(L.stage);
            QVERIFY2(L.textScale >= kLowestTextScale - kEps && L.textScale <= c.scale + kEps, qPrintable(why));
            QVERIFY2(L.stage >= 0 && L.stage <= 8, qPrintable(why));
            QVERIFY2(L.emergency == (L.stage >= 5) && L.crowded == (L.stage >= 7) && L.degraded == (L.stage == 8), qPrintable(why));
            QVERIFY2(!L.eventHidden || (c.event && !c.today && L.stage >= 3), qPrintable(why));
            QVERIFY2(L.timesScale >= c.scale - kEps || L.stage >= 6, qPrintable(why));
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
                    QVERIFY2(framed(L, zones[i]), qPrintable(why + QStringLiteral(" zone %1 outside the frame").arg(i)));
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

    /// B15: the menu pill («القائمة», the shell's widget) owns the bottom-left corner: the corner ornament there yields to it on every wall, and the
    /// salawat keeps 16 design px clear of it on both sides so it stays centred (width only: that costs no height). Where the rows keep their room
    /// from it (`pillRoom`) it is a zone and no text zone or cell touches it.
    void menuPillIsAZoneAndTheCornerYields() {
        for (const Case& c : cases()) {
            const WallLayout L = computeLayout(inputOf(c));
            const QString why = describe(c);
            const double u = L.unit, W = c.size.width(), H = c.size.height();
            QVERIFY2(!L.menuPill.isEmpty() && L.corners[2].isEmpty(), qPrintable(why));
            // Phase 1C (ruling 864 point 3): the layout's pill IS the shell's rectangle, from the one function; there is no second copy of 280 x 96 at space::k5 here
            QVERIFY2(L.menuPill == QRectF(shell::menuPillRect(c.size)), qPrintable(why));
            // where the shell puts it (floating_menu.cpp relayout): 280 x 96 design px, 24 from the left and bottom edges, in whole pixels
            QVERIFY2(std::abs(L.menuPill.left() - int(24 * u)) < 1.01 && std::abs(L.menuPill.bottom() - (H - int(24 * u))) < 1.01 && L.menuPill.right() < W / 2, qPrintable(why));
            QVERIFY2(L.zones().contains(L.menuPill) == L.pillRoom, qPrintable(why));
            if (L.pillRoom) {
                for (const QRectF& z : L.zones())
                    if (!(z == L.menuPill)) QVERIFY2(!z.adjusted(0.01, 0.01, -0.01, -0.01).intersects(L.menuPill), qPrintable(why));
                for (const QRectF& cell : L.cells) QVERIFY2(!cell.intersects(L.menuPill), qPrintable(why));
            }
            QVERIFY2(L.salawat.left() >= L.menuPill.right() + 16 * u - 0.01, qPrintable(why));
            QVERIFY2(std::abs(L.salawat.left() - (W - L.salawat.right())) < 0.01, qPrintable(why));
        }
    }

    /// B13 (addendum section 2, the fourth backdrop of the contrast test in test_app_theme): the next prayer's label is drawn on the wall's gradient under the
    /// halo, and the unit test samples that gradient from 0.35 H down. This holds the premise instead of assuming it: the label's centre is at 0.35 H or lower
    /// on every wall that has one (at least about 0.38 H, at the biggest text size, even with no location row). RED, if it fails, means the premise is wrong and
    /// the contrast test's range must start higher; it is not a layout defect.
    void theNextLabelSitsBelowThirtyFivePercentOfTheHeight() {
        int labels = 0;
        for (const Case& c : cases()) {
            const WallLayout L = computeLayout(inputOf(c));
            if (L.nextBlock.isEmpty()) continue;
            ++labels;
            const double at = L.nextBlock.center().y() / c.size.height();
            QVERIFY2(at >= 0.35, qPrintable(describe(c) + QStringLiteral(": the label's centre is at %1 H").arg(at)));
        }
        QVERIFY2(labels > 0, "no wall has a next-prayer label: the test would prove nothing");
    }

    /// Ruling 864: the pill's room is the first thing the ladder gives up, before the tile band and so before any stage that shrinks the clock, lets
    /// the five times yield or hides the strip. So the pill keeps its room exactly on the walls that fit at their targets (stage 0); on every other
    /// wall the rows above the salawat end where they would with no pill, and the pill lies over the corner as in 1.0.3.
    void thePillGetsItsRoomOnlyOnWallsAtTheirTargets() {
        int withRoom = 0, without = 0;
        for (const Case& c : cases()) {
            const LayoutInput in = inputOf(c);
            const WallLayout L = computeLayout(in);
            const QString why = describe(c) + QStringLiteral(" stage %1").arg(L.stage);
            QVERIFY2(L.pillRoom == (L.stage == 0), qPrintable(why));
            if (L.pillRoom) ++withRoom;
            else ++without;
            if (!L.pillRoom && c.available) {   // nothing above the salawat is pushed up for the pill: one row gap, whatever the gap is now
                const QRectF lowest = L.prayerRow;
                // with no strip the zone runs 2 design px into the gap, for the pill's inset: the drawn pill is one gap above the cells
                const double above = !L.eventStrip.isEmpty() ? L.eventStrip.bottom() : L.clockZone.bottom() - 2 * L.unit;
                const double gapPx = lowest.top() - above;
                QVERIFY2(std::abs((L.salawat.top() - lowest.bottom()) - gapPx) < 0.01, qPrintable(why));
            }
        }
        qInfo("the pill keeps its room on %d walls, lies over the corner on %d", withRoom, without);
        QVERIFY(withRoom > 0 && without > 0);
    }

    /// Ruling 864, the first family: the banner, the location line and three warning rows at 'كبير' keep the clock at 150 (rule R1), at every size,
    /// with no event or an upcoming one.
    void theBannerWithThreeRowsKeeps150AtLarge() {
        int checked = 0;
        for (const Case& c : cases()) {
            if (!c.available || !c.next || !pillReservationCorner(c)) continue;
            const WallLayout L = computeLayout(inputOf(c));
            QVERIFY2(L.clock.height() >= kClockMinDesignPx * L.unit - 0.01 && !L.emergency,
                     qPrintable(describe(c) + QStringLiteral(" clock %1 design px, stage %2").arg(L.clock.height() / L.unit).arg(L.stage)));
            ++checked;
        }
        QVERIFY(checked > 0);
    }

    /// Ruling 864, the second family: the banner and the location line with no warning row at 'كبير جداً' keep an upcoming strip (rule R3).
    void theBannerWithNoWarningKeepsItsStripAtXLarge() {
        int checked = 0;
        for (const Case& c : cases()) {
            if (!c.available || !c.event || !pillReservationStripCase(c)) continue;
            const WallLayout L = computeLayout(inputOf(c));
            QVERIFY2(!L.eventStrip.isEmpty() && !L.eventHidden, qPrintable(describe(c) + QStringLiteral(" stage %1").arg(L.stage)));
            ++checked;
        }
        QVERIFY(checked > 0);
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
        QVERIFY(!with.corners[0].isEmpty() && !with.corners[3].isEmpty());   // the bottom-left one is the menu pill's (B15)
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
