// Small painting helpers shared by the shell's custom-painted widgets. All text goes through text::layoutText (policy line boxes).
#pragma once

#include <QColor>
#include <QPainter>
#include <QPen>
#include <QRect>
#include <QRectF>
#include <QString>
#include <algorithm>

#include "text/text_layout.h"
#include "theme/tokens.h"

namespace mithnah::shell {

/// Draws `s` wrapped in `rect.width()` starting at rect.top(); returns the height used (whole lines of the policy pitch).
inline double drawTextBlock(QPainter* p, const QString& s, const text::TextStyle& style, const QRectF& rect) {
    if (s.isEmpty()) return 0;
    const text::LaidText t = text::layoutText(s, style, rect.width());
    t.paint(p, rect.topLeft());
    return t.height();
}

/// Height `s` would take in `width` (same layout as drawTextBlock).
inline double measureTextBlock(const QString& s, const text::TextStyle& style, double width) {
    if (s.isEmpty()) return 0;
    return text::layoutText(s, style, width).height();
}

/// One line centred in `rect` (vertically by the policy line box: the box is taller than the ink, which sits slightly low in it).
inline void drawCentered(QPainter* p, const QString& s, const text::TextStyle& style, const QRectF& rect) {
    text::TextStyle st = style;
    st.align = Qt::AlignHCenter;
    const text::LaidText t = text::layoutText(s, st, rect.width(), 1);
    t.paint(p, QPointF(rect.left(), rect.top() + (rect.height() - t.height()) / 2));
}

/// The one shape of everything that is pressed: a filled ground with a full edge, and a thick ring when it has the focus. Never used on the
/// wall, where nothing stands in a box (ruling 887). `edge` is the palette's hairlineBright, `ring` its accentBright; `radius` and `ringWidth`
/// are pixels.
inline void paintPressable(QPainter* p, const QRect& r, const QColor& fill, const QColor& edge, const QColor& ring, double radius, bool focused,
                           int ringWidth) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    const int w = focused ? std::max(4, ringWidth) : 2;
    const double in = w / 2.0;   // the line stays inside the rectangle
    p->setBrush(fill);
    p->setPen(QPen(focused ? ring : edge, w));
    p->drawRoundedRect(QRectF(r).adjusted(in, in, -in, -in), radius, radius);
    p->restore();
}

/// The largest design size, from `design` down to `smallest` in steps of 2, at which `s` stays on one line of `width`. `textPx` gives the pixels
/// of a design size. A label that is drawn on one line would otherwise lose its second line.
template <typename TextPx>
double oneLineDesign(const QString& s, double design, double smallest, double width, TextPx textPx) {
    for (double d = design; d > smallest; d -= 2)
        if (text::layoutText(s, text::uiStyle(static_cast<int>(textPx(d))), width).lineCount() <= 1) return d;
    return smallest;
}

/// The buttons under a PIN prompt, right to left: cancel, «نسيت الرقم السري؟» when it is offered (UX-D10), the main button. The help label is the
/// longest, so the three are not equally wide. One place for the quit dialog and the settings' panel (settings/pin_entry_panel.h).
struct PromptButtons {
    QRect cancel, help, primary;
};
inline PromptButtons promptButtons(int left, int top, int width, int height, int gap, bool withHelp) {
    PromptButtons b;
    if (!withHelp) {
        const int w = (width - gap) / 2;
        b.cancel = QRect(left + width - w, top, w, height);
        b.primary = QRect(left, top, w, height);
        return b;
    }
    const int room = width - 2 * gap;
    const int help = room * 43 / 100;
    const int primary = room * 35 / 100;
    const int cancel = room - help - primary;
    b.primary = QRect(left, top, primary, height);
    b.help = QRect(left + primary + gap, top, help, height);
    b.cancel = QRect(left + width - cancel, top, cancel, height);
    return b;
}

}  // namespace mithnah::shell
