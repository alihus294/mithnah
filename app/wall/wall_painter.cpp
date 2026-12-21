#include "wall/wall_painter.h"

#include <QLinearGradient>
#include <QPainter>
#include <QRadialGradient>

#include <algorithm>
#include <cmath>

#include "text/text_layout.h"
#include "text/text_style.h"
#include "wall/ornaments.h"
#include "wall/wall_strings.h"

namespace mithnah::wall {

namespace {

constexpr double kPi = 3.14159265358979323846;   // M_PI is not defined by MinGW's <cmath> under strict -std=c++17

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
    const int maxPx = std::max(6, static_cast<int>(std::floor(std::min(spec.designAt(scale_ * capScale) * unit_, boxH / spec.bandEm()))));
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

void WallPainter::recordPx(TextRole role, int px) {
    const int key = static_cast<int>(role);
    const auto it = lastPx_.constFind(key);
    if (it == lastPx_.constEnd() || px < it.value()) lastPx_.insert(key, px);   // the smaller of the lines of one role (two warnings)
}

void WallPainter::note(const QString& what, const QRectF& ink, const QRectF& box) {
    if (!reportOverflow_ || ink.isEmpty()) return;
    const QRectF tol = box.adjusted(-1.0, -1.0, 1.0, 1.0);
    if (!tol.contains(ink))
        overflows_ << QStringLiteral("%1: ink %2 outside box %3").arg(what.left(40), rectKey(ink), rectKey(box));
}

QRectF WallPainter::drawLine(QPainter* p, const QString& s, TextRole role, const QRectF& box, const QColor& color, Qt::Alignment align, double capScale) {
    if (s.isEmpty() || box.width() < 4 || box.height() < 4) return QRectF();
    const int px = fitPx(s, role, box.width(), box.height(), capScale);
    if (role == TextRole::Location) recordPx(role, px);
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

void WallPainter::ensureBackground(const WallState&, const WallLayout& L, const theme::Palette& pal) {
    const QString key = QStringLiteral("%1x%2|%3|%4|%5|%6|%7")
                            .arg(L.size.width()).arg(L.size.height()).arg(pal.bgBase.name(), rectKey(L.clockZone), rectKey(L.masthead), rectKey(L.tileBand))
                            .arg(static_cast<int>(L.corners[1].isEmpty()));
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
        halo.setColorAt(0, withAlpha(pal.accentGlow, 0.35));
        halo.setColorAt(1, withAlpha(pal.accentGlow, 0.0));
        p.setPen(Qt::NoPen);
        p.setBrush(halo);
        p.drawEllipse(c, rad, rad);
        const double mh = L.clockZone.height();
        const double mw = std::min(L.clockZone.width() * 0.5, mh * 0.78);
        ornament::mihrab(&p, QRectF(c.x() - mw / 2, L.clockZone.top(), mw, mh), withAlpha(pal.accent, 0.40));
    }
    // the masthead's rules and stars
    ornament::fadingRule(&p, L.ruleStart, withAlpha(pal.accent, 0.7), false);
    ornament::fadingRule(&p, L.ruleEnd, withAlpha(pal.accent, 0.7), true);
    ornament::star(&p, L.starStart.adjusted(L.starStart.width() * 0.2, L.starStart.height() * 0.2, -L.starStart.width() * 0.2, -L.starStart.height() * 0.2), withAlpha(pal.accent, 0.7));
    ornament::star(&p, L.starEnd.adjusted(L.starEnd.width() * 0.2, L.starEnd.height() * 0.2, -L.starEnd.width() * 0.2, -L.starEnd.height() * 0.2), withAlpha(pal.accent, 0.7));
    if (!L.tileBand.isEmpty()) ornament::tileBand(&p, L.tileBand, withAlpha(pal.accent, 0.35));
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
    if (!L.location.isEmpty() && clip.intersects(L.location)) drawLine(p, s.locationName, TextRole::Location, L.location, pal.textMuted);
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
    if (!L.timeWarning.isEmpty() && clip.intersects(L.timeWarning))
        warningLine(p, L.timeWarning, timeWarningText(s.timeWarning), pal.dangerText, LineMark::Triangle, pal);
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
        const double x = alignLeftEdge ? box.left() + r.inset : box.right() - r.inset - r.w;
        const double base = baselineFor(box, TextRole::Dates, px);
        const QPointF tl(x - r.inset, base - r.laid.geometry().baseline());
        r.laid.paint(p, tl);
        note(str, r.laid.inkBounds(0).translated(tl), box);
    };
    put(s.hijri, right, true, pal.accentBright);
    put(s.gregorian, left, false, pal.textSecondary);
    p->setPen(Qt::NoPen);
    p->setBrush(withAlpha(pal.accent, 0.8));
    p->setRenderHint(QPainter::Antialiasing, true);
    p->drawEllipse(L.dates.center(), dot / 2, dot / 2);
}

int WallPainter::referenceClockPx(const WallLayout& L, bool withSuffix, double) {
    const QString key = QStringLiteral("clock|%1|%2|%3|%4").arg(rectKey(L.clock)).arg(withSuffix).arg(scale_).arg(unit_);
    const auto hit = fitCache_.constFind(key);
    if (hit != fitCache_.constEnd()) return hit.value();
    // the widest digit decides the width, so the size does not change with the minute
    QChar widest(0x0660);
    double widestW = 0;
    for (int d = 0; d < 10; ++d) {
        const Run r = shape(QString(QChar(0x0660 + d)), TextRole::Clock, 100, Qt::white);
        if (r.w > widestW) {
            widestW = r.w;
            widest = QChar(0x0660 + d);
        }
    }
    const QString ref = QString(widest) + widest + QLatin1Char(':') + widest + widest;
    const RoleSpec spec = roleSpec(TextRole::Clock);
    const int maxPx = std::max(8, static_cast<int>(std::floor(std::min(spec.designPx * unit_ * scale_, L.clock.height() / spec.bandEm()))));
    auto groupW = [&](int px) {
        const Run t = shape(ref, TextRole::Clock, px, Qt::white);
        double w = t.w + 2 * t.inset;
        if (withSuffix) {
            const int sp = std::max(6, static_cast<int>(px * 0.3));
            const Run a = shape(strings::amSuffix(), TextRole::Clock, sp, Qt::white);
            const Run m = shape(strings::pmSuffix(), TextRole::Clock, sp, Qt::white);
            w += px * 0.14 + std::max(a.w, m.w);
        }
        return w;
    };
    int lo = std::max(8, maxPx / 4), hi = maxPx, best = lo;
    if (groupW(hi) <= L.clock.width()) {
        best = hi;
    } else if (groupW(lo) <= L.clock.width()) {
        while (lo < hi) {
            const int mid = lo + (hi - lo + 1) / 2;
            if (groupW(mid) <= L.clock.width()) lo = mid;
            else hi = mid - 1;
        }
        best = lo;
    }
    fitCache_.insert(key, best);
    return best;
}

void WallPainter::paintClockZone(QPainter* p, const WallState& s, const WallLayout& L, const theme::Palette& pal, double textScale) {
    if (L.clockZone.isEmpty() || !dirtyRect(p).intersects(L.clockZone)) return;
    p->save();
    p->translate(s.drift.x() * unit_, s.drift.y() * unit_);
    const QRectF clip = dirtyRect(p);
    // clock
    if (!L.clock.isEmpty() && clip.intersects(L.clock)) {
        const int px = referenceClockPx(L, s.twelveHour, textScale);
        const Run t = shape(s.clockTime, TextRole::Clock, px, pal.textPrimary);
        double total = t.w;
        Run suffix;
        const bool hasSuffix = !s.clockSuffix.isEmpty();
        const double gap = px * 0.14;
        if (hasSuffix) {
            suffix = shape(s.clockSuffix, TextRole::Clock, std::max(6, static_cast<int>(px * 0.3)), pal.accentBright);
            total += gap + suffix.w;
        }
        const double leftX = L.clock.center().x() - total / 2;
        const double base = baselineFor(L.clock, TextRole::Clock, px);
        double x = leftX;
        if (hasSuffix) {   // the suffix follows the digits in reading order, which is to their left
            const QPointF tl(x - suffix.inset, base - suffix.laid.geometry().baseline());
            suffix.laid.paint(p, tl);
            note(s.clockSuffix, suffix.laid.inkBounds(0).translated(tl), L.clock);
            x += suffix.w + gap;
        }
        const QPointF tl(x - t.inset, base - t.laid.geometry().baseline());
        t.laid.paint(p, tl);
        note(s.clockTime, t.laid.inkBounds(0).translated(tl), L.clock);
    }
    // next prayer
    if (!L.nextBlock.isEmpty() && clip.intersects(L.nextBlock)) {
        // label with a star at each side
        if (clip.intersects(L.nextLabel)) {
            const QRectF ink = drawLine(p, strings::nextPrayerLabel(), TextRole::NextLabel, L.nextLabel, pal.accent);
            const double sd = ink.height() * 0.5, g = 14 * unit_;
            ornament::star(p, QRectF(ink.right() + g, L.nextLabel.center().y() - sd / 2, sd, sd), withAlpha(pal.accent, 0.8));
            ornament::star(p, QRectF(ink.left() - g - sd, L.nextLabel.center().y() - sd / 2, sd, sd), withAlpha(pal.accent, 0.8));
        }
        if (clip.intersects(L.countdown)) {
            const double pad = 26 * unit_;
            const QRectF inner = L.countdown.adjusted(pad, 4 * unit_, -pad, -4 * unit_);
            const int px = fitPx(s.countdown, TextRole::Countdown, inner.width(), inner.height(), 1.0);
            const Run r = shape(s.countdown, TextRole::Countdown, px, pal.textPrimary);
            const QRectF pill(L.countdown.center().x() - (r.w + 2 * pad) / 2, L.countdown.top() + 2 * unit_, r.w + 2 * pad, L.countdown.height() - 4 * unit_);
            p->setRenderHint(QPainter::Antialiasing, true);
            p->setPen(QPen(pal.hairlineBright, std::max(1.5, unit_ * 2)));
            p->setBrush(withAlpha(pal.bgSurface, 0.7));
            p->drawRoundedRect(pill, pill.height() / 2, pill.height() / 2);
            const double base = baselineFor(pill, TextRole::Countdown, px);
            const QPointF tl(pill.center().x() - r.w / 2 - r.inset, base - r.laid.geometry().baseline());
            r.laid.paint(p, tl);
            note(s.countdown, r.laid.inkBounds(0).translated(tl), pill);
        }
        if (clip.intersects(L.nextPair)) {
            const double gap = 24 * unit_;
            const int pxName = std::min(fitPx(s.nextName, TextRole::NextName, L.nextPair.width() / 2 - gap, L.nextPair.height(), 1.0),
                                        fitPx(s.nextTime, TextRole::NextTime, L.nextPair.width() / 2 - gap, L.nextPair.height(), 1.0));
            const Run name = shape(s.nextName, TextRole::NextName, pxName, pal.accentBright);
            const Run time = shape(s.nextTime, TextRole::NextTime, pxName, pal.textPrimary);
            const double total = name.w + gap + time.w;
            const double rightEdge = L.nextPair.center().x() + total / 2;   // the name starts on the right, the time follows to its left
            const QPointF nTl(rightEdge - name.w - name.inset, baselineFor(L.nextPair, TextRole::NextName, pxName) - name.laid.geometry().baseline());
            name.laid.paint(p, nTl);
            note(s.nextName, name.laid.inkBounds(0).translated(nTl), L.nextPair);
            const QPointF tTl(rightEdge - total - time.inset, baselineFor(L.nextPair, TextRole::NextTime, pxName) - time.laid.geometry().baseline());
            time.laid.paint(p, tTl);
            note(s.nextTime, time.laid.inkBounds(0).translated(tTl), L.nextPair);
        }
    } else if (!L.unavailable.isEmpty() && clip.intersects(L.unavailable)) {
        drawLine(p, prayersMissingText(s.prayers), TextRole::Unavailable, L.unavailable, pal.textMuted);
    }
    p->restore();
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
        const double reserve = honorific ? gap + 0.62 * roleSpec(TextRole::EventTitle).designPx * unit_ * scale_ : 0.0;
        const int px = fitPx(title, TextRole::EventTitle, box.width() - reserve, box.height(), 1.0);
        const Run r = shape(title, TextRole::EventTitle, px, col);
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
            const Run m = shape(QString(QChar(0x0639)), TextRole::EventTitle, mpx, pal.accent);   // ع
            const QPointF mtl(circle.center().x() - m.w / 2 - m.inset, circle.center().y() + mpx * 0.28 - m.laid.geometry().baseline());
            m.laid.paint(p, mtl);
        }
    };

    if (s.event.today) {
        const int kpx = std::min(fitPx(s.event.kind, TextRole::EventKind, inner.width() * 0.2, inner.height(), 1.0), 1000);
        const Run kind = shape(s.event.kind, TextRole::EventKind, kpx, pal.accent);
        const double dotD = 12 * unit_, sepW = 2 * unit_;
        const double lead = dotD + gap + kind.w + gap + sepW + gap;
        const QRectF titleBox(inner.left(), inner.top(), std::max(10.0, inner.width() - lead), inner.height());
        // measure the title to centre the whole group
        const double reserve = s.event.honorific ? gap + 0.62 * roleSpec(TextRole::EventTitle).designPx * unit_ * scale_ : 0.0;
        const int tpx = fitPx(s.event.title, TextRole::EventTitle, titleBox.width() - reserve, inner.height(), 1.0);
        const Run tr = shape(s.event.title, TextRole::EventTitle, tpx, pal.textPrimary);
        const double totalW = lead + tr.w + (s.event.honorific ? gap + markDiameter(tpx) : 0);
        const double rightEdge = inner.center().x() + totalW / 2;
        double x = rightEdge;
        p->setPen(Qt::NoPen);
        p->setBrush(pal.accentBright);
        p->drawEllipse(QPointF(x - dotD / 2, inner.center().y()), dotD / 2, dotD / 2);
        x -= dotD + gap;
        const double kbase = baselineFor(inner, TextRole::EventKind, kpx);
        const QPointF ktl(x - kind.w - kind.inset, kbase - kind.laid.geometry().baseline());
        kind.laid.paint(p, ktl);
        note(s.event.kind, kind.laid.inkBounds(0).translated(ktl), inner);
        x -= kind.w + gap;
        p->fillRect(QRectF(x - sepW, inner.top() + inner.height() * 0.2, sepW, inner.height() * 0.6), withAlpha(pal.accent, 0.6));
        x -= sepW + gap;
        paintTitle(s.event.title, s.event.honorific, QRectF(inner.left(), inner.top(), x - inner.left(), inner.height()), pal.textPrimary, true);
    } else {
        // the badge (label over days) on the start side, the title over its meta line beside it
        const double badgeW = inner.width() * 0.3;
        const QRectF badge(inner.right() - badgeW, inner.top(), badgeW, inner.height());
        const double half = inner.height() / 2;
        const int bpx = std::min(fitPx(strings::upcomingEventLabel(), TextRole::EventKind, badge.width(), half, 1.0),
                                 fitPx(s.event.daysLabel, TextRole::EventDays, badge.width(), half, 1.0));
        auto badgeLine = [&](const QString& str, TextRole role, const QRectF& box, const QColor& col) {
            const Run r = shape(str, role, bpx, col);
            const double base = baselineFor(box, role, bpx);
            const QPointF tl(box.center().x() - r.w / 2 - r.inset, base - r.laid.geometry().baseline());
            r.laid.paint(p, tl);
            note(str, r.laid.inkBounds(0).translated(tl), box);
        };
        badgeLine(strings::upcomingEventLabel(), TextRole::EventKind, QRectF(badge.left(), badge.top(), badge.width(), half), pal.accent);
        badgeLine(s.event.daysLabel, TextRole::EventDays, QRectF(badge.left(), badge.top() + half, badge.width(), half), pal.accentBright);
        const double divX = badge.left() - gap;
        p->fillRect(QRectF(divX, inner.top() + inner.height() * 0.1, 2 * unit_, inner.height() * 0.8), withAlpha(pal.accent, 0.6));
        const QRectF content(inner.left(), inner.top(), divX - gap - inner.left(), inner.height());
        const double tw = roleSpec(TextRole::EventTitle).designPx, mw = roleSpec(TextRole::EventMeta).designPx;
        const double titleH = content.height() * tw / (tw + mw);
        paintTitle(s.event.title, s.event.honorific, QRectF(content.left(), content.top(), content.width(), titleH), pal.textPrimary, true);
        drawLine(p, s.event.meta, TextRole::EventMeta, QRectF(content.left(), content.top() + titleH, content.width(), content.height() - titleH),
                 pal.textMuted, Qt::AlignRight);
    }
}

void WallPainter::paintRow(QPainter* p, const WallState& s, const WallLayout& L, const theme::Palette& pal, double) {
    // cull by what is painted, not by the boxes: the next cell's glow reaches past its cell (into the strip's repaint margin once the tile band yields)
    const double halo = kRowHaloDesignPx * unit_;
    if (L.cellCount <= 0 || !dirtyRect(p).intersects(L.prayerRow.adjusted(-halo, -halo, halo, halo))) return;
    p->setRenderHint(QPainter::Antialiasing, true);
    const int n = std::min(s.cells.size(), L.cells.size());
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
        const double nb = roleSpec(TextRole::CellName).designPx * roleSpec(TextRole::CellName).bandEm();
        const double tb = roleSpec(TextRole::CellTime).designPx * roleSpec(TextRole::CellTime).bandEm();
        const double nameH = inner.height() * nb / (nb + tb);
        drawLine(p, c.name, TextRole::CellName, QRectF(inner.left(), inner.top(), inner.width(), nameH), c.next ? pal.accentBright : pal.textSecondary);
        drawLine(p, c.time, TextRole::CellTime, QRectF(inner.left(), inner.top() + nameH, inner.width(), inner.height() - nameH), pal.textPrimary);
    }
}

void WallPainter::paintSalawat(QPainter* p, const WallLayout& L, const theme::Palette& pal) {
    if (L.salawat.isEmpty() || !dirtyRect(p).intersects(L.salawat)) return;
    drawLine(p, strings::salawat(), TextRole::Salawat, L.salawat, withAlpha(pal.accentBright, 0.9));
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

void WallPainter::paintBanner(QPainter* p, const WallLayout& L, const theme::Palette& pal, double, const BannerFrame& banner) {
    if (!banner.visible || L.banner.isEmpty() || !dirtyRect(p).intersects(L.banner)) return;
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setPen(QPen(withAlpha(pal.accent, 0.5), std::max(1.5, unit_ * 2)));
    p->setBrush(withAlpha(pal.bgSurface, 0.85));
    p->drawRoundedRect(L.banner, L.banner.height() / 3, L.banner.height() / 3);
    ornament::closeButton(p, L.bannerClose, pal.accent, pal.textPrimary, banner.closeHovered);
    const RoleSpec spec = roleSpec(TextRole::Banner);
    const QRectF textBox = L.bannerText.adjusted(0, 4 * unit_, -16 * unit_, -4 * unit_);
    const int px = std::max(8, static_cast<int>(std::floor(std::min(spec.designPx * unit_ * scale_, textBox.height() / spec.bandEm()))));
    const Run r = shape(banner.text, TextRole::Banner, px, pal.textPrimary);
    if (r.w <= 0) return;
    const double cycle = r.w + px * 3.0;
    const MarqueeDirection dir = marqueeDirection(banner.text);
    const double base = baselineFor(textBox, TextRole::Banner, px);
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

void WallPainter::paint(QPainter* p, const WallState& state, const WallLayout& layout, const theme::Palette& pal, double textScale, const BannerFrame& banner) {
    unit_ = layout.unit;
    lastPx_.clear();
    warningTexts_.clear();
    scale_ = std::max(kLowestTextScale, layout.textScale);   // the effective scale of the layout (never more than `textScale`)
    const QString scaleKey = QStringLiteral("%1|%2").arg(unit_).arg(scale_);
    if (scaleKey != textKeyScale_) {
        fitCache_.clear();
        textKeyScale_ = scaleKey;
    }
    ensureBackground(state, layout, pal);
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
}

}  // namespace mithnah::wall
