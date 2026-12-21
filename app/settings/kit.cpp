#include "settings/kit.h"

#include <QFontMetricsF>
#include <QHash>

#include <algorithm>
#include <cmath>
#include <utility>

#include "text/ink.h"
#include "text/text_style.h"

namespace mithnah::settings::kit {

int Look::textPx(double design) const { return std::max(10, static_cast<int>(m.textPx(design))); }

text::TextStyle style(const Look& look, double designPx, const QColor& color, Qt::Alignment align) {
    text::TextStyle s = text::uiStyle(look.textPx(designPx), color);
    s.align = align;
    return s;
}

int linePitch(const Look& look, double designPx) {
    static QHash<int, int> cache;  // pitch by pixel size: a pure function of the bundled font, so caching is safe
    const int px = look.textPx(designPx);
    auto it = cache.constFind(px);
    if (it != cache.constEnd()) return it.value();
    const text::LaidText t = text::layoutText(QStringLiteral("ا"), text::uiStyle(px), 1000, 1);
    const int h = static_cast<int>(t.height());
    cache.insert(px, h);
    return h;
}

InkSpan inkSpan(const Look& look, double designPx, const QStringList& samples) {
    static QHash<QString, InkSpan> cache;  // by pixel size and samples: a pure function of the bundled font
    const int px = look.textPx(designPx);
    const QString key = QString::number(px) + QLatin1Char('|') + samples.join(QLatin1Char('|'));
    auto it = cache.constFind(key);
    if (it != cache.constEnd()) return it.value();
    int above = 0, below = 0;
    for (const QString& sample : samples) {
        // a canvas as wide as the line needs (its advance and room for the policy insets), not the 40 em of a block: the scan visits every pixel of it
        const int width = static_cast<int>(std::ceil(QFontMetricsF(text::makeFont(text::uiStyle(px))).horizontalAdvance(sample))) + 4 * px;
        const text::LaidText t = text::layoutText(sample, text::uiStyle(px), width, 1);
        const QRect ink = text::rasterInk(t, 0, px);   // block coordinates: y is measured from the top of the line box
        if (ink.isNull()) continue;
        const double baseline = t.geometry().baseline();
        above = std::max(above, static_cast<int>(std::ceil(baseline - ink.top())));
        below = std::max(below, static_cast<int>(std::ceil(ink.bottom() + 1 - baseline)));
    }
    const InkSpan span{above + kInkMargin, below + kInkMargin};
    cache.insert(key, span);
    return span;
}

namespace {
constexpr int kVisibleInkAlpha = 77;   // 30 % of 255
/// Row 26: the rows a label's visible ink takes, in block coordinates of its one-line layout at this pixel size. Visible: at least 30 % covered; the faint fringe
/// of antialiasing (barely touched rows under a tapered tail such as final «م») is left out, since it pulled the letters up. Measured once per size and label on a
/// block whose top is a whole pixel, as the button paints it, so the raster measured is the raster drawn.
std::pair<int, int> labelInkRows(int px, const QString& label) {
    static QHash<QString, std::pair<int, int>> cache;
    const QString key = QString::number(px) + QLatin1Char('|') + label;
    auto it = cache.constFind(key);
    if (it != cache.constEnd()) return it.value();
    const int width = static_cast<int>(std::ceil(QFontMetricsF(text::makeFont(text::uiStyle(px))).horizontalAdvance(label))) + 4 * px;
    const text::LaidText t = text::layoutText(label, text::uiStyle(px), width, 1);
    const QRect ink = text::rasterInk(t, 0, px, kVisibleInkAlpha);
    const std::pair<int, int> rows = ink.isNull() ? std::make_pair(0, static_cast<int>(t.height())) : std::make_pair(ink.top(), ink.bottom() + 1);
    cache.insert(key, rows);
    return rows;
}
}  // namespace

void drawInkLine(QPainter* p, const QRect& rect, const QString& s, const text::TextStyle& st, const InkSpan& span) {
    if (s.isEmpty() || rect.width() <= 0) return;
    const text::LaidText t = text::layoutText(s, st, rect.width(), 1);
    t.paint(p, QPointF(rect.left(), (rect.top() + span.above) - t.geometry().baseline()));
}

void drawLine(QPainter* p, const QRect& rect, const QString& s, const text::TextStyle& st) {
    if (s.isEmpty() || rect.width() <= 0) return;
    const text::LaidText t = text::layoutText(s, st, rect.width(), 1);
    t.paint(p, QPointF(rect.left(), rect.top() + (rect.height() - t.height()) / 2.0));
}

int drawBlock(QPainter* p, const QRect& rect, const QString& s, const text::TextStyle& st) {
    if (s.isEmpty() || rect.width() <= 0) return 0;
    const text::LaidText t = text::layoutText(s, st, rect.width());
    t.paint(p, rect.topLeft());
    return static_cast<int>(t.height());
}

int blockHeight(const QString& s, const text::TextStyle& st, int width) {
    if (s.isEmpty() || width <= 0) return 0;
    return static_cast<int>(text::layoutText(s, st, width).height());
}

void styleLineEdit(QLineEdit* edit, const Look& look, double designPx) {
    edit->setFont(text::makeFont(style(look, designPx, look.pal.textPrimary)));
    QPalette pal = edit->palette();
    pal.setColor(QPalette::Base, look.pal.bgInset);
    pal.setColor(QPalette::Text, look.pal.textPrimary);
    pal.setColor(QPalette::Highlight, look.pal.primaryDim);
    pal.setColor(QPalette::HighlightedText, look.pal.textPrimary);
    edit->setPalette(pal);
}

void drawFocusRing(QPainter* p, const Look& look, const QRect& r) {
    p->save();
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(look.pal.accentBright, std::max(3, look.px(4))));
    p->drawRoundedRect(r.adjusted(1, 1, -1, -1), look.m.px(theme::radius::kMd), look.m.px(theme::radius::kMd));
    p->restore();
}

void drawCard(QPainter* p, const Look& look, const QRect& r, bool raised) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setBrush(raised ? look.pal.bgRaised : look.pal.bgSurface);
    p->setPen(QPen(look.pal.hairline, 2));
    p->drawRoundedRect(r, look.m.px(theme::radius::kLg), look.m.px(theme::radius::kLg));
    p->restore();
}

void drawButton(QPainter* p, const Look& look, const QRect& r, const QString& label, ButtonKind kind, bool focused, bool enabled,
                double designPx) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    QColor fill = look.pal.bgSurface;
    if (kind == ButtonKind::Primary) fill = look.pal.primaryDeep;
    if (kind == ButtonKind::Danger) fill = look.pal.danger;
    p->setBrush(fill);
    p->setPen(QPen(focused ? look.pal.accentBright : look.pal.hairlineBright, focused ? std::max(3, look.px(4)) : 2));
    p->drawRoundedRect(r.adjusted(1, 1, -1, -1), look.m.px(theme::radius::kMd), look.m.px(theme::radius::kMd));
    text::TextStyle st = style(look, designPx, enabled ? look.pal.textPrimary : look.pal.textFaint, Qt::AlignHCenter);
    // row 26: centred by the label's own visible ink, not by the policy line box (whose room for stacked marks put the letters low in the button). Not by inkSpan:
    // that is a box to hold every touched pixel (each side rounded up from a fractional baseline, plus a margin row), so its middle is not the ink's middle.
    // The block top is a whole pixel, so the raster drawn is the raster measured.
    if (!label.isEmpty() && r.width() > 2 * look.px(8)) {
        const std::pair<int, int> ink = labelInkRows(look.textPx(designPx), label);
        const int blockTop = r.top() + static_cast<int>(std::lround((r.height() - (ink.second - ink.first)) / 2.0)) - ink.first;
        const text::LaidText t = text::layoutText(label, st, r.width() - 2 * look.px(8), 1);
        t.paint(p, QPointF(r.left() + look.px(8), blockTop));
    }
    p->restore();
}

void drawSwitch(QPainter* p, const Look& look, const QRect& r, bool on, bool focused, bool enabled) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    const double rad = r.height() / 2.0;
    p->setPen(QPen(focused ? look.pal.accentBright : look.pal.hairlineBright, focused ? std::max(3, look.px(4)) : 2));
    p->setBrush(on ? look.pal.primaryDim : look.pal.bgInset);
    p->drawRoundedRect(r, rad, rad);
    const int d = r.height() - look.px(12);
    const int pad = (r.height() - d) / 2;
    // on = thumb at the left end (the end of an RTL row), off = at the right end
    const QRect thumb(on ? r.left() + pad : r.right() - pad - d + 1, r.top() + pad, d, d);
    p->setPen(Qt::NoPen);
    p->setBrush(enabled ? look.pal.textPrimary : look.pal.textFaint);
    p->drawEllipse(thumb);
    p->restore();
}

}  // namespace mithnah::settings::kit
