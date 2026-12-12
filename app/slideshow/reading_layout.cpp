#include "slideshow/reading_layout.h"

#include <QFontMetricsF>

#include <algorithm>
#include <cmath>

#include "text/line_box.h"
#include "text/text_style.h"
#include "theme/tokens.h"

namespace mithnah::slideshow {

double clampFontScale(double scale) {
    if (!std::isfinite(scale)) return 1.0;
    const double c = std::max(kMinFontScale, std::min(kMaxFontScale, scale));
    return std::round(c * 100.0) / 100.0;
}

double steppedFontScale(double scale, int direction) {
    return clampFontScale(clampFontScale(scale) + (direction > 0 ? kFontScaleStep : direction < 0 ? -kFontScaleStep : 0.0));
}

namespace {
double pitchAt(int px) {
    return text::lineGeometry(text::makeFont(text::readingStyle(px))).pitch;
}
}  // namespace

ReadingGeometry readingGeometry(QSize window, double textScale, double fontScale, int linesPerPage) {
    window = QSize(std::max(320, window.width()), std::max(240, window.height()));
    const theme::Metrics m(window, std::max(0.1, textScale));
    ReadingGeometry g;
    g.window = window;
    // design margins (1920x1080): sides 96, a title band above (150), a footer band below (170)
    const int side = static_cast<int>(std::lround(m.px(96)));
    const int top = static_cast<int>(std::lround(m.px(150)));
    const int bottom = static_cast<int>(std::lround(m.px(170)));
    g.stage = QRect(side, top, std::max(100, window.width() - 2 * side), std::max(60, window.height() - top - bottom));

    int px = std::max(12, static_cast<int>(std::lround(m.textPx(theme::type::kDuaText) * clampFontScale(fontScale))));
    double pitch = pitchAt(px);
    // not even one line fits: shrink in proportion (two rounds converge, the pitch is nearly linear in the size), then step down
    for (int round = 0; round < 3 && pitch > g.stage.height() && px > 12; ++round) {
        px = std::max(12, static_cast<int>(std::floor(px * g.stage.height() / pitch)));
        pitch = pitchAt(px);
    }
    while (pitch > g.stage.height() && px > 12) {
        --px;
        pitch = pitchAt(px);
    }
    g.pixelSize = px;
    g.pitch = pitch;
    const int fit = pitch > 0 ? static_cast<int>(std::floor(g.stage.height() / pitch)) : 1;
    g.linesPerPage = std::max(1, std::min(std::max(1, linesPerPage), fit));
    return g;
}

}  // namespace mithnah::slideshow
