// Small painting helpers shared by the shell's custom-painted widgets. All text goes through text::layoutText (policy line boxes).
#pragma once

#include <QPainter>
#include <QRectF>
#include <QString>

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

}  // namespace mithnah::shell
