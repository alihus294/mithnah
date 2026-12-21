#include "wall/wall_layout.h"

#include <algorithm>

#include "wall/wall_format.h"

namespace mithnah::wall {

RoleSpec roleSpec(TextRole role) {
    constexpr double kDigitsAbove = 0.72, kDigitsBelow = 0.10;
    constexpr double kWordAbove = 0.92, kWordBelow = 0.45;
    constexpr double kTimeBelow = 0.42;   // digits followed by the letter ص / م, which hangs below the baseline
    constexpr double kMarkAbove = 1.05, kMarkBelow = 0.60;
    // The location line and the warnings must stay readable from the hall on a small screen (ruling: at least 20 px at 1280x720, where the
    // unit is 2/3): the floor is 31 design px = 20.7 px there, and it holds when a crowded layout lowers the text scale.
    constexpr double kReadableFloor = 31;
    switch (role) {
        case TextRole::Masthead: return {56, kWordAbove, kWordBelow};
        case TextRole::Location: return {24, kWordAbove, kWordBelow, kReadableFloor};
        case TextRole::Warning: return {24, kWordAbove, kWordBelow, kReadableFloor};
        case TextRole::Dates: return {30, kWordAbove, kWordBelow};
        case TextRole::Clock: return {280, kDigitsAbove, kDigitsBelow};
        case TextRole::NextLabel: return {26, kWordAbove, kWordBelow};
        case TextRole::Countdown: return {38, kWordAbove, kWordBelow};
        case TextRole::NextName: return {42, kWordAbove, kWordBelow};
        case TextRole::NextTime: return {42, kDigitsAbove, kTimeBelow};
        case TextRole::EventKind: return {26, kWordAbove, kWordBelow};
        case TextRole::EventTitle: return {36, kWordAbove, kWordBelow};
        case TextRole::EventDays: return {26, kWordAbove, kWordBelow};
        case TextRole::EventMeta: return {22, kWordAbove, kWordBelow};
        case TextRole::CellName: return {30, kWordAbove, kWordBelow};
        case TextRole::CellTime: return {52, kDigitsAbove, kTimeBelow};
        case TextRole::Salawat: return {36, kMarkAbove, kMarkBelow};
        case TextRole::Banner: return {36, kMarkAbove, kMarkBelow};
        case TextRole::Unavailable: return {36, kWordAbove, kWordBelow};
    }
    return {40, kWordAbove, kWordBelow};
}

QVector<QRectF> WallLayout::zones() const {
    QVector<QRectF> out;
    for (const QRectF& r : {banner, mastheadTitle, location, restoreWarning, defaultWarning, timeWarning, dates, logo, clockZone, eventStrip, prayerRow, salawat})
        if (!r.isEmpty()) out.push_back(r);
    return out;
}

namespace {

// design-pixel heights, before the unit
double rowHeight(TextRole role, double scale, double pad) { return roleSpec(role).designAt(scale) * roleSpec(role).bandEm() + pad; }

}  // namespace

namespace {

WallLayout layoutAt(const LayoutInput& in, double s) {
    WallLayout L;
    L.size = in.size;
    const double u = theme::Metrics(in.size).unit();
    L.unit = u;
    L.textScale = s;
    L.timesScale = s;
    const double W = in.size.width(), H = in.size.height();

    L.frameOuter = QRectF(28 * u, 28 * u, W - 56 * u, H - 56 * u);
    L.frameInner = QRectF(40 * u, 40 * u, W - 80 * u, H - 80 * u);

    const double sideWide = 96 * u;                       // content margin of the full-width rows
    const double sideCorner = 170 * u;                    // rows that pass the corner ornaments keep clear of them
    const double sideLogo = (56 + 132 + 28) * u;          // and of the logo, symmetric so the centred rows stay centred
    const double headSide = in.hasLogo ? sideLogo : sideCorner;
    const double gap = 8 * u;
    double y = 56 * u;

    auto row = [&](double side, double h) {
        const QRectF r(side, y, W - 2 * side, h * u);
        y += h * u + gap;
        return r;
    };

    // ---- top: banner, masthead, location, warnings, dates ----
    if (in.bannerVisible) {
        const double h = rowHeight(TextRole::Banner, s, 20);
        L.banner = row(sideCorner, h);
        const double btn = L.banner.height();
        L.bannerClose = QRectF(L.banner.left(), L.banner.top(), btn, btn);   // inline-end (left in RTL)
        L.bannerText = QRectF(L.banner.left() + btn + 8 * u, L.banner.top(), L.banner.width() - btn - 8 * u, L.banner.height());
    }
    const double logoTop = y;
    L.masthead = row(headSide, rowHeight(TextRole::Masthead, s, 12));
    const double starBox = std::min(L.masthead.height(), 56 * u);
    const double ruleW = std::min(220 * u, L.masthead.width() * 0.12);
    // the title takes the middle; two stars and two rules flank it
    const double flank = ruleW + starBox + 4 * gap;
    L.mastheadTitle = QRectF(L.masthead.left() + flank, L.masthead.top(), std::max(10.0, L.masthead.width() - 2 * flank), L.masthead.height());
    L.ruleStart = QRectF(L.masthead.left(), L.masthead.center().y() - 1, ruleW, 2);
    L.ruleEnd = QRectF(L.masthead.right() - ruleW, L.masthead.center().y() - 1, ruleW, 2);
    L.starStart = QRectF(L.masthead.left() + ruleW + 2 * gap, L.masthead.center().y() - starBox / 2, starBox, starBox);
    L.starEnd = QRectF(L.masthead.right() - ruleW - 2 * gap - starBox, L.masthead.center().y() - starBox / 2, starBox, starBox);
    if (in.hasLocation) L.location = row(headSide, rowHeight(TextRole::Location, s, 8));
    if (in.restoreWarning || in.updateNotice || in.securityFile) L.restoreWarning = row(headSide, rowHeight(TextRole::Warning, s, 8));
    if (in.defaultLocationWarning) L.defaultWarning = row(headSide, rowHeight(TextRole::Warning, s, 8));
    if (in.timeWarning) L.timeWarning = row(headSide, rowHeight(TextRole::Warning, s, 8));
    L.dates = row(headSide, rowHeight(TextRole::Dates, s, 12));
    const double topEnd = y;

    // ---- the logo takes the top-right corner: physical right, as the spec says (the old app's CSS used inset-inline-end, which under dir=rtl
    //      puts it top-LEFT over the other ornament: a defect of the old app, not a rule to copy) ----
    if (in.hasLogo) L.logo = QRectF(W - 56 * u - 132 * u, logoTop, 132 * u, 132 * u);

    // ---- bottom, upwards: salawat, prayer row + tile band, event strip ----
    double yb = H - 56 * u;
    const double salawatH = rowHeight(TextRole::Salawat, s, 10) * u;
    L.salawat = QRectF(sideCorner, yb - salawatH, W - 2 * sideCorner, salawatH);
    yb = L.salawat.top() - gap;
    if (in.prayersAvailable) {
        const double rowH = (roleSpec(TextRole::CellName).designPx * s * roleSpec(TextRole::CellName).bandEm() +
                             roleSpec(TextRole::CellTime).designPx * s * roleSpec(TextRole::CellTime).bandEm() + 40) * u;
        L.prayerRow = QRectF(sideWide, yb - rowH, W - 2 * sideWide, rowH);
        L.tileBand = QRectF(sideWide, L.prayerRow.top() - 14 * u - gap, W - 2 * sideWide, 14 * u);
        yb = L.tileBand.top() - gap;
    }
    if (in.hasEvent) {
        const double h = (2 * roleSpec(TextRole::EventDays).designPx * s * roleSpec(TextRole::EventTitle).bandEm() + 30) * u;
        L.eventStrip = QRectF(sideWide, yb - h, W - 2 * sideWide, h);
        yb = L.eventStrip.top() - gap;
    }

    // ---- the clock zone: everything left in between ----
    const double drift = kDriftAmplitude * u;
    L.clockZone = QRectF(sideWide, topEnd, W - 2 * sideWide, std::max(0.0, yb - topEnd));
    const double usable = std::max(0.0, L.clockZone.height() - 2 * drift);
    double nextH = 0.0;
    if (in.hasNext) nextH = ((roleSpec(TextRole::NextLabel).designPx + roleSpec(TextRole::Countdown).designPx + roleSpec(TextRole::NextName).designPx) * s * 1.3 + 36) * u;
    else if (!in.prayersAvailable) nextH = rowHeight(TextRole::Unavailable, s, 12) * u;
    const double clockH = std::max(0.0, usable - nextH - gap);
    const double zx = L.clockZone.left(), zw = L.clockZone.width(), zy = L.clockZone.top() + drift;
    L.clock = QRectF(zx + drift, zy, std::max(0.0, zw - 2 * drift), clockH);
    const double ny = zy + clockH + gap;
    if (in.hasNext) {
        L.nextBlock = QRectF(zx + drift, ny, std::max(0.0, zw - 2 * drift), nextH);
        const double lh = rowHeight(TextRole::NextLabel, s, 0) * u;
        const double ch = rowHeight(TextRole::Countdown, s, 24) * u;
        const double ph = rowHeight(TextRole::NextName, s, 12) * u;
        double yy = L.nextBlock.top();
        L.nextLabel = QRectF(L.nextBlock.left(), yy, L.nextBlock.width(), lh);
        yy += lh;
        L.countdown = QRectF(L.nextBlock.left(), yy, L.nextBlock.width(), std::min(ch, std::max(0.0, L.nextBlock.bottom() - yy - ph)));
        yy = L.countdown.bottom();
        L.nextPair = QRectF(L.nextBlock.left(), yy, L.nextBlock.width(), std::max(0.0, L.nextBlock.bottom() - yy));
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

    // ---- corner ornaments (78 design px), the top-right one yields to the logo ----
    const double c = 78 * u, off = 44 * u;
    L.corners[0] = QRectF(off, off, c, c);
    L.corners[1] = in.hasLogo ? QRectF() : QRectF(W - off - c, off, c, c);
    L.corners[2] = QRectF(off, H - off - c, c, c);
    L.corners[3] = QRectF(W - off - c, H - off - c, c, c);
    return L;
}

}  // namespace

double WallLayout::designPx(TextRole role) const {
    return roleSpec(role).designAt(role == TextRole::CellTime ? timesScale : textScale, role == TextRole::CellTime ? 0.0 : softFloorScale);
}

WallLayout layoutWith(const LayoutInput& in, const LayoutKnobs& knobs) {
    return layoutAt(in, knobs.s);   // the header's first commit: only s acts until the ladder lands
}

WallLayout computeLayout(const LayoutInput& in) {
    const double want = std::max(theme::kMinTextScale, std::min(theme::kMaxTextScale, in.textScale));
    const double u = theme::Metrics(in.size).unit();
    const double clockMin = kClockMinDesignPx * u;
    WallLayout best = layoutAt(in, want);
    if (best.clock.height() >= clockMin) return best;
    // the operator's text size would squeeze the clock: use the largest scale that leaves it its room (bisection on a monotone function)
    double lo = kLowestTextScale, hi = want;
    WallLayout floorLayout = layoutAt(in, lo);
    if (floorLayout.clock.height() < clockMin) return floorLayout;
    best = floorLayout;
    for (int i = 0; i < 14; ++i) {
        const double mid = (lo + hi) / 2;
        WallLayout l = layoutAt(in, mid);
        if (l.clock.height() >= clockMin) {
            lo = mid;
            best = std::move(l);
        } else {
            hi = mid;
        }
    }
    return best;
}

}  // namespace mithnah::wall
