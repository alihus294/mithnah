#include "slideshow/reading_layout.h"

#include <algorithm>
#include <cmath>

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
// em of the reading font: the ink's room above the first baseline and under the last, and the least and the most between two baselines
// (at the most, no mark of a line can reach the next one: 0.88 + 1.49)
constexpr double kTopEm = 1.5, kBottomEm = 0.9, kLeastPitchEm = 2.15, kMostPitchEm = 2.4;
/// The largest size: this many em in the stage's height, the cap the old page of one policy line box had. The ink would allow more, but then the
/// longest words of the decks (6.45 em) would be wider than a line and be broken.
constexpr double kLargestSizeEm = 3.03;
/// A size this little smaller is taken where it gives the page one line more (at the default setting on 1080p: 116 px in place of 120, three lines).
constexpr double kSmallerForALine = 0.96;
}  // namespace

ReadingGeometry readingGeometry(QSize window, double textScale, double fontScale) {
    window = QSize(std::max(320, window.width()), std::max(240, window.height()));
    const theme::Metrics m(window, std::max(0.1, textScale));
    ReadingGeometry g;
    g.window = window;
    // design margins (1920x1080): sides 96, a title band above (130), a footer band below (166)
    const int side = static_cast<int>(std::lround(m.px(96)));
    const int top = static_cast<int>(std::lround(m.px(130)));
    const int bottom = static_cast<int>(std::lround(m.px(166)));
    g.stage = QRect(side, top, std::max(100, window.width() - 2 * side), std::max(60, window.height() - top - bottom));

    const int wanted = static_cast<int>(std::lround(m.textPx(theme::type::kDuaText) * clampFontScale(fontScale)));
    auto linesAt = [&](int size) {
        const double left = std::max(0.0, g.stage.height() - (kTopEm + kBottomEm) * size);
        return std::min(kMaxLinesPerPage, 1 + static_cast<int>(std::floor(left / std::ceil(kLeastPitchEm * size))));
    };
    int px = std::max(12, std::min(wanted, static_cast<int>(std::floor(g.stage.height() / kLargestSizeEm))));
    for (int size = px - 1; size >= std::max(12.0, std::ceil(kSmallerForALine * px)); --size)
        if (linesAt(size) > linesAt(px)) {
            px = size;
            break;
        }
    const double room = std::max(0.0, g.stage.height() - (kTopEm + kBottomEm) * px);   // for the pitches
    const double most = std::floor(kMostPitchEm * px);
    g.pixelSize = px;
    g.linesPerPage = linesAt(px);
    g.pitch = g.linesPerPage > 1 ? std::min(most, std::floor(room / (g.linesPerPage - 1))) : most;
    return g;
}

double blockHeight(const ReadingGeometry& g, int lines) { return (kTopEm + kBottomEm) * g.pixelSize + std::max(0, lines - 1) * g.pitch; }

QPointF lineOrigin(const ReadingGeometry& g, const text::LaidText& page, int line) {
    const double top = g.stage.top() + (g.stage.height() - blockHeight(g, page.lineCount())) / 2;
    const double baseline = std::round(top + kTopEm * g.pixelSize) + line * g.pitch;
    return QPointF(g.stage.left(), baseline - (line * page.geometry().pitch + page.geometry().baseline()));
}

}  // namespace mithnah::slideshow
