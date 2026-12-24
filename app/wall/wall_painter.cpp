#include "wall/wall_painter.h"

#include <QPainter>
#include <QPolygonF>
#include <QRegion>

#include <algorithm>
#include <cmath>

#include "text/text_layout.h"
#include "text/text_style.h"
#include "theme/tokens.h"
#include "wall/wall_format.h"
#include "wall/wall_plates.h"
#include "wall/wall_strings.h"
#include "wall/wall_turns.h"

namespace mithnah::wall {

namespace {

constexpr double kColonRaiseEm = 0.07;       ///< the approved pages raise the colon between hours and minutes by this much
constexpr double kOneLineNameShare = 0.78;   ///< a mosque's name stays on one line while it keeps this share of its size; below it, two lines

/// Whether any of `r` is being repainted. The region itself is asked, not the box around it: a minute's change is three small rectangles far apart.
bool dirty(const QPainter* p, const QRectF& r) { return !p->hasClipping() || p->clipRegion().intersects(r.adjusted(-1, -1, 1, 1).toAlignedRect()); }

QString rectKey(const QRectF& r) {
    return QStringLiteral("%1,%2,%3,%4").arg(r.x(), 0, 'f', 1).arg(r.y(), 0, 'f', 1).arg(r.width(), 0, 'f', 1).arg(r.height(), 0, 'f', 1);
}

int wholePx(double px) { return std::max(6, static_cast<int>(std::floor(px + 0.01))); }

/// A warning triangle with an exclamation mark.
void triangle(QPainter* p, const QRectF& box, const QColor& color, const QColor& mark) {
    QPolygonF tri;
    tri << QPointF(box.center().x(), box.top()) << QPointF(box.right(), box.bottom()) << QPointF(box.left(), box.bottom());
    p->setPen(Qt::NoPen);
    p->setBrush(color);
    p->drawPolygon(tri);
    p->setBrush(mark);
    const double w = box.width() * 0.1;
    p->drawRoundedRect(QRectF(box.center().x() - w / 2, box.top() + box.height() * 0.35, w, box.height() * 0.32), w / 2, w / 2);
    p->drawEllipse(QPointF(box.center().x(), box.top() + box.height() * 0.8), w * 0.62, w * 0.62);
}

/// The circled ع the wall used to draw beside an imam's name, as the plain "(ع)" of print, and only where the title does not say it in words already.
QString withHonorific(const EventLine& e, const QString& text) {
    const bool said = text.contains(QStringLiteral("السلام")) || text.contains(QChar(0xFDFA)) || text.contains(QStringLiteral("صلى")) || text.contains(QStringLiteral("فرجه"));
    return e.honorific && !said ? text + QStringLiteral(" (ع)") : text;
}

}  // namespace

BottomLine bottomLineOf(const WallState& s, bool announcement) {
    const bool notices = s.timeWarning != TimeWarning::None || visibleNotice(s) != NoticeRow::None;
    return bottomLineFor(s.hasEvent && s.event.today, announcement, s.hasEvent && !s.event.today, notices, s.secondTurn);
}

struct WallPainter::Run {
    text::LaidText laid;
    double w = 0;      ///< the advance of the line
    double left = 0;   ///< where the line starts in the block
    QRectF ink;        ///< from the line's start and its baseline
};

void WallPainter::setLogo(const QImage& logo) {
    logo_ = logo;
    logoScaled_ = QImage();
}

void WallPainter::invalidate() {
    fitCache_.clear();
    announcementKey_.clear();
    plate_ = QPixmap();
    logoScaled_ = QImage();
}

WallPainter::Run WallPainter::shape(const QString& s, bool bold, int px, const QColor& color) const {
    text::TextStyle st = text::uiStyle(px, color);
    st.align = Qt::AlignLeft;
    if (bold) st.weight = text::kStrong;
    Run r;
    r.laid = text::layoutText(s, st, 100000.0, 1);
    if (r.laid.lineCount() > 0) {
        r.w = r.laid.lineWidth(0);
        r.left = r.laid.lineInset(0);
        r.ink = r.laid.inkBounds(0).translated(-r.left, -r.laid.geometry().baseline());
    }
    return r;
}

int WallPainter::fitPx(const QString& s, bool bold, const Slot& slot) {
    const int nominal = wholePx(slot.px);
    const QString key = QStringLiteral("%1|%2|%3|%4|%5").arg(nominal).arg(int(bold)).arg(rectKey(slot.box)).arg(slot.base, 0, 'f', 1).arg(s);
    const auto hit = fitCache_.constFind(key);
    if (hit != fitCache_.constEnd()) return hit.value();
    if (fitCache_.size() > 400) fitCache_.clear();   // the remaining time makes a new text every minute
    auto fits = [&](int px) {
        const Run r = shape(s, bold, px, Qt::white);
        return std::max(r.w, r.ink.width()) <= slot.box.width() && slot.base + r.ink.top() >= slot.box.top() - 0.5 && slot.base + r.ink.bottom() <= slot.box.bottom() + 0.5;
    };
    int best = nominal;
    if (!fits(nominal)) {
        int lo = std::max(6, nominal / 4), hi = nominal - 1;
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

int WallPainter::lastPx(TextRole role) const {
    const QList<int> all = pxDrawn_.value(static_cast<int>(role));
    return all.isEmpty() ? -1 : *std::min_element(all.begin(), all.end());
}

void WallPainter::note(const QString& what, const QRectF& ink, const QRectF& box) {
    if (!reportOverflow_ || ink.isEmpty()) return;
    inks_.append(qMakePair(what, ink));
    if (!box.adjusted(-1, -1, 1, 1).contains(ink)) overflows_ << QStringLiteral("%1: ink %2 outside box %3").arg(what.left(40), rectKey(ink), rectKey(box));
}

void WallPainter::drawLine(QPainter* p, const QString& s, bool bold, const Slot& slot, int px, const QColor& color, TextRole role, bool centred) {
    if (s.isEmpty() || slot.isEmpty()) return;
    pxDrawn_[static_cast<int>(role)].append(px);
    const Run r = shape(s, bold, px, color);
    double x = centred ? slot.box.center().x() - r.w / 2 : slot.box.right() - r.w;
    // a glyph may reach past its advance: the ink decides at the edges
    if (x + r.ink.right() > slot.box.right()) x = slot.box.right() - r.ink.right();
    if (x + r.ink.left() < slot.box.left()) x = slot.box.left() - r.ink.left();
    r.laid.paint(p, QPointF(x - r.left, slot.base - r.laid.geometry().baseline()));
    note(s, r.ink.translated(x, slot.base), slot.box);
}

int WallPainter::timePx(double width, double nominal) {
    if (timeWidth_ <= 0) {
        double digit = 0;
        for (int d = 0; d < 10; ++d) digit = std::max(digit, shape(QString(QChar(0x0660 + d)), true, 200, Qt::white).w);
        timeWidth_ = (4 * digit + shape(QStringLiteral(":"), true, 200, Qt::white).w) / 200;
    }
    return std::min(wholePx(nominal), std::max(6, static_cast<int>(std::floor((width - 2) / timeWidth_))));
}

QVector<QRectF> WallPainter::drawTime(QPainter* p, const QString& s, const Slot& slot, int px, const QColor& color, TextRole role) {
    QVector<QRectF> out;
    if (s.isEmpty() || slot.isEmpty()) return out;
    const int colon = s.indexOf(QLatin1Char(':'));
    if (colon <= 0 || s == strings::noTime()) {
        drawLine(p, s, true, slot, std::min(px, fitPx(s, true, slot)), color, role, true);
        return out;
    }
    pxDrawn_[static_cast<int>(role)].append(px);
    const Run runs[] = {shape(s.left(colon), true, px, color), shape(QStringLiteral(":"), true, px, color), shape(s.mid(colon + 1), true, px, color)};   // left to right, as a time is read
    double x = slot.box.center().x() - (runs[0].w + runs[1].w + runs[2].w) / 2;
    QRectF all;
    for (int i = 0; i < 3; ++i) {
        const double base = slot.base - (i == 1 ? kColonRaiseEm * px : 0);
        runs[i].laid.paint(p, QPointF(x - runs[i].left, base - runs[i].laid.geometry().baseline()));
        const QRectF ink = runs[i].ink.translated(x, base);
        out.append(ink);
        all = all.united(ink);
        x += runs[i].w;
    }
    note(s, all, slot.box);
    return out;
}

// ---- the announcement -------------------------------------------------------------------------------------------------------

AnnouncementLines WallPainter::announcement(const QString& text, double width, double linePx, int maxLines) {
    const int one = std::max(6, static_cast<int>(std::lround(linePx)));
    const QString key = QStringLiteral("%1|%2|%3|%4").arg(width, 0, 'f', 1).arg(one).arg(maxLines).arg(text);
    if (key == announcementKey_) return announcement_;
    AnnouncementLines out;
    out.maxLines = maxLines;
    const QString plain = text.simplified();
    const Run whole = shape(plain, false, one, Qt::white);
    if (std::max(whole.w, whole.ink.width()) <= width) {
        out.lines << plain;
        out.px = one;
    } else {
        out.px = std::max(6, static_cast<int>(std::lround(linePx * design::kBottomTwoLines / design::kBottom)));
        const text::LaidText laid = text::layoutText(plain, text::uiStyle(out.px), width);
        for (int i = 0; i < laid.lineCount(); ++i) {
            const QString line = laid.lineText(i).trimmed();
            if (!line.isEmpty()) out.lines << line;
        }
    }
    announcementKey_ = key;
    announcement_ = out;
    return out;
}

WallLayout WallPainter::layoutFor(LayoutInput in, const QString& text) {
    in.announcementLines = 1;
    const WallLayout one = computeLayout(in);
    if (!in.announcement || in.announcementMaxLines() < 2 || announcement(text, one.bottomLine.box.width(), one.bottomLine.px, 2).lines.size() < 2) return one;
    in.announcementLines = 2;
    return computeLayout(in);
}

// ---- parts ------------------------------------------------------------------------------------------------------------------

void WallPainter::paintName(QPainter* p, const WallState& s, const WallLayout& L, const QColor& ink) {
    if (s.mosqueName.isEmpty() || !dirty(p, L.mosque.box)) return;
    const int px = fitPx(s.mosqueName, true, L.mosque);
    if (px >= kOneLineNameShare * L.mosque.px) return drawLine(p, s.mosqueName, true, L.mosque, px, ink, TextRole::MosqueName, false);
    // two lines, or three for a name that two would make small: the largest size at which the words take no more lines and stay in the box
    const QString name = s.mosqueName.simplified();
    auto lay = [&](const QVector<Slot>& at, QStringList* lines) {
        text::TextStyle st = text::uiStyle(wholePx(at.first().px), ink);
        st.weight = text::kStrong;
        for (;; --st.pixelSize) {
            const text::LaidText laid = text::layoutText(name, st, at.first().box.width(), at.size());
            lines->clear();
            for (int i = 0; i < laid.lineCount(); ++i) *lines << laid.lineText(i).trimmed();
            if (!laid.truncated() || st.pixelSize <= 8) break;
        }
        int size = st.pixelSize;
        for (int i = 0; i < lines->size(); ++i) size = std::min(size, fitPx(lines->at(i), true, at[i]));
        return size;
    };
    QStringList two, three;
    const int px2 = lay(L.mosqueTwo, &two), px3 = lay(L.mosqueThree, &three);
    const bool third = three.size() == 3 && px3 > px2;
    const QStringList& lines = third ? three : two;
    if (lines.size() < 2) return drawLine(p, s.mosqueName, true, L.mosque, px, ink, TextRole::MosqueName, false);
    for (int i = 0; i < lines.size(); ++i) drawLine(p, lines[i], true, third ? L.mosqueThree[i] : L.mosqueTwo[i], third ? px3 : px2, ink, TextRole::MosqueName, false);
}

void WallPainter::paintPrayers(QPainter* p, const WallState& s, const WallLayout& L, const WallPalette& pal) {
    if (!dirty(p, L.prayerRow)) return;
    if (!L.unavailable.isEmpty()) {
        const QString text = prayersMissingText(s.prayers);
        const QRectF box = L.unavailable;
        text::TextStyle st = text::uiStyle(wholePx(L.unavailablePx), pal.ink);
        st.weight = text::kStrong;
        for (;; --st.pixelSize) {
            const text::LaidText laid = text::layoutText(text, st, box.width(), 2);
            if ((laid.truncated() || laid.height() > box.height()) && st.pixelSize > 8) continue;
            const QPointF at(box.left(), box.center().y() - laid.height() / 2);
            laid.paint(p, at);
            pxDrawn_[static_cast<int>(TextRole::Unavailable)].append(st.pixelSize);
            for (int i = 0; i < laid.lineCount(); ++i) note(laid.lineText(i), laid.inkBounds(i).translated(at), box);
            return;
        }
    }
    const int n = std::min(s.cells.size(), L.cells.size());
    // the columns that wait share one size of name and one of time
    int namePx = 0, waitingPx = 0;
    for (int i = 0; i < n; ++i) {
        if (L.cells[i].next) continue;
        const int a = fitPx(s.cells[i].wallName, false, L.cells[i].name), b = timePx(L.cells[i].time.box.width(), L.cells[i].time.px);
        namePx = namePx ? std::min(namePx, a) : a;
        waitingPx = waitingPx ? std::min(waitingPx, b) : b;
    }
    for (int i = 0; i < n; ++i) {
        const WallLayout::Cell& c = L.cells[i];
        const PrayerCell& cell = s.cells[i];
        if (c.next) {
            drawLine(p, cell.wallName, true, c.name, fitPx(cell.wallName, true, c.name), pal.highlight, TextRole::NextName, true);
            drawTime(p, cell.wallTime, c.time, timePx(c.time.box.width(), c.time.px), pal.highlight, TextRole::NextTime);
            drawLine(p, s.countdown, true, L.remaining, fitPx(s.countdown, true, L.remaining), pal.ink, TextRole::Remaining, true);
        } else {
            drawLine(p, cell.wallName, false, c.name, namePx, pal.soft, TextRole::CellName, true);
            drawTime(p, cell.wallTime, c.time, waitingPx, pal.ink, TextRole::CellTime);
        }
    }
}

void WallPainter::paintNotice(QPainter* p, const Slot& slot, const QString& text, bool marked, const WallPalette& pal) {
    if (slot.isEmpty() || text.isEmpty() || !dirty(p, slot.box)) return;
    warningTexts_ << text;
    Slot words = slot;
    const QColor warning = theme::paletteFor(theme::Occasion::Normal).noticeText;   // the one warning colour, the same in every look (M-G2 row 25)
    if (marked) {
        const double side = slot.px * 0.95;
        // it stands on the baseline, at the start of the line (the right)
        triangle(p, QRectF(slot.box.right() - side, slot.base - side * 0.88, side, side), warning, QColor(0x10, 0x10, 0x10));
        words.box.setRight(slot.box.right() - side * 1.4);
    }
    drawLine(p, text, true, words, fitPx(text, true, words), marked ? warning : pal.ink, TextRole::Notice, false);
}

void WallPainter::paintNotices(QPainter* p, const WallState& s, const WallLayout& L, const WallPalette& pal) {
    // the order of the rows is the layout's (ruling 834): the time's first, then the one shared line
    paintNotice(p, L.timeWarning, timeWarningText(s.timeWarning), true, pal);
    switch (visibleNotice(s)) {
        case NoticeRow::RestoreIncomplete: paintNotice(p, L.notice, strings::restoreIncomplete(), true, pal); break;
        case NoticeRow::SecurityFile: paintNotice(p, L.notice, strings::securityFile(), true, pal); break;
        case NoticeRow::RestoreWarning: paintNotice(p, L.notice, strings::restoreWarning(), true, pal); break;
        // the last update: nothing is wrong, so no triangle
        case NoticeRow::RolledBack: paintNotice(p, L.notice, strings::updateRolledBack(), false, pal); break;
        case NoticeRow::Updated: paintNotice(p, L.notice, strings::updateDone(), false, pal); break;
        case NoticeRow::DefaultLocation: paintNotice(p, L.notice, strings::defaultLocationWarning(), true, pal); break;
        case NoticeRow::None: break;
    }
}

void WallPainter::paintBottom(QPainter* p, const WallState& s, const WallLayout& L, const WallPalette& pal, const BannerFrame& banner) {
    if (L.bottom.isEmpty() || !dirty(p, L.bottom)) return;
    auto line = [&](const QString& text, bool bold, const Slot& slot, int px, const QColor& color) {
        bottomTexts_ << text;
        drawLine(p, text, bold, slot, px, color, TextRole::Bottom, false);
    };
    const bool two = !L.bottomUpper.isEmpty();
    const double linePx = two ? L.bottomLine.px * design::kBottom / design::kBottomTwoLines : L.bottomLine.px;   // of a line that stands alone
    switch (bottomLineOf(s, banner.visible)) {
        case BottomLine::TodayEvent: {
            Slot slot = isMartyrdom(s.event) ? L.bottomLarge : L.bottomLine;
            if (!isMartyrdom(s.event)) slot.px = linePx;
            const QString text = withHonorific(s.event, eventLineText(s.event));
            line(text, true, slot, fitPx(text, true, slot), pal.highlight);
            break;
        }
        case BottomLine::ComingEvent: {
            const QString text = withHonorific(s.event, eventLineText(s.event));
            line(text, false, L.bottomLine, fitPx(text, false, L.bottomLine), pal.ink);
            break;
        }
        case BottomLine::Salawat: line(strings::salawat(), false, L.bottomLine, fitPx(strings::salawat(), false, L.bottomLine), pal.ink); break;
        case BottomLine::Announcement: {
            const AnnouncementLines a = announcement(banner.text, L.bottomLine.box.width(), linePx, L.announcementMaxLines);
            const int first = a.perPage() * std::max(0, std::min(banner.page, a.pages() - 1));
            const QStringList page = a.lines.mid(first, a.perPage());
            // a page of one line stands on the lower baseline, like every other text here
            const Slot* at[] = {page.size() > 1 ? &L.bottomUpper : &L.bottomLine, &L.bottomLine};
            for (int i = 0; i < page.size(); ++i) line(page[i], false, *at[i], std::min(a.px, fitPx(page[i], false, *at[i])), pal.ink);
            const QRectF c = L.bottomClose;
            const double arm = c.width() * 0.2;
            QPen pen(banner.closeHovered ? pal.ink : pal.soft);
            pen.setWidthF(std::max(1.5, c.width() * 0.06));
            pen.setCapStyle(Qt::RoundCap);
            p->setPen(pen);
            p->drawLine(c.center() + QPointF(-arm, -arm), c.center() + QPointF(arm, arm));
            p->drawLine(c.center() + QPointF(-arm, arm), c.center() + QPointF(arm, -arm));
            break;
        }
        case BottomLine::None: break;
    }
}

void WallPainter::paintLogo(QPainter* p, const WallLayout& L) {
    if (L.logo.isEmpty() || logo_.isNull() || !dirty(p, L.logo)) return;
    const QSize target = L.logo.size().toSize();
    if (logoScaled_.isNull() || (logoScaled_.width() != target.width() && logoScaled_.height() != target.height()))
        logoScaled_ = logo_.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    p->drawImage(QPointF(L.logo.right() - logoScaled_.width(), L.logo.center().y() - logoScaled_.height() / 2.0), logoScaled_);
}

void WallPainter::paint(QPainter* p, const WallState& state, const WallLayout& L, const BannerFrame& banner) {
    pxDrawn_.clear();
    clockRuns_.clear();
    inks_.clear();
    warningTexts_.clear();
    bottomTexts_.clear();
    if (plate_.isNull() || plate_.size() != L.size || plateLook_ != state.look) {
        plate_ = QPixmap();   // the old one first: never two of a 4K window at once
        if (flatPlate_) {
            plate_ = QPixmap(L.size);
            plate_.fill(plateGround(state.look));
        } else {
            plate_ = platePixmap(state.look, L.size);
        }
        plateLook_ = state.look;
    }
    const WallPalette pal = wallPalette(state.look);
    const QRect window(QPoint(0, 0), L.size);
    for (const QRect& r : p->hasClipping() ? p->clipRegion() : QRegion(window)) {
        const QRect part = r.intersected(window);
        if (!part.isEmpty()) p->drawPixmap(part.topLeft(), plate_, part);
    }
    p->setRenderHint(QPainter::Antialiasing, true);

    const QPointF drift(state.drift.x() * L.unit, state.drift.y() * L.unit);
    if (dirty(p, L.clock.box)) {
        const int px = timePx(L.clock.box.width() - 2 * kDriftAmplitude * L.unit, L.clock.px);
        p->save();
        p->translate(drift);
        clockRuns_ = drawTime(p, state.wallClock, L.clock, px, pal.ink, TextRole::Clock);
        p->restore();
    }
    paintLogo(p, L);
    paintName(p, state, L, pal.ink);
    if (dirty(p, L.date.box) && !state.wallDate.isEmpty())
        drawLine(p, state.wallDate, true, L.date, fitPx(state.wallDate, true, L.date), pal.ink, TextRole::Date, false);
    if (dirty(p, L.gregorian.box) && !state.wallGregorian.isEmpty())
        drawLine(p, state.wallGregorian, false, L.gregorian, fitPx(state.wallGregorian, false, L.gregorian), pal.soft, TextRole::Gregorian, false);
    paintPrayers(p, state, L, pal);
    paintNotices(p, state, L, pal);
    paintBottom(p, state, L, pal, banner);
}

}  // namespace mithnah::wall
