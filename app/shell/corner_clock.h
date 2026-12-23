// The small time in the top corner (the left one, the end side in Arabic) of a screen that covers the wall: a dua, the rakah count. Header-only, shared by the
// two painters. The time is the wall's own (FeatureHost::clock), in the wall's form: «٤:٣٥ ص», or «١٦:٣٥» with the 24 h clock. Nothing is drawn while the
// clock is not set. It is as tall as the wall's cell names, so that the hall reads it; its ink stays in cornerClockBox(). The screen repaints itself at the next minute (msToNextMinute).
#pragma once

#include <QPainter>
#include <QRectF>
#include <QSizeF>
#include <QString>

#include <algorithm>
#include <functional>

#include "common/clock.h"
#include "text/arabic_digits.h"
#include "text/fit.h"
#include "text/text_layout.h"
#include "text/text_style.h"
#include "theme/tokens.h"

namespace mithnah::shell {

struct CornerClock {
    const common::Clock* clock = nullptr;   ///< null: no corner clock
    std::function<bool()> twelveHour;       ///< empty: 12 h
    std::function<bool()> unset;            ///< true while the clock is not set; empty: it is set
};

inline constexpr double kCornerClockLeftPx = 48, kCornerClockTopPx = 40, kCornerClockWidthPx = 290, kCornerClockHeightPx = 84;   // design px
/// Its size at text scale 1: read from the hall like the wall's cell names, and a little taller than they are (44) at every setting.
inline constexpr double kCornerClockTextPx = 46;

inline QString cornerClockText(const CornerClock& c) {
    if (!c.clock || (c.unset && c.unset())) return QString();
    const common::CivilDateTime t = c.clock->read().wall;
    const QString minutes = QStringLiteral(":") + text::arabicIndicPadded(t.minute, 2);
    if (c.twelveHour && !c.twelveHour()) return text::arabicIndicPadded(t.hour, 2) + minutes;
    const int h = t.hour % 12 == 0 ? 12 : t.hour % 12;
    return text::arabicIndicNumber(h) + minutes + QLatin1Char(' ') + (t.hour < 12 ? QStringLiteral("ص") : QStringLiteral("م"));
}

/// Milliseconds until the text can change.
inline int msToNextMinute(const CornerClock& c) {
    if (!c.clock) return 60000;
    const common::CivilDateTime t = c.clock->read().wall;
    return std::max(50, 60000 - (t.second * 1000 + t.millisecond) + 20);
}

inline QRectF cornerClockBox(const theme::Metrics& m) {
    return QRectF(m.px(kCornerClockLeftPx), m.px(kCornerClockTopPx), m.px(kCornerClockWidthPx), m.px(kCornerClockHeightPx));
}

/// The size `s` is drawn at: only the box's width can lower it. The box's height holds the ink, not the line box, whose room for vowel marks a time never uses.
inline int cornerClockPx(const QString& s, const theme::Metrics& m) {
    const text::TextStyle st = text::uiStyle(static_cast<int>(m.textPx(kCornerClockTextPx)), Qt::white);
    const double w = cornerClockBox(m).width();
    return text::fitToBox(s, st, QSizeF(w, 4 * w), 14, st.pixelSize, 1).pixelSize;
}

inline void paintCornerClock(QPainter* p, const CornerClock& c, const theme::Metrics& m, const QColor& color) {
    const QString s = cornerClockText(c);
    if (s.isEmpty()) return;
    const QRectF box = cornerClockBox(m);
    text::TextStyle st = text::uiStyle(cornerClockPx(s, m), color);
    st.align = Qt::AlignHCenter;
    const text::LaidText t = text::layoutText(s, st, box.width(), 1);
    t.paint(p, QPointF(box.left(), box.center().y() - t.inkBounds(0).center().y()));
}

}  // namespace mithnah::shell
