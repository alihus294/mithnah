#include "wall/wall_painter.h"

#include <QLinearGradient>
#include <QPainter>
#include <QRadialGradient>

#include <algorithm>
#include <cmath>
#include <vector>

#include "text/text_layout.h"
#include "text/text_style.h"
#include "wall/ornaments.h"
#include "wall/wall_format.h"
#include "wall/wall_strings.h"

namespace mithnah::wall {

namespace {

constexpr double kPi = 3.14159265358979323846;   // M_PI is not defined by MinGW's <cmath> under strict -std=c++17

/// The halo behind the clock at its centre: a breath of the accent. More is a bright patch in a dark hall and takes contrast from the digits.
constexpr double kHaloAlpha = 0.12;

QColor withAlpha(QColor c, double a) {
    c.setAlphaF(std::max(0.0, std::min(1.0, a)));
    return c;
}

/// The area being repainted. QPainter::clipBoundingRect() is empty when nothing is clipped (an offscreen image), which is "everything".
QRectF dirtyRect(const QPainter* p) {
    const QRectF c = p->clipBoundingRect();
    if (!c.isEmpty()) return c;
    const QRect w = p->window();
    return QRectF(w);
}

QString rectKey(const QRectF& r) {
    return QStringLiteral("%1,%2,%3,%4").arg(r.x(), 0, 'f', 1).arg(r.y(), 0, 'f', 1).arg(r.width(), 0, 'f', 1).arg(r.height(), 0, 'f', 1);
}

}  // namespace

struct WallPainter::Run {
    text::LaidText laid;
    int px = 0;
    double w = 0;       ///< natural width of the line
    double inset = 0;   ///< horizontal ink inset of the line
};

void WallPainter::setLogo(const QImage& logo) {
    logo_ = logo;
    logoScaled_ = QImage();
    logoKey_.clear();
    backgroundKey_.clear();
}

void WallPainter::invalidate() {
    clockPlanKey_.clear();
    fitCache_.clear();
    background_ = QPixmap();
    backgroundKey_.clear();
    logoScaled_ = QImage();
    logoKey_.clear();
}

WallPainter::Run WallPainter::shape(const QString& s, TextRole, int px, const QColor& color) const {
    text::TextStyle st = text::uiStyle(px, color);
    st.align = Qt::AlignLeft;
    Run r;
    r.px = px;
    r.laid = text::layoutText(s, st, 100000.0, 1);
    r.w = r.laid.lineCount() > 0 ? r.laid.lineWidth(0) : 0.0;
    r.inset = r.laid.lineCount() > 0 ? r.laid.lineInset(0) : 0.0;
    return r;
}

int WallPainter::fitPx(const QString& s, TextRole role, double boxW, double boxH, double capScale) {
    const RoleSpec spec = roleSpec(role);
    const int maxPx = std::max(6, static_cast<int>(std::floor(std::min(designOf(role) * capScale * unit_, boxH / spec.bandEm()))));
    const QString key = QStringLiteral("%1|%2|%3|%4|%5|%6").arg(s).arg(static_cast<int>(role)).arg(boxW, 0, 'f', 1).arg(boxH, 0, 'f', 1).arg(maxPx).arg(capScale);
    const auto hit = fitCache_.constFind(key);
    if (hit != fitCache_.constEnd()) return hit.value();
    auto fits = [&](int px) {
        const Run r = shape(s, role, px, Qt::white);
        return r.w + 2 * r.inset <= boxW + 0.5;
    };
    int lo = std::max(6, static_cast<int>(maxPx * 0.3)), hi = maxPx;
    int best = lo;
    if (fits(hi)) {
        best = hi;
    } else if (fits(lo)) {
        while (lo < hi) {
            const int mid = lo + (hi - lo + 1) / 2;
            if (fits(mid)) lo = mid;
            else hi = mid - 1;
        }
        best = lo;
    }
    fitCache_.insert(key, best);
    return best;
}

double WallPainter::baselineFor(const QRectF& box, TextRole role, int px) const {
    const RoleSpec spec = roleSpec(role);
    return box.top() + (box.height() - spec.bandEm() * px) / 2.0 + spec.above * px;
}

double WallPainter::designOf(TextRole role) const {
    return layout_ ? layout_->designPx(role) : roleSpec(role).designAt(scale_);
}

void WallPainter::recordPx(TextRole role, int px) { pxDrawn_[static_cast<int>(role)].append(px); }

int WallPainter::lastPx(TextRole role) const {
    const QList<int> all = pxDrawn_.value(static_cast<int>(role));
    return all.isEmpty() ? -1 : *std::min_element(all.begin(), all.end());   // the smaller of the lines of one role (two warnings)
}

void WallPainter::note(const QString& what, const QRectF& ink, const QRectF& box) {
    if (!reportOverflow_ || ink.isEmpty()) return;
    inks_.append(qMakePair(what, ink));
    const QRectF tol = box.adjusted(-1.0, -1.0, 1.0, 1.0);
    if (!tol.contains(ink))
        overflows_ << QStringLiteral("%1: ink %2 outside box %3").arg(what.left(40), rectKey(ink), rectKey(box));
}

QRectF WallPainter::drawLine(QPainter* p, const QString& s, TextRole role, const QRectF& box, const QColor& color, Qt::Alignment align, double capScale) {
    if (s.isEmpty() || box.width() < 4 || box.height() < 4) return QRectF();
    const int px = fitPx(s, role, box.width(), box.height(), capScale);
    recordPx(role, px);
    const Run r = shape(s, role, px, color);
    double left;
    if (align & Qt::AlignLeft) left = box.left() + r.inset;
    else if (align & Qt::AlignRight) left = box.right() - r.inset - r.w;
    else left = box.center().x() - r.w / 2.0;
    const double base = baselineFor(box, role, px);
    const QPointF topLeft(left - r.inset, base - r.laid.geometry().baseline());
    r.laid.paint(p, topLeft);
    const QRectF ink = r.laid.inkBounds(0).translated(topLeft);
    note(s, ink, box);
    const RoleSpec spec = roleSpec(role);
    return QRectF(left, base - spec.above * px, r.w, spec.bandEm() * px);
}

// ---- background -------------------------------------------------------------------------------------------------------------

void WallPainter::ensureBackground(const WallState& s, const WallLayout& L, const theme::Palette& pal, double textScale) {
    const ClockPlan plan = clockPlan(L, s.twelveHour, textScale);
    const QString key = QStringLiteral("%1x%2|%3|%4|%5|%6|%7")
                            .arg(L.size.width()).arg(L.size.height()).arg(pal.bgBase.name(), rectKey(L.clockZone), rectKey(L.masthead))
                            .arg(static_cast<int>(L.corners[1].isEmpty())).arg(static_cast<int>(L.unavailable.isEmpty()))
                            + QLatin1Char('|') + rectKey(plan.arch);
    if (!background_.isNull() && key == backgroundKey_) return;
    background_ = QPixmap(L.size);
    QPainter p(&background_);
    p.setRenderHint(QPainter::Antialiasing, true);
    QLinearGradient g(0, 0, 0, L.size.height());
    g.setColorAt(0, pal.bgAlt);
    g.setColorAt(1, pal.bgInset);
    p.fillRect(QRectF(QPointF(0, 0), QSizeF(L.size)), g);

    // eight-pointed star lattice, hairline (the old StarPatternBg at 5 %)
    const double cell = std::max(48.0, std::min(L.size.width(), L.size.height()) / 9.0);
    p.setPen(QPen(withAlpha(pal.accent, 0.07), std::max(1.0, cell / 70.0)));
    p.setBrush(Qt::NoBrush);
    for (double cy = cell / 2; cy < L.size.height() + cell; cy += cell)
        for (double cx = cell / 2; cx < L.size.width() + cell; cx += cell) ornament::starOutline(&p, QPointF(cx, cy), cell * 0.38 * 1.414 / 1.2);

    // two frames
    p.setPen(QPen(pal.hairline, std::max(1.5, L.unit * 2.0)));
    p.drawRoundedRect(L.frameOuter, 14 * L.unit, 14 * L.unit);
    p.setPen(QPen(pal.hairlineFaint, std::max(1.0, L.unit * 1.5)));
    p.drawRoundedRect(L.frameInner, 10 * L.unit, 10 * L.unit);

    // corners
    for (int i = 0; i < 4; ++i)
        if (!L.corners[i].isEmpty()) ornament::corner(&p, L.corners[i], i, withAlpha(pal.accent, 0.55), withAlpha(pal.accent, 0.5));

    // the halo and the mihrab behind the clock
    if (!L.clockZone.isEmpty()) {
        const QPointF c = L.clockZone.center();
        const double rad = std::min(L.clockZone.width(), L.clockZone.height() * 1.6) * 0.5;
        QRadialGradient halo(c, rad);
        halo.setColorAt(0, withAlpha(pal.accentGlow, kHaloAlpha));
        halo.setColorAt(1, withAlpha(pal.accentGlow, 0.0));
        p.setPen(Qt::NoPen);
        p.setBrush(halo);
        p.drawEllipse(c, rad, rad);
        // no arch behind the sentence that says the prayers are not available: text does not stand on a drawn line (row 22, ruling 772)
        if (!plan.arch.isEmpty()) ornament::mihrab(&p, plan.arch, plan.rise, L.unit, withAlpha(pal.accent, 0.40));
    }
    // the masthead's rules and stars
    ornament::fadingRule(&p, L.ruleStart, withAlpha(pal.accent, 0.7), false);
    ornament::fadingRule(&p, L.ruleEnd, withAlpha(pal.accent, 0.7), true);
    ornament::star(&p, L.starStart.adjusted(L.starStart.width() * 0.2, L.starStart.height() * 0.2, -L.starStart.width() * 0.2, -L.starStart.height() * 0.2), withAlpha(pal.accent, 0.7));
    ornament::star(&p, L.starEnd.adjusted(L.starEnd.width() * 0.2, L.starEnd.height() * 0.2, -L.starEnd.width() * 0.2, -L.starEnd.height() * 0.2), withAlpha(pal.accent, 0.7));
    p.end();
    backgroundKey_ = key;
}

// ---- parts ------------------------------------------------------------------------------------------------------------------

void WallPainter::warningLine(QPainter* p, const QRectF& box, const QString& text, const QColor& textColor, LineMark mark, const theme::Palette& pal) {
    if (box.isEmpty()) return;
    const bool caution = mark == LineMark::Caution;   // a triangle that is not an alarm: the warning colour (accent), not red
    const bool triangle = mark == LineMark::Triangle || caution;
    const bool marked = mark != LineMark::None;
    const double iconW = marked ? std::min(box.height() * 0.62, 44 * unit_) : 0.0;
    const double gap = marked ? 10 * unit_ : 0.0;
    if (triangle) {
        p->setPen(Qt::NoPen);
        p->setBrush(withAlpha(caution ? pal.noticeFill : pal.danger, 0.28));   // row 25: the notice's band is a fixed token, not the occasion's accent
        p->drawRoundedRect(box, box.height() / 2, box.height() / 2);
    }
    const double avail = box.width() - iconW - gap - (triangle ? 2 * box.height() * 0.5 : 0);
    const int px = fitPx(text, TextRole::Warning, avail, box.height(), 1.0);
    recordPx(TextRole::Warning, px);
    warningTexts_ << text;
    const Run r = shape(text, TextRole::Warning, px, textColor);
    const double total = iconW + gap + r.w;
    const double left = box.center().x() - total / 2;
    const QRectF icon(left + total - iconW, box.center().y() - iconW / 2, iconW, iconW);   // the start (right) side in RTL
    if (triangle) ornament::warningTriangle(p, icon, caution ? pal.noticeText : pal.dangerText, caution ? pal.bgBase : pal.danger);   // the mark must be seen on its fill: dark on the light gold (accent on accentBright was 1.26:1)
    else if (marked) ornament::pin(p, QRectF(icon.center().x() - iconW * 0.3, icon.top(), iconW * 0.6, iconW), pal.noticeFill);   // row 25: the pin does not follow the occasion either
    const double base = baselineFor(box, TextRole::Warning, px);
    const QPointF topLeft(left - r.inset, base - r.laid.geometry().baseline());
    r.laid.paint(p, topLeft);
    note(text, r.laid.inkBounds(0).translated(topLeft), box);
}

void WallPainter::paintMasthead(QPainter* p, const WallState& s, const WallLayout& L, const theme::Palette& pal) {
    const QRectF clip = dirtyRect(p);
    if (clip.intersects(L.masthead)) drawLine(p, s.mosqueName, TextRole::Masthead, L.mastheadTitle, pal.textPrimary);
    if (!L.location.isEmpty() && clip.intersects(L.location)) drawLine(p, s.locationName, TextRole::Location, L.location, pal.textSecondary);
    // the rows in the layout's order (row 24, ruling 834): the time's row first, since it is the room's, then the shared notice row, then the default location
    if (!L.timeWarning.isEmpty() && clip.intersects(L.timeWarning))
        warningLine(p, L.timeWarning, s.timeWarning == TimeWarning::ClockUnset && !phonePaired_ ? strings::clockUnsetWarningNoPhone() : timeWarningText(s.timeWarning),
                    pal.dangerText, LineMark::Triangle, pal);
    if (!L.restoreWarning.isEmpty() && clip.intersects(L.restoreWarning)) {   // the one shared notice row: the first of what is due (noticeRowFor)
        switch (noticeRowFor(s)) {
            case NoticeRow::RestoreIncomplete: warningLine(p, L.restoreWarning, strings::restoreIncomplete(), pal.dangerText, LineMark::Triangle, pal); break;
            // the operator's matter, the prayer times are sound: the warning colour of the default-location line, with the triangle (ruling 817)
            case NoticeRow::SecurityFile: warningLine(p, L.restoreWarning, strings::securityFile(), pal.noticeText, LineMark::Caution, pal); break;
            case NoticeRow::RestoreWarning: warningLine(p, L.restoreWarning, strings::restoreWarning(), pal.dangerText, LineMark::Triangle, pal); break;
            // the last update: nothing is wrong, so a calm colour, no triangle and no pin
            case NoticeRow::RolledBack: warningLine(p, L.restoreWarning, strings::updateRolledBack(), pal.textSecondary, LineMark::None, pal); break;
            case NoticeRow::Updated: warningLine(p, L.restoreWarning, strings::updateDone(), pal.textSecondary, LineMark::None, pal); break;
            case NoticeRow::None: break;
        }
    }
    if (!L.defaultWarning.isEmpty() && clip.intersects(L.defaultWarning)) warningLine(p, L.defaultWarning, strings::defaultLocationWarning(), pal.noticeText, LineMark::Pin, pal);
}

void WallPainter::paintDates(QPainter* p, const WallState& s, const WallLayout& L, const theme::Palette& pal) {
    if (!dirtyRect(p).intersects(L.dates) || L.dates.isEmpty()) return;
    if (s.hijri.isEmpty() && s.gregorian.isEmpty()) return;   // the clock is not set: no dates, and no dot between them
    const double dot = 8 * unit_, gap = 22 * unit_;
    const double halfW = (L.dates.width() - 2 * gap) / 2;
    const QRectF right(L.dates.center().x() + gap, L.dates.top(), halfW, L.dates.height());      // the Hijri date starts on the right
    const QRectF left(L.dates.left(), L.dates.top(), halfW, L.dates.height());
    const int px = std::min(s.hijri.isEmpty() ? 1000 : fitPx(s.hijri, TextRole::Dates, right.width(), right.height(), 1.0),
                            fitPx(s.gregorian, TextRole::Dates, left.width(), left.height(), 1.0));
    auto put = [&](const QString& str, const QRectF& box, bool alignLeftEdge, const QColor& col) {
        if (str.isEmpty()) return;
        const Run r = shape(str, TextRole::Dates, px, col);
        recordPx(TextRole::Dates, px);
        const double x = alignLeftEdge ? box.left() + r.inset : box.right() - r.inset - r.w;
        const double base = baselineFor(box, TextRole::Dates, px);
        const QPointF tl(x - r.inset, base - r.laid.geometry().baseline());
        r.laid.paint(p, tl);
        note(str, r.laid.inkBounds(0).translated(tl), box);
    };
    put(s.hijri, right, true, pal.accentBrightText);   // B13: text in the accent uses the text token
    put(s.gregorian, left, false, pal.textSecondary);
    p->setPen(Qt::NoPen);
    p->setBrush(withAlpha(pal.accent, 0.8));
    p->setRenderHint(QPainter::Antialiasing, true);
    p->drawEllipse(L.dates.center(), dot / 2, dot / 2);
}

QChar WallPainter::widestDigit() const {
    QChar widest(0x0660);
    double widestW = 0;
    for (int d = 0; d < 10; ++d) {
        const Run r = shape(QString(QChar(0x0660 + d)), TextRole::Clock, 100, Qt::white);
        if (r.w > widestW) {
            widestW = r.w;
            widest = QChar(0x0660 + d);
        }
    }
    return widest;
}

namespace {

/// The space at each side of the clock's colon (M-G2 B14): spacing alone, between three runs, never a space character inside the time.
constexpr double kColonSpaceEm = 0.12;
/// The clock's suffix: its size, and the clear space from its ink to the ink of the hours.
constexpr double kClockSuffixEm = 0.30, kClockSuffixGapEm = 0.10;
/// The arch: its rise in parts of half its width, and the room between its inner line and the digits at the worst place of the drift.
constexpr double kArchRise = 0.17, kArchClearDesignPx = 6;
/// The digits stay at least this many times the five times' size; where the arch would make them smaller there is no arch.
constexpr double kClockOverTimes = 1.3;
/// Between the next time's name and the rest of the large line.
constexpr double kNextNameGapEm = 0.28;

/// The largest px in [lo, hi] whose width fits `w`, given the width grows with px.
template <class Width>
int largestFitting(int lo, int hi, double w, Width width) {
    if (width(hi) <= w) return hi;
    if (width(lo) > w) return lo;
    while (lo < hi) {
        const int mid = lo + (hi - lo + 1) / 2;
        if (width(mid) <= w) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

}  // namespace

double WallPainter::clockGroupWidth(int px, bool withSuffix) const {
    const QChar w = widestDigit();
    const Run h = shape(QString(w) + w, TextRole::Clock, px, Qt::white);
    const Run c = shape(QStringLiteral(":"), TextRole::Clock, px, Qt::white);
    double width = h.inset + h.w + c.w + h.w + 2 * kColonSpaceEm * px + h.inset;   // hours and minutes are each the widest pair
    if (withSuffix) {
        const int sp = std::max(6, static_cast<int>(px * kClockSuffixEm));
        const Run a = shape(strings::amSuffix(), TextRole::Clock, sp, Qt::white);
        const Run m = shape(strings::pmSuffix(), TextRole::Clock, sp, Qt::white);
        width += (kClockSuffixGapEm + 0.04) * px + std::max(a.w, m.w);
    }
    return width;
}

WallPainter::ClockPlan WallPainter::clockPlan(const WallLayout& L, bool withSuffix, double textScale) {
    const QString key = QStringLiteral("%1|%2|%3|%4|%5|%6").arg(rectKey(L.clock), rectKey(L.nextBlock)).arg(withSuffix).arg(textScale).arg(unit_).arg(designOf(TextRole::CellTime)) + (L.unavailable.isEmpty() ? QStringLiteral("|a") : QStringLiteral("|u"));
    if (key == clockPlanKey_) return clockPlan_;
    const RoleSpec spec = roleSpec(TextRole::Clock);
    double tallest = 0;   // the highest ink of the ten digits, in em: what the arch has to clear
    for (int d = 0; d < 10; ++d) {
        const Run r = shape(QString(QChar(0x0660 + d)), TextRole::Clock, 200, Qt::white);
        tallest = std::max(tallest, (r.laid.geometry().baseline() - r.laid.inkBounds(0).top()) / 200.0);
    }
    // the clock's cap is the operator's setting S, not the secondary scale s (M-G2 D1): the box decides the rest
    const int maxPx = std::max(8, static_cast<int>(std::floor(std::min(spec.designAt(textScale) * unit_, L.clock.height() / spec.bandEm()))));
    const int minPx = std::max(8, maxPx / 4);
    const double drift = kDriftAmplitude * unit_;
    // the apex may use most of the gap under the date line, never its row
    const double top = L.clockZone.top() - std::min(8 * unit_, std::max(0.0, L.clockZone.top() - L.dates.bottom() - 2 * unit_));
    const double lowest = L.clock.bottom();
    auto halfArch = [&](int px) { return clockGroupWidth(px, withSuffix) / 2 + drift + (ornament::kArchInsetDesignPx + kArchClearDesignPx) * unit_; };
    // the highest place the digits' ink may have at rest: under the inner line at the group's corner, drift and clearance kept
    auto ceiling = [&](int px, double half) {
        const double inner = half - ornament::kArchInsetDesignPx * unit_;
        return top + ornament::kArchInsetDesignPx * unit_ + ornament::archDepth(inner, kArchRise * half, clockGroupWidth(px, withSuffix) / 2 + drift) +
               drift + kArchClearDesignPx * unit_;
    };
    auto underArch = [&](int px) {
        const double half = halfArch(px);
        return 2 * half <= L.clockZone.width() && lowest - (spec.below + tallest) * px >= ceiling(px, half);
    };
    ClockPlan plan;
    if (L.unavailable.isEmpty() && underArch(minPx)) {
        int lo = minPx, hi = maxPx;
        while (lo < hi) {
            const int mid = lo + (hi - lo + 1) / 2;
            if (underArch(mid)) lo = mid;
            else hi = mid - 1;
        }
        if (L.cellCount == 0 || lo >= kClockOverTimes * designOf(TextRole::CellTime) * unit_) {
            const double half = halfArch(lo), cx = L.clock.center().x();
            // the feet stop where the still pill below begins: no line behind it, and none behind its text
            const double feet = L.nextBlock.isEmpty() ? L.clockZone.bottom() - drift : L.nextBlock.top() + 2 * unit_;
            plan.px = lo;
            plan.rise = kArchRise * half;
            plan.arch = QRectF(cx - half, top, 2 * half, feet - top);
            const double spare = lowest - (spec.below + tallest) * lo - ceiling(lo, half);   // the digits stand halfway between the arch and the pill
            plan.baseline = lowest - spec.below * lo - spare / 2;
        }
    }
    if (plan.px == 0) {
        plan.px = largestFitting(minPx, maxPx, L.clock.width(), [&](int px) { return clockGroupWidth(px, withSuffix); });
        plan.baseline = baselineFor(L.clock, TextRole::Clock, plan.px);
    }
    clockPlanKey_ = key;
    clockPlan_ = plan;
    return plan;
}

int WallPainter::referenceCellPx(const QRectF& box, bool withSuffix) {
    const RoleSpec spec = roleSpec(TextRole::CellTime);
    const int maxPx = std::max(6, static_cast<int>(std::floor(std::min(designOf(TextRole::CellTime) * unit_, box.height() / spec.bandEm()))));
    const QString key = QStringLiteral("cells|%1|%2|%3|%4").arg(box.width(), 0, 'f', 1).arg(box.height(), 0, 'f', 1).arg(maxPx).arg(withSuffix);
    const auto hit = fitCache_.constFind(key);
    if (hit != fitCache_.constEnd()) return hit.value();
    const QChar w = widestDigit();
    const QString ref = QString(w) + w + QLatin1Char(':') + w + w;
    auto groupW = [&](int px) {
        const Run t = shape(ref, TextRole::CellTime, px, Qt::white);
        double width = t.w + 2 * t.inset;
        if (withSuffix) {   // the suffix is its own run at 0.6 of the digits (rule R7)
            const int sp = std::max(6, static_cast<int>(std::lround(px * 0.6)));
            const Run a = shape(strings::amSuffix(), TextRole::CellTime, sp, Qt::white);
            const Run m = shape(strings::pmSuffix(), TextRole::CellTime, sp, Qt::white);
            width += px * 0.14 + std::max(a.w, m.w);
        }
        return width;
    };
    const int best = largestFitting(std::max(6, maxPx / 4), maxPx, box.width(), groupW);
    fitCache_.insert(key, best);
    return best;
}

void WallPainter::paintClockZone(QPainter* p, const WallState& s, const WallLayout& L, const theme::Palette& pal, double textScale) {
    if (L.clockZone.isEmpty() || !dirtyRect(p).intersects(L.clockZone)) return;
    const QRectF clip = dirtyRect(p);   // the screen's own frame: the large line and the sentence stand still
    // clock: the digits and their suffix alone drift, inside the arch (burn-in)
    p->save();
    p->translate(s.drift.x() * unit_, s.drift.y() * unit_);
    if (!L.clock.isEmpty() && dirtyRect(p).intersects(L.clock)) {
        const ClockPlan plan = clockPlan(L, s.twelveHour, textScale);
        const int px = plan.px;
        const QColor digitColour = pal.textPrimary;
        recordPx(TextRole::Clock, px);
        // three runs placed left to right as the digits read (B14): hours, colon, minutes; no space characters inside the string (they would reorder the
        // digit runs at the paragraph's RTL level, and ١٠:٠٠ would show as 00:10)
        const int at = s.clockTime.indexOf(QLatin1Char(':'));
        std::vector<Run> runs;   // Run holds a text::LaidText, which moves and never copies: a std::vector, filled by moves (QVector would copy on growth)
        runs.reserve(3);
        QStringList texts;
        if (at > 0 && at < s.clockTime.size() - 1) {
            const QColor colon = colon_ == ClockColon::SpacedDim ? withAlpha(pal.accentText, 0.7) : digitColour;
            texts << s.clockTime.left(at) << QStringLiteral(":") << s.clockTime.mid(at + 1);
            runs.push_back(shape(texts[0], TextRole::Clock, px, digitColour));
            runs.push_back(shape(texts[1], TextRole::Clock, px, colon));
            runs.push_back(shape(texts[2], TextRole::Clock, px, digitColour));
        } else {
            texts << s.clockTime;
            runs.push_back(shape(s.clockTime, TextRole::Clock, px, digitColour));
        }
        const int count = static_cast<int>(runs.size());
        const double space = count == 3 ? kColonSpaceEm * px : 0.0;
        double total = 0;
        for (const Run& r : runs) total += r.w;
        total += 2 * space;
        Run suffix;
        const bool hasSuffix = !s.clockSuffix.isEmpty();
        // the suffix is placed by its ink: close to the ink of the hours, whatever digit they start with, and standing on the digits' line (the bowl of ص and
        // the tail of م hang below a letter's own baseline, which at this size reads as a letter that has slipped)
        QRectF suffixInk, hoursInk;
        double hoursLead = 0;   // from the hours' left edge to their ink
        const double gap = kClockSuffixGapEm * px;
        if (hasSuffix) {
            suffix = shape(s.clockSuffix, TextRole::Clock, std::max(6, static_cast<int>(px * kClockSuffixEm)), pal.accentBrightText);
            suffixInk = suffix.laid.inkBounds(0);
            hoursInk = runs[0].laid.inkBounds(0);
            hoursLead = hoursInk.left() - runs[0].inset;
            total += gap + suffixInk.width() - hoursLead;
        }
        const double leftX = L.clock.center().x() - total / 2;
        const double base = plan.baseline;
        double x = leftX;
        if (hasSuffix) {   // the suffix follows the digits in reading order, which is to their left
            const QPointF tl(x - suffixInk.left(), base - suffixInk.bottom());
            suffix.laid.paint(p, tl);
            suffixInk_ = suffixInk.translated(tl);
            note(s.clockSuffix, suffixInk_, L.clock);
            x += suffixInk.width() + gap - hoursLead;
        }
        for (int i = 0; i < count; ++i) {
            const Run& r = runs[static_cast<std::size_t>(i)];
            const QPointF tl(x - r.inset, base - r.laid.geometry().baseline());
            r.laid.paint(p, tl);
            const QRectF ink = r.laid.inkBounds(0).translated(tl);
            note(texts[i], ink, L.clock);
            if (count == 3) clockRuns_ << ink;
            x += r.w + space;
        }
    }
    p->restore();
    // next prayer
    if (!L.nextBlock.isEmpty() && clip.intersects(L.nextBlock)) {
        paintNextLine(p, s, L, pal, textScale);
    } else if (!L.unavailable.isEmpty() && clip.intersects(L.unavailable)) {
        drawLine(p, prayersMissingText(s.prayers), TextRole::Unavailable, L.unavailable, pal.textMuted);
    }
}

QRectF WallPainter::nextLinePill(const WallState& s, const WallLayout& L, double textScale, int* pxOut) {
    const QRectF box = L.nextBlock.adjusted(0, 2 * unit_, 0, -2 * unit_);
    const double pad = std::max(30 * unit_, box.height() * 0.34);   // the pill's round ends stay clear of the text
    // sized for the longest line too, so the size does not change with the minute or the name
    static const QString longest = strings::prayerFullName(QStringLiteral("midnight")) + QLatin1Char(' ') + strings::countdownPrefix() + QLatin1Char(' ') +
                                   countdownText((10 * 60 + 59) * 60000LL);
    const QString whole = s.nextName.isEmpty() ? s.countdown : s.nextName + QLatin1Char(' ') + s.countdown;
    const double avail = box.width() - 2 * pad;
    const int px = std::min(fitPx(whole, TextRole::NextLine, avail, box.height(), 1.0), fitPx(longest, TextRole::NextLine, avail, box.height(), 1.0));
    double total = shape(s.countdown, TextRole::NextLine, px, Qt::white).w;
    if (!s.nextName.isEmpty()) total += kNextNameGapEm * px + shape(s.nextName, TextRole::NextLine, px, Qt::white).w;
    if (pxOut) *pxOut = px;
    // the feet of the arch come down on the straight part of the pill's top edge: beside a short line («الفجر بعد ٧ دقائق») they hung in the air
    const QRectF arch = clockPlan(L, s.twelveHour, textScale).arch;
    const double width = std::max(total + 2 * pad, arch.isEmpty() ? 0.0 : std::min(box.width(), arch.width() + box.height()));
    return QRectF(box.center().x() - width / 2, box.top(), width, box.height());
}

QRectF WallPainter::clockArea(const WallState& s, const WallLayout& L, double textScale) {
    if (L.clock.isEmpty()) return QRectF();
    useLayout(L);
    const double w = clockGroupWidth(clockPlan(L, s.twelveHour, textScale).px, s.twelveHour) + 16 * unit_;
    layout_ = nullptr;
    return QRectF(L.clock.center().x() - w / 2, L.clock.top(), w, L.clock.height());
}

QRectF WallPainter::nextLineArea(const WallState& s, const WallLayout& L, double textScale) {
    if (L.nextBlock.isEmpty()) return L.unavailable;
    if (s.countdown.isEmpty()) return QRectF();
    useLayout(L);
    const QRectF pill = nextLinePill(s, L, textScale, nullptr);
    layout_ = nullptr;
    return pill;
}

void WallPainter::paintNextLine(QPainter* p, const WallState& s, const WallLayout& L, const theme::Palette& pal, double textScale) {
    if (s.countdown.isEmpty()) return;
    int px = 0;
    const QRectF pill = nextLinePill(s, L, textScale, &px);
    recordPx(TextRole::NextLine, px);
    const Run rest = shape(s.countdown, TextRole::NextLine, px, pal.textPrimary);
    Run name;
    double total = rest.w;
    const double gap = kNextNameGapEm * px;
    if (!s.nextName.isEmpty()) {
        name = shape(s.nextName, TextRole::NextLine, px, pal.accentBrightText);
        total += gap + name.w;
    }
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setPen(QPen(pal.hairlineBright, std::max(1.5, unit_ * 2)));
    p->setBrush(withAlpha(pal.bgSurface, 0.55));
    p->drawRoundedRect(pill, pill.height() / 2, pill.height() / 2);
    const double base = baselineFor(pill, TextRole::NextLine, px);
    const double left = pill.center().x() - total / 2;   // the name starts on the right, the rest follows to its left
    const QPointF restTl(left - rest.inset, base - rest.laid.geometry().baseline());
    rest.laid.paint(p, restTl);
    note(s.countdown, rest.laid.inkBounds(0).translated(restTl), pill);
    if (!s.nextName.isEmpty()) {
        const QPointF nameTl(left + rest.w + gap - name.inset, base - name.laid.geometry().baseline());
        name.laid.paint(p, nameTl);
        note(s.nextName, name.laid.inkBounds(0).translated(nameTl), pill);
    }
}

void WallPainter::paintEventStrip(QPainter* p, const WallState& s, const WallLayout& L, const theme::Palette& pal, double) {
    if (!s.hasEvent || L.eventStrip.isEmpty() || !dirtyRect(p).intersects(L.eventStrip)) return;
    const QRectF strip = L.eventStrip;
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setPen(QPen(withAlpha(pal.accent, s.event.today ? 0.55 : 0.35), std::max(1.5, unit_ * 2)));
    p->setBrush(withAlpha(pal.bgSurface, s.event.today ? 0.75 : 0.55));
    p->drawRoundedRect(strip, 22 * unit_, 22 * unit_);
    const double pad = 28 * unit_, gap = 18 * unit_;
    const QRectF inner = strip.adjusted(pad, 8 * unit_, -pad, -8 * unit_);

    auto markDiameter = [&](int px) { return px * 0.62; };
    auto paintTitle = [&](const QString& title, bool honorific, const QRectF& box, const QColor& col, bool alignRightEdge) {
        // title (+ the circled ع of the honorific rule to its end side, which is the left in RTL)
        const double reserve = honorific ? gap + 0.62 * designOf(TextRole::EventTitle) * unit_ : 0.0;
        const int px = fitPx(title, TextRole::EventTitle, box.width() - reserve, box.height(), 1.0);
        const Run r = shape(title, TextRole::EventTitle, px, col);
        recordPx(TextRole::EventTitle, px);
        const double d = markDiameter(px);
        const double total = r.w + (honorific ? gap + d : 0);
        const double rightEdge = alignRightEdge ? box.right() : box.center().x() + total / 2;
        const double base = baselineFor(box, TextRole::EventTitle, px);
        const QPointF tl(rightEdge - r.w - r.inset, base - r.laid.geometry().baseline());
        r.laid.paint(p, tl);
        note(title, r.laid.inkBounds(0).translated(tl), box);
        if (honorific) {
            const QRectF circle(rightEdge - r.w - gap - d, base - r.laid.geometry().ascent * 0.55 - d / 2 + d * 0.1, d, d);
            p->setPen(QPen(pal.accent, std::max(1.2, unit_ * 1.6)));
            p->setBrush(Qt::NoBrush);
            p->drawEllipse(circle);
            const int mpx = std::max(6, static_cast<int>(d * 0.72));
            const Run m = shape(QString(QChar(0x0639)), TextRole::EventTitle, mpx, pal.accentText);   // ع: a letter, so the text token (B13)
            const QPointF mtl(circle.center().x() - m.w / 2 - m.inset, circle.center().y() + mpx * 0.28 - m.laid.geometry().baseline());
            m.laid.paint(p, mtl);
        }
    };

    {   // one line: the kind of today's event, or the days left to an upcoming one, then the title
        const QString& leadText = s.event.today ? s.event.kind : s.event.daysLabel;
        const TextRole leadRole = s.event.today ? TextRole::EventKind : TextRole::EventDays;
        const int kpx = fitPx(leadText, leadRole, inner.width() * 0.2, inner.height(), 1.0);
        const Run kind = shape(leadText, leadRole, kpx, pal.accentBrightText);
        recordPx(leadRole, kpx);
        const double dotD = 12 * unit_, sepW = 2 * unit_;
        const double lead = dotD + gap + kind.w + gap + sepW + gap;
        const QRectF titleBox(inner.left(), inner.top(), std::max(10.0, inner.width() - lead), inner.height());
        // measure the title to centre the whole group
        const double reserve = s.event.honorific ? gap + 0.62 * designOf(TextRole::EventTitle) * unit_ : 0.0;
        const int tpx = fitPx(s.event.title, TextRole::EventTitle, titleBox.width() - reserve, inner.height(), 1.0);
        const Run tr = shape(s.event.title, TextRole::EventTitle, tpx, pal.textPrimary);
        const double totalW = lead + tr.w + (s.event.honorific ? gap + markDiameter(tpx) : 0);
        const double rightEdge = inner.center().x() + totalW / 2;
        double x = rightEdge;
        p->setPen(Qt::NoPen);
        p->setBrush(pal.accentBright);
        p->drawEllipse(QPointF(x - dotD / 2, inner.center().y()), dotD / 2, dotD / 2);
        x -= dotD + gap;
        const double kbase = baselineFor(inner, leadRole, kpx);
        const QPointF ktl(x - kind.w - kind.inset, kbase - kind.laid.geometry().baseline());
        kind.laid.paint(p, ktl);
        note(leadText, kind.laid.inkBounds(0).translated(ktl), inner);
        x -= kind.w + gap;
        p->fillRect(QRectF(x - sepW, inner.top() + inner.height() * 0.2, sepW, inner.height() * 0.6), withAlpha(pal.accent, 0.6));
        x -= sepW + gap;
        paintTitle(s.event.title, s.event.honorific, QRectF(inner.left(), inner.top(), x - inner.left(), inner.height()), pal.textPrimary, true);
    }
}

void WallPainter::paintRow(QPainter* p, const WallState& s, const WallLayout& L, const theme::Palette& pal, double) {
    // cull by what is painted, not by the boxes: the next cell's glow reaches past its cell (into the strip's repaint margin once the tile band yields)
    const double halo = kRowHaloDesignPx * unit_;
    if (L.cellCount <= 0 || !dirtyRect(p).intersects(L.prayerRow.adjusted(-halo, -halo, halo, halo))) return;
    const int n = std::min(s.cells.size(), L.cells.size());
    if (n <= 0) return;
    p->setRenderHint(QPainter::Antialiasing, true);
    // M-G2 D3: every cell has the same boxes, the name's band over the time's, with the cell's padding left over split between them; the five names share one
    // size (the smallest any of them needs, as the two dates do) and the five times another, from one reference fit of «٠٠:٠٠» and its suffix
    // The boxes are sized once, from the first cell: the layout makes the five cells equal (one width cw, the row's height; wall_layout.cpp, "prayer cells").
    const QRectF first = L.cells[0].adjusted(10 * unit_, 14 * unit_, -10 * unit_, -14 * unit_);
    const double nameBand = designOf(TextRole::CellName) * roleSpec(TextRole::CellName).bandEm() * unit_;
    const double timeBand = designOf(TextRole::CellTime) * roleSpec(TextRole::CellTime).bandEm() * unit_;
    const double spare = first.height() - nameBand - timeBand;
    // the layout reserves both bands (and 12 design px more), so `spare` is not negative; if a cell were ever shorter than both, the time keeps its band
    // and the name takes what is left (B8: the times first)
    const double nameH = spare >= 0 ? nameBand + spare / 2 : std::max(0.0, first.height() - timeBand);
    const bool names = nameH >= 4;   // drawLine's own limit for a box: below it the names are left out rather than drawn out of their box
    int namePx = 1000;
    QStringList labels;
    bool suffixed = false;
    for (int i = 0; i < n; ++i) {
        labels << s.cells[i].name;
        if (names && !labels[i].isEmpty() && s.cells[i].key != QLatin1String("midnight")) namePx = std::min(namePx, fitPx(labels[i], TextRole::CellName, first.width(), nameH, 1.0));
        suffixed = suffixed || !s.cells[i].suffix.isEmpty();
    }
    for (int i = 0; i < n && names; ++i) {   // the night takes its full name only where that makes no name smaller (G11)
        if (labels[i].isEmpty() || s.cells[i].key != QLatin1String("midnight")) continue;
        if (fitPx(labels[i], TextRole::CellName, first.width(), nameH, 1.0) < namePx) labels[i] = strings::prayerName(s.cells[i].key);
        namePx = std::min(namePx, fitPx(labels[i], TextRole::CellName, first.width(), nameH, 1.0));
    }
    const int timePx = referenceCellPx(QRectF(first.left(), first.top() + nameH, first.width(), first.height() - nameH), suffixed);
    const int suffixPx = std::max(6, static_cast<int>(std::lround(timePx * 0.6)));   // rule R7: the suffix at 0.6 of the digits
    for (int i = 0; i < n; ++i) {
        const PrayerCell& c = s.cells[i];
        const QRectF cell = L.cells[i];
        if (!dirtyRect(p).intersects(cell.adjusted(-halo, -halo, halo, halo))) continue;
        if (c.next) {
            QRadialGradient glow(cell.center(), cell.width() * 0.7);
            glow.setColorAt(0, withAlpha(pal.accentGlow, 0.55));
            glow.setColorAt(1, withAlpha(pal.accentGlow, 0.0));
            p->setPen(Qt::NoPen);
            p->setBrush(glow);
            p->drawRoundedRect(cell.adjusted(-8 * unit_, -8 * unit_, 8 * unit_, 8 * unit_), 24 * unit_, 24 * unit_);
        }
        p->setPen(QPen(c.next ? pal.accentBright : withAlpha(pal.accent, 0.35), c.next ? std::max(2.5, unit_ * 3.5) : std::max(1.5, unit_ * 2)));
        p->setBrush(c.next ? withAlpha(pal.bgRaised, 0.85) : withAlpha(pal.bgSurface, 0.6));
        p->drawRoundedRect(cell, 20 * unit_, 20 * unit_);
        if (c.next) ornament::star(p, QRectF(cell.right() - 38 * unit_, cell.top() + 12 * unit_, 26 * unit_, 26 * unit_), withAlpha(pal.accentBright, 0.9));
        const QRectF inner = cell.adjusted(10 * unit_, 14 * unit_, -10 * unit_, -14 * unit_);
        const QRectF nameBox(inner.left(), inner.top(), inner.width(), nameH);
        const QRectF timeBox(inner.left(), inner.top() + nameH, inner.width(), inner.height() - nameH);
        if (names && !labels[i].isEmpty()) {
            const Run r = shape(labels[i], TextRole::CellName, namePx, c.next ? pal.textPrimary : pal.textSecondary);   // the gold on this lit cell read under 7:1; its frame, star and glow mark it
            recordPx(TextRole::CellName, namePx);
            const double left = nameBox.center().x() - r.w / 2.0;
            const QPointF tl(left - r.inset, baselineFor(nameBox, TextRole::CellName, namePx) - r.laid.geometry().baseline());
            r.laid.paint(p, tl);
            note(labels[i], r.laid.inkBounds(0).translated(tl), nameBox);
        }
        // the time: its digits and, with the 12 h clock, the suffix as its own run on the same baseline, to their left (it follows them in reading order)
        const QString digits = c.digits.isEmpty() ? c.time : c.digits;
        if (digits.isEmpty()) continue;
        const Run d = shape(digits, TextRole::CellTime, timePx, pal.textPrimary);
        recordPx(TextRole::CellTime, timePx);
        const bool hasSuffix = !c.suffix.isEmpty() && !c.digits.isEmpty();
        const double gap = timePx * 0.14;
        Run x;
        double total = d.w;
        if (hasSuffix) {
            x = shape(c.suffix, TextRole::CellTime, suffixPx, pal.textPrimary);
            total += gap + x.w;
        }
        double left = timeBox.center().x() - total / 2.0;
        const double base = baselineFor(timeBox, TextRole::CellTime, timePx);
        if (hasSuffix) {
            const QPointF tl(left - x.inset, base - x.laid.geometry().baseline());
            x.laid.paint(p, tl);
            note(c.suffix, x.laid.inkBounds(0).translated(tl), timeBox);
            left += x.w + gap;
        }
        const QPointF tl(left - d.inset, base - d.laid.geometry().baseline());
        d.laid.paint(p, tl);
        note(digits, d.laid.inkBounds(0).translated(tl), timeBox);
    }
}

void WallPainter::paintSalawat(QPainter* p, const WallLayout& L, const theme::Palette& pal) {
    if (L.salawat.isEmpty() || !dirtyRect(p).intersects(L.salawat)) return;
    drawLine(p, strings::salawat(), TextRole::Salawat, L.salawat, withAlpha(pal.accentBrightText, 0.9));   // B13: text, so the text token
}

void WallPainter::paintLogo(QPainter* p, const WallLayout& L) {
    if (L.logo.isEmpty() || logo_.isNull() || !dirtyRect(p).intersects(L.logo)) return;
    const QSize target = L.logo.size().toSize();
    const QString key = QStringLiteral("%1x%2").arg(target.width()).arg(target.height());
    if (logoScaled_.isNull() || key != logoKey_) {
        logoScaled_ = logo_.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        logoKey_ = key;
    }
    p->setRenderHint(QPainter::SmoothPixmapTransform, true);
    p->drawImage(QPointF(L.logo.center().x() - logoScaled_.width() / 2.0, L.logo.center().y() - logoScaled_.height() / 2.0), logoScaled_);
}

QRectF WallPainter::bannerTextBox(const WallLayout& L) const { return L.bannerText.adjusted(0, 4 * unit_, -16 * unit_, -4 * unit_); }

int WallPainter::bannerPx(const WallLayout& L) const {
    return std::max(8, static_cast<int>(std::floor(std::min(designOf(TextRole::Banner) * unit_, bannerTextBox(L).height() / roleSpec(TextRole::Banner).bandEm()))));
}

bool WallPainter::bannerFits(const QString& text, const WallLayout& L) {
    if (text.isEmpty() || L.bannerText.isEmpty()) return true;
    useLayout(L);
    const Run r = shape(text, TextRole::Banner, bannerPx(L), Qt::white);
    const bool fits = r.w + 2 * r.inset <= bannerTextBox(L).width();
    layout_ = nullptr;
    return fits;
}

void WallPainter::paintBanner(QPainter* p, const WallLayout& L, const theme::Palette& pal, double, const BannerFrame& banner) {
    if (!banner.visible || L.banner.isEmpty() || !dirtyRect(p).intersects(L.banner)) return;
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setPen(QPen(withAlpha(pal.accent, 0.5), std::max(1.5, unit_ * 2)));
    p->setBrush(withAlpha(pal.bgSurface, 0.85));
    p->drawRoundedRect(L.banner, L.banner.height() / 3, L.banner.height() / 3);
    ornament::closeButton(p, L.bannerClose, pal.accent, pal.textPrimary, banner.closeHovered);
    const QRectF textBox = bannerTextBox(L);
    const int px = bannerPx(L);
    const Run r = shape(banner.text, TextRole::Banner, px, pal.textPrimary);
    recordPx(TextRole::Banner, px);
    if (r.w <= 0) return;
    const double base = baselineFor(textBox, TextRole::Banner, px);
    if (r.w + 2 * r.inset <= textBox.width()) {   // a short one stands still, on the wall's axis where the close button leaves it the room (W-8)
        const double left = std::max(textBox.left() + r.inset, std::min(L.banner.center().x() - r.w / 2, textBox.right() - r.inset - r.w));
        const QPointF tl(left - r.inset, base - r.laid.geometry().baseline());
        r.laid.paint(p, tl);
        note(banner.text, r.laid.inkBounds(0).translated(tl), textBox);
        return;
    }
    const double cycle = r.w + px * 3.0;
    const MarqueeDirection dir = marqueeDirection(banner.text);
    p->save();
    p->setClipRect(textBox, Qt::IntersectClip);
    const double shift = (dir == MarqueeDirection::Leftwards ? -1.0 : 1.0) * banner.phase * cycle;
    const int copies = static_cast<int>(std::ceil(textBox.width() / cycle)) + 2;
    for (int k = -1; k < copies; ++k) {
        const double x = textBox.left() + shift + k * cycle;
        if (x + r.w < textBox.left() || x > textBox.right()) continue;
        r.laid.paint(p, QPointF(x - r.inset, base - r.laid.geometry().baseline()));
    }
    p->restore();
}

void WallPainter::useLayout(const WallLayout& layout) {
    unit_ = layout.unit;
    scale_ = std::max(kLowestTextScale, layout.textScale);   // the layout's secondary scale s (never more than the operator's)
    layout_ = &layout;                                       // every role's size comes from it (designOf), the times at r, the soft floors as lowered
    const QString scaleKey = QStringLiteral("%1|%2|%3|%4").arg(unit_).arg(scale_).arg(layout.timesScale).arg(layout.softFloorScale);
    if (scaleKey != textKeyScale_) {
        fitCache_.clear();
        textKeyScale_ = scaleKey;
    }
}

void WallPainter::paint(QPainter* p, const WallState& state, const WallLayout& layout, const theme::Palette& pal, double textScale, const BannerFrame& banner) {
    pxDrawn_.clear();
    clockRuns_.clear();
    suffixInk_ = QRectF();
    inks_.clear();
    warningTexts_.clear();
    useLayout(layout);
    ensureBackground(state, layout, pal, textScale);
    QRectF clip = dirtyRect(p);
    const QRectF full(QPointF(0, 0), QSizeF(layout.size));
    clip = clip.isEmpty() ? full : clip.intersected(full);
    p->setRenderHint(QPainter::Antialiasing, true);
    const QRect src = clip.toAlignedRect().intersected(full.toRect());
    p->drawPixmap(src.topLeft(), background_, src);
    paintBanner(p, layout, pal, textScale, banner);
    paintMasthead(p, state, layout, pal);
    paintDates(p, state, layout, pal);
    paintClockZone(p, state, layout, pal, textScale);
    paintEventStrip(p, state, layout, pal, textScale);
    paintRow(p, state, layout, pal, textScale);
    paintSalawat(p, layout, pal);
    paintLogo(p, layout);
    layout_ = nullptr;
}

}  // namespace mithnah::wall
