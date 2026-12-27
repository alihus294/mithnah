#include "settings/kit.h"

#include <QFontMetricsF>
#include <QHash>

#include <algorithm>
#include <cmath>

#include "shell/paint_util.h"
#include "text/ink.h"
#include "text/text_style.h"

namespace mithnah::settings::kit {

int Look::textPx(double design) const { return std::max(10, static_cast<int>(m.textPx(design))); }

text::TextStyle style(const Look& look, double designPx, const QColor& color, Qt::Alignment align) {
    text::TextStyle s = text::uiStyle(look.textPx(designPx), color);
    s.align = align;
    return s;
}

text::TextStyle noteStyle(const Look& look, double designPx, const QColor& color, Qt::Alignment align) {
    text::TextStyle st = style(look, designPx, color, align);
    st.snug = true;
    return st;
}

text::TextStyle titleStyle(const Look& look, double designPx, const QColor& color, Qt::Alignment align) {
    text::TextStyle st = style(look, designPx, color, align);
    st.weight = text::kStrong;
    return st;
}

int linePitch(const Look& look, double designPx, bool snug) {
    static QHash<int, int> cache;  // pitch by pixel size (negative: snug): a pure function of the bundled font, so caching is safe
    text::TextStyle st = text::uiStyle(look.textPx(designPx));
    st.snug = snug;
    const int key = snug ? -st.pixelSize : st.pixelSize;
    auto it = cache.constFind(key);
    if (it != cache.constEnd()) return it.value();
    const text::LaidText t = text::layoutText(QStringLiteral("ا"), st, 1000, 1);
    const int h = static_cast<int>(t.height());
    cache.insert(key, h);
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
        if (sample.trimmed().isEmpty()) continue;   // no words, no ink (and no line to scan: a place card may have no name)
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

void drawFit(QPainter* p, const Look& look, const QRect& rect, const QString& s, double designPx, double minDesignPx, const QColor& color,
             Qt::Alignment align, bool strong, bool raised) {
    if (s.isEmpty() || rect.width() <= 0) return;
    text::TextStyle st = style(look, designPx, color, align);
    if (strong) st.weight = text::kStrong;
    const int low = look.textPx(minDesignPx);
    const QString one = QStringLiteral("ا");
    while (st.pixelSize > low && text::layoutText(s, st, rect.width()).height() > text::layoutText(one, st, rect.width(), 1).height()) --st.pixelSize;
    int up = 0;
    if (raised) {
        const int spare = (rect.height() - static_cast<int>(std::ceil(text::layoutText(s, st, rect.width(), 1).height()))) / 2;
        up = std::clamp(st.pixelSize / 10, 0, std::max(0, spare));
    }
    drawLine(p, rect.translated(0, -up), s, st);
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
    pal.setColor(QPalette::Highlight, look.pal.accent);
    pal.setColor(QPalette::HighlightedText, look.pal.bgBase);
    edit->setPalette(pal);
}

void drawPressable(QPainter* p, const Look& look, const QRect& r, const QColor& fill, bool focused) {
    shell::paintPressable(p, r, fill, look.pal.hairlineBright, look.pal.accentBright, look.m.px(theme::radius::kMd), focused, look.px(7));
}

void drawRowGround(QPainter* p, const Look& look, const QRect& r, bool focused, bool pressable) {
    if (pressable) {
        drawPressable(p, look, r, focused ? look.pal.primaryDeep : look.pal.bgSurface, focused);
        return;
    }
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    const double rad = look.m.px(theme::radius::kMd);
    p->setPen(Qt::NoPen);
    p->setBrush(focused ? look.pal.primaryDeep : look.pal.bgAlt);
    p->drawRoundedRect(r, rad, rad);
    if (focused) {
        const int w = std::max(6, look.px(kFocusBar));
        p->fillRect(QRect(r.right() - w + 1, r.top(), w, r.height()), look.pal.accentBright);
    }
    p->restore();
}

void drawCard(QPainter* p, const Look& look, const QRect& r, bool raised) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setBrush(raised ? look.pal.bgRaised : look.pal.bgSurface);
    p->setPen(Qt::NoPen);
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
    const bool chosen = kind == ButtonKind::Chosen && enabled;
    if (chosen) fill = look.pal.accent;
    // one that does nothing now has no ground and a faint edge: its words stay readable, so their colour cannot say it
    shell::paintPressable(p, r, enabled ? fill : QColor(Qt::transparent), enabled ? look.pal.hairlineBright : look.pal.hairline,
                          chosen ? look.pal.textPrimary : look.pal.accentBright, look.m.px(theme::radius::kMd), focused, look.px(7));
    drawFit(p, look, r.adjusted(look.px(12), 0, -look.px(12), 0), label, designPx, std::min(designPx, kButtonMinText),
            chosen ? look.pal.bgBase : enabled ? look.pal.textPrimary : look.pal.textFaint, Qt::AlignHCenter, focused || chosen);
    p->restore();
}

void drawSign(QPainter* p, const Look& look, const QRect& r, bool plus, const QColor& color) {
    const int arm = r.width() / 5;
    const int thick = std::max(3, look.px(6));
    const QPoint c = r.center();
    p->fillRect(QRect(c.x() - arm, c.y() - thick / 2, 2 * arm + 1, thick), color);
    if (plus) p->fillRect(QRect(c.x() - thick / 2, c.y() - arm, thick, 2 * arm + 1), color);
}

void drawSwitch(QPainter* p, const Look& look, const QRect& r, bool on, bool focused, bool enabled) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    const double rad = r.height() / 2.0;
    p->setPen(QPen(!focused ? look.pal.hairlineBright : on ? look.pal.textPrimary : look.pal.accentBright, focused ? std::max(3, look.px(4)) : 2));
    p->setBrush(!on ? look.pal.bgInset : enabled ? look.pal.accent : look.pal.primaryDim);   // on is seen from afar, not only by where the thumb stands
    p->drawRoundedRect(r, rad, rad);
    const int d = r.height() - look.px(12);
    const int pad = (r.height() - d) / 2;
    // on = thumb at the left end (the end of an RTL row), off = at the right end
    const QRect thumb(on ? r.left() + pad : r.right() - pad - d + 1, r.top() + pad, d, d);
    p->setPen(Qt::NoPen);
    p->setBrush(!enabled ? look.pal.textFaint : on ? look.pal.bgBase : look.pal.textPrimary);
    p->drawEllipse(thumb);
    p->restore();
}

}  // namespace mithnah::settings::kit
