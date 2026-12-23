#include "wall/wall_layout.h"

#include <algorithm>
#include <utility>

#include "shell/floating_menu.h"
#include "wall/wall_format.h"

namespace mithnah::wall {

RoleSpec roleSpec(TextRole role) {
    constexpr double kDigitsAbove = 0.72, kDigitsBelow = 0.10;
    constexpr double kWordAbove = 0.92, kWordBelow = 0.45;
    // The five times' suffix is drawn at 0.6 of the digits' size (M-G2 D3, rule R7), so it hangs less far below the baseline (an assumption of the
    // plan; the overflow test proves it once the painter draws the suffix as its own run, Phase 3).
    constexpr double kCellTimeBelow = 0.25;
    constexpr double kMarkAbove = 1.05, kMarkBelow = 0.60;
    // The location line and the warnings must stay readable from the hall on a small screen (ruling: at least 20 px at 1280x720, where the
    // unit is 2/3): the floor is 31 design px = 20.7 px there, and it holds when a crowded layout lowers the text scale.
    constexpr double kReadableFloor = 31;
    // The soft floors (M-G2 section 3, stage 2): what secondary text keeps while the wall yields room; the roles already under 30 at scale 1.0
    // keep their scale-1.0 size. The five times have no soft floor: they yield only at stage 6, to 74 x (1 + 0.5 (S - 1)) (rule R2).
    switch (role) {
        case TextRole::Masthead: return {52, kWordAbove, kWordBelow, 0, 36};
        case TextRole::Location: return {33, kWordAbove, kWordBelow, kReadableFloor};
        case TextRole::Warning: return {24, kWordAbove, kWordBelow, kReadableFloor};
        case TextRole::Dates: return {36, kWordAbove, kWordBelow, 0, 30};
        case TextRole::Clock: return {280, kDigitsAbove, kDigitsBelow};
        case TextRole::NextLine: return {72, kWordAbove, kWordBelow, 0, 56};   // one line in place of the label, the countdown, the name and the time
        case TextRole::EventKind: return {26, kWordAbove, kWordBelow, 0, 26};
        case TextRole::EventTitle: return {36, kWordAbove, kWordBelow, 0, 30};
        case TextRole::EventDays: return {26, kWordAbove, kWordBelow, 0, 26};
        case TextRole::CellName: return {44, kWordAbove, kWordBelow, 0, 36};
        case TextRole::CellTime: return {74, kDigitsAbove, kCellTimeBelow};    // D2: 52 -> 74
        case TextRole::Salawat: return {36, kMarkAbove, kMarkBelow, 0, 30};
        case TextRole::Banner: return {36, kMarkAbove, kMarkBelow, 0, 30};
        case TextRole::Unavailable: return {36, kWordAbove, kWordBelow, 0, 30};
    }
    return {40, kWordAbove, kWordBelow};
}

QVector<QRectF> WallLayout::zones() const {
    QVector<QRectF> out;
    for (const QRectF& r : {banner, mastheadTitle, location, restoreWarning, defaultWarning, timeWarning, dates, logo, clockZone, eventStrip, prayerRow, salawat})
        if (!r.isEmpty()) out.push_back(r);
    if (pillRoom && !menuPill.isEmpty()) out.push_back(menuPill);   // where its room is given up it lies over the corner (ruling 864)
    return out;
}

namespace {

WallLayout layoutAt(const LayoutInput& in, const LayoutKnobs& k) {
    WallLayout L;
    L.size = in.size;
    const double u = theme::Metrics(in.size).unit();
    L.unit = u;
    const double s = k.s, sf = k.softFloorScale;
    L.textScale = s;
    L.timesScale = k.r;
    L.softFloorScale = sf;
    const double W = in.size.width(), H = in.size.height();
    // design-pixel heights, before the unit: every secondary role at (s, its soft floor x sf), the five times at r
    auto design = [&](TextRole role) { return roleSpec(role).designAt(s, sf); };
    auto rowHeight = [&](TextRole role, double pad) { return design(role) * roleSpec(role).bandEm() + pad; };

    L.frameOuter = QRectF(28 * u, 28 * u, W - 56 * u, H - 56 * u);
    L.frameInner = QRectF(40 * u, 40 * u, W - 80 * u, H - 80 * u);

    const double sideWide = 96 * u;                       // content margin of the full-width rows
    const double sideCorner = 170 * u;                    // rows that pass the corner ornaments keep clear of them
    const double sideLogo = (56 + 132 + 28) * u;          // and of the logo, symmetric so the centred rows stay centred
    const double headSide = in.hasLogo ? sideLogo : sideCorner;
    const double gap = k.gap * u;                         // the row gap: kRowGapDesignPx, 5 when compacted (stage 4)
    double y = 56 * u;

    auto row = [&](double side, double h) {
        const QRectF r(side, y, W - 2 * side, h * u);
        y += h * u + gap;
        return r;
    };

    // ---- top: banner, masthead, location, warnings, dates ----
    if (in.bannerVisible) {
        const double h = rowHeight(TextRole::Banner, 20);
        L.banner = row(sideCorner, h);
        const double btn = L.banner.height();
        L.bannerClose = QRectF(L.banner.left(), L.banner.top(), btn, btn);   // inline-end (left in RTL)
        L.bannerText = QRectF(L.banner.left() + btn + 8 * u, L.banner.top(), L.banner.width() - btn - 8 * u, L.banner.height());
    }
    const double logoTop = y;
    L.masthead = row(headSide, rowHeight(TextRole::Masthead, 0));
    const double starBox = std::min(L.masthead.height(), 56 * u);
    const double ruleW = std::min(220 * u, L.masthead.width() * 0.12);
    // the title takes the middle; two stars and two rules flank it
    const double flank = ruleW + starBox + 32 * u;
    L.mastheadTitle = QRectF(L.masthead.left() + flank, L.masthead.top(), std::max(10.0, L.masthead.width() - 2 * flank), L.masthead.height());
    L.ruleStart = QRectF(L.masthead.left(), L.masthead.center().y() - 1, ruleW, 2);
    L.ruleEnd = QRectF(L.masthead.right() - ruleW, L.masthead.center().y() - 1, ruleW, 2);
    L.starStart = QRectF(L.masthead.left() + ruleW + 16 * u, L.masthead.center().y() - starBox / 2, starBox, starBox);
    L.starEnd = QRectF(L.masthead.right() - ruleW - 16 * u - starBox, L.masthead.center().y() - starBox / 2, starBox, starBox);
    if (in.hasLocation) L.location = row(headSide, rowHeight(TextRole::Location, 8));
    // the time's row first, since it is the room's (ruling 834, 859 B2); then the one shared notice row (ruling 84); the default location last
    if (in.timeWarning) L.timeWarning = row(headSide, rowHeight(TextRole::Warning, 8));
    if (in.restoreWarning || in.updateNotice || in.securityFile) L.restoreWarning = row(headSide, rowHeight(TextRole::Warning, 8));
    if (in.defaultLocationWarning) L.defaultWarning = row(headSide, rowHeight(TextRole::Warning, 8));
    // with nothing between them the date stands nearer the place than the arch (1.0.6): its row is lifted by the row gap and cut by 6, both given back
    // under it, so that the clock zone and its arch start where they would
    const bool dateUnderPlace = !L.location.isEmpty() && L.timeWarning.isEmpty() && L.restoreWarning.isEmpty() && L.defaultWarning.isEmpty();
    if (dateUnderPlace) y -= gap;
    L.dates = row(headSide, rowHeight(TextRole::Dates, dateUnderPlace ? 6 : 12));
    if (dateUnderPlace) y += gap + 6 * u;
    const double topEnd = y;

    // ---- the logo takes the top-right corner: physical right, as the spec says (the old app's CSS used inset-inline-end, which under dir=rtl
    //      puts it top-LEFT over the other ornament: a defect of the old app, not a rule to copy) ----
    if (in.hasLogo) L.logo = QRectF(W - 56 * u - 132 * u, logoTop, 132 * u, 132 * u);

    // ---- the menu pill owns the bottom-left corner (B15): the shell's widget, and its rectangle is the shell's own (shell::menuPillRect, the one source that
    //      FloatingMenu::relayout places the widget with). The wall includes the shell; the shell never includes the wall. ----
    L.menuPill = QRectF(shell::menuPillRect(in.size));

    // ---- bottom, upwards: salawat, prayer row, event strip; the salawat keeps 16 design px clear of the pill on both sides (centred;
    //      width only, no cost in height); the rows above keep clear of the pill only while its room is kept (the first room given up, ruling 864) ----
    double yb = H - 56 * u;
    const double salawatH = rowHeight(TextRole::Salawat, 10) * u;
    const double salawatSide = std::max(sideCorner, L.menuPill.right() + 16 * u);
    L.salawat = QRectF(salawatSide, yb - salawatH, W - 2 * salawatSide, salawatH);
    L.pillRoom = k.pillRoom;
    yb = (k.pillRoom ? std::min(L.salawat.top(), L.menuPill.top()) : L.salawat.top()) - gap;   // the rows above end above both, or above the salawat
    if (in.prayersAvailable) {
        const RoleSpec time = roleSpec(TextRole::CellTime);
        const double rowH = (rowHeight(TextRole::CellName, 0) + time.designAt(k.r) * time.bandEm() + 32) * u;
        L.prayerRow = QRectF(sideWide, yb - rowH, W - 2 * sideWide, rowH);
        yb = L.prayerRow.top() - gap;
    }
    if (in.hasEvent && (k.event || in.eventToday)) {   // an upcoming event's strip may yield (stage 3); today's never does (D5)
        const double h = rowHeight(TextRole::EventTitle, 12) * u;   // one line: the kind or the days left, then the title
        L.eventStrip = QRectF(sideWide, yb - h, W - 2 * sideWide, h);
        yb = L.eventStrip.top() - gap;
    }
    L.eventHidden = in.hasEvent && L.eventStrip.isEmpty();

    // ---- the clock zone: everything left in between ----
    const double drift = kDriftAmplitude * u;
    // the large line stands still (1.0.6): the zone ends the pill's inset (2) lower than the row gap, so that the pill itself stands one gap above the strip,
    // or above the cells, as the strip does above the cells
    yb += 2 * u;
    L.clockZone = QRectF(sideWide, topEnd, W - 2 * sideWide, std::max(0.0, yb - topEnd));
    // only the digits drift: they alone keep room for it, over them (the row gap and the arch hold it under them)
    const double usable = std::max(0.0, L.clockZone.height() - drift);
    // the next line's padding (two thirds of the knob: 20 design px at the targets) is compacted with the gaps (stage 4)
    double nextH = 0.0;
    if (in.hasNext) nextH = rowHeight(TextRole::NextLine, k.nextPad * 24.0 / 36.0) * u;
    else if (!in.prayersAvailable) nextH = rowHeight(TextRole::Unavailable, 12) * u;
    const double clockH = std::max(0.0, usable - nextH - gap);
    const double zx = L.clockZone.left(), zw = L.clockZone.width(), zy = L.clockZone.top() + drift;
    L.clock = QRectF(zx + drift, zy, std::max(0.0, zw - 2 * drift), clockH);
    const double ny = zy + clockH + gap;
    if (in.hasNext) {
        L.nextBlock = QRectF(zx + drift, ny, std::max(0.0, zw - 2 * drift), nextH);
        L.countdown = L.nextBlock;
    } else if (!in.prayersAvailable) {
        L.unavailable = QRectF(zx + drift, ny, std::max(0.0, zw - 2 * drift), nextH);
    }

    // ---- prayer cells ----
    L.cellCount = in.prayersAvailable ? 5 : 0;   // five cells at every width (B11): the text fits its cell by shrinking, nothing is dropped
    const double cellGap = 16 * u;
    if (L.cellCount > 0) {
        const double cw = (L.prayerRow.width() - cellGap * (L.cellCount - 1)) / L.cellCount;
        // Arabic reads from the right: cell 0 (fajr) is the rightmost, the last one (the night) the leftmost (the old app's grid is dir="rtl")
        for (int i = 0; i < L.cellCount; ++i) L.cells.push_back(QRectF(L.prayerRow.right() - (i + 1) * cw - i * cellGap, L.prayerRow.top(), cw, L.prayerRow.height()));
    }

    // ---- corner ornaments (78 design px), the top-right one yields to the logo, the bottom-left one to the menu pill (B15) ----
    const double c = 78 * u, off = 44 * u;
    L.corners[0] = QRectF(off, off, c, c);
    L.corners[1] = in.hasLogo ? QRectF() : QRectF(W - off - c, off, c, c);
    L.corners[2] = QRectF();
    L.corners[3] = QRectF(W - off - c, H - off - c, c, c);
    return L;
}

/// The largest value in [lo, hi] for which `fits(at(value))` holds, given that it holds at `lo` and not at `hi` and that the clock shrinks as the
/// value grows (every knob of the ladder is monotone): a bisection, returning the layout at the value found.
template <class At, class Fits>
WallLayout bisect(double lo, double hi, At at, Fits fits) {
    WallLayout best = at(lo);
    for (int i = 0; i < 24; ++i) {
        const double mid = (lo + hi) / 2;
        WallLayout l = at(mid);
        if (fits(l)) {
            lo = mid;
            best = std::move(l);
        } else {
            hi = mid;
        }
    }
    return best;
}

/// What one step of the text-size setting changes the five times by, at least (UX-B9).
constexpr double kTextStep = 1.10;

WallLayout atStage(WallLayout L, int stage) {
    L.stage = stage;
    L.emergency = stage >= 5;
    L.crowded = stage >= 7;
    L.degraded = stage == 8;
    return L;
}

}  // namespace

double WallLayout::designPx(TextRole role) const {
    return roleSpec(role).designAt(role == TextRole::CellTime ? timesScale : textScale, role == TextRole::CellTime ? 0.0 : softFloorScale);
}

WallLayout layoutWith(const LayoutInput& in, const LayoutKnobs& knobs) { return layoutAt(in, knobs); }

// The ladder of M-G2 section 3 (ruling 382, rules R1-R4). Each stage starts from the end of the one before; the first stage whose fully-yielded
// end leaves the clock its minimum is bisected, and its layout is the answer. Every knob is monotone (more room for text, less for the clock), so
// each bisection is on a monotone function.
WallLayout computeLayout(const LayoutInput& in) {
    const double S = std::max(theme::kMinTextScale, std::min(theme::kMaxTextScale, in.textScale));
    const double u = theme::Metrics(in.size).unit();
    const double clockMin = in.clockMinDesignPx * u, clockEmergency = in.clockEmergencyDesignPx * u;
    auto fitsMin = [&](const WallLayout& l) { return l.clock.height() >= clockMin; };
    auto fitsEmergency = [&](const WallLayout& l) { return l.clock.height() >= clockEmergency; };

    LayoutKnobs k;
    k.s = S;
    k.r = S;
    k.softFloorScale = 1;
    // 0: the targets; the clock takes the flexible area down to clockMin
    WallLayout L = layoutAt(in, k);
    if (fitsMin(L)) return atStage(L, 0);
    // the room kept for the menu pill is the first thing given up, before any stage that shrinks the clock, lets the five times yield or hides
    // the strip: B15 is a rider and does not move rules R1-R3 (ruling 864). From here the pill lies over the corner as in 1.0.3.
    k.pillRoom = false;
    // 1: the pill's room alone (the decorative band that yielded here is gone with 1.0.6)
    L = layoutAt(in, k);
    if (fitsMin(L)) return atStage(L, 1);
    // 2: the secondary text, from S down, each role to its soft floor (location and warnings at their hard 31)
    auto secondary = [&](LayoutKnobs base, int stage, WallLayout* out) {
        base.s = kLowestTextScale;   // with the soft floors on, every role is at its floor here
        if (!fitsMin(layoutAt(in, base))) return false;
        *out = atStage(bisect(kLowestTextScale, S, [&](double s) { LayoutKnobs b = base; b.s = s; return layoutAt(in, b); }, fitsMin), stage);
        return true;
    };
    if (secondary(k, 2, &L)) return L;
    // 3: an upcoming event's strip (never today's); stages 1-2 restart from the targets without it: the give-back
    if (in.hasEvent && !in.eventToday) {
        k.event = false;
        L = layoutAt(in, k);
        if (fitsMin(L)) return atStage(L, 3);
        if (secondary(k, 3, &L)) return L;
    }
    // 4: compaction, the row gaps 8 -> 5 and the next block's padding 36 -> 18, with the secondary text at its soft floors
    k.s = kLowestTextScale;
    auto compacted = [&](double t) { LayoutKnobs b = k; b.gap = kRowGapDesignPx - (kRowGapDesignPx - 5) * t; b.nextPad = kNextPadDesignPx - (kNextPadDesignPx - 18) * t; return layoutAt(in, b); };
    if (fitsMin(compacted(1))) return atStage(bisect(0, 1, [&](double t) { return compacted(1 - t); }, fitsMin), 4);
    k.gap = 5;
    k.nextPad = 18;
    // 5: the clock's emergency step, clockMin -> clockEmergency (no change of geometry)
    L = layoutAt(in, k);
    if (fitsEmergency(L)) return atStage(L, 5);
    // 6: the five times, from S down to 1 + 0.5 (S - 1); never below
    const double rFloor = 1.0 + 0.5 * (S - 1.0);
    if (in.prayersAvailable) {
        LayoutKnobs b = k;
        b.r = rFloor;
        if (fitsEmergency(layoutAt(in, b))) {
            const auto times = [&](double r) { LayoutKnobs c = k; c.r = r; return layoutAt(in, c); };
            WallLayout best = bisect(rFloor, S, times, fitsEmergency);
            // each step of the text-size setting shows in the five times (UX-B9): in this corner the middle setting stays a step under the largest one,
            // which may be at its own floor already. The room it leaves goes to the clock.
            if (S < theme::kMaxTextScale) {
                LayoutInput larger = in;
                larger.textScale = theme::kMaxTextScale;
                const double cap = std::max(rFloor, computeLayout(larger).timesScale / kTextStep);
                if (best.timesScale > cap && S >= 1.25) best = times(cap);
            }
            return atStage(best, 6);
        }
    }
    k.r = rFloor;
    // 7: the soft floors, all lowered together from their full value to half (the secondary roles end at 0.5 x their size, today's lowest);
    //    location and warnings keep 31 (rule R4)
    auto floors = [&](double f) { LayoutKnobs b = k; b.softFloorScale = f; return layoutAt(in, b); };
    if (fitsEmergency(floors(kLowestTextScale)))
        return atStage(bisect(kLowestTextScale, 1, floors, fitsEmergency), 7);
    // 8: degraded, outside the tested domain: the clock gets what is left, the times stay at their floor
    return atStage(floors(kLowestTextScale), 8);
}

}  // namespace mithnah::wall
