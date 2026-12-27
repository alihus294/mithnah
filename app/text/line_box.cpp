#include "text/line_box.h"

#include <QFontMetricsF>

#include <cmath>

#include "theme/tokens.h"

namespace mithnah::text {

LineBoxPolicy lineBoxPolicy(const QString& family) {
    if (family == QLatin1String(theme::kReadingFamily)) return {0.65, 0.25, 0.05};
    if (family == QLatin1String(theme::kUiFamily)) return {0.45, 0.05, 0.05};
    return {0.70, 0.35, 0.05};
}

LineGeometry lineGeometry(const QFont& font, bool snug) {
    const QFontMetricsF fm(font);
    const LineBoxPolicy p = lineBoxPolicy(font.family());
    const double px = font.pixelSize() > 0 ? font.pixelSize() : fm.height();
    LineGeometry g;
    g.ascent = fm.ascent();
    g.descent = fm.descent();
    g.extraTop = snug ? 0 : p.topEm * px;
    g.extraBottom = snug ? 0 : p.bottomEm * px;
    g.side = p.sideEm * px;
    g.inset = kInkInsetEm * px;
    g.pitch = std::ceil(g.extraTop + g.ascent + g.descent + g.extraBottom);
    return g;
}

}  // namespace mithnah::text
