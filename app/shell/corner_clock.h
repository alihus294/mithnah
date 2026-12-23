// The small time in the top corner (the left one, the end side in Arabic) of a screen that covers the wall: a dua, the rakah count. Header-only, shared by the
// two painters. The time is the wall's own (FeatureHost::clock), in the wall's form: «٤:٣٥ ص», or «١٦:٣٥» with the 24 h clock. Nothing is drawn while the
// clock is not set. The screen repaints itself at the next minute (msToNextMinute).
#pragma once

#include <QPainter>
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

inline constexpr double kCornerClockLeftPx = 48, kCornerClockTopPx = 40, kCornerClockWidthPx = 250, kCornerClockHeightPx = 84;   // design px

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

inline void paintCornerClock(QPainter* p, const CornerClock& c, const theme::Metrics& m, const QColor& color) {
    const QString s = cornerClockText(c);
    if (s.isEmpty()) return;
    const QRectF box(m.px(kCornerClockLeftPx), m.px(kCornerClockTopPx), m.px(kCornerClockWidthPx), m.px(kCornerClockHeightPx));
    text::TextStyle st = text::uiStyle(static_cast<int>(m.textPx(40)), color);
    st.align = Qt::AlignHCenter;
    st.pixelSize = text::fitToBox(s, st, box.size(), 14, st.pixelSize, 1).pixelSize;
    const text::LaidText t = text::layoutText(s, st, box.width(), 1);
    t.paint(p, QPointF(box.left(), box.top() + (box.height() - t.height()) / 2));
}

}  // namespace mithnah::shell
