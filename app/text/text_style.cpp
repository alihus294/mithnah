#include "text/text_style.h"

#include <algorithm>

#include "fonts/font_set.h"

namespace mithnah::text {

QFont makeFont(const TextStyle& style) {
    fonts::ensureLoaded(style.family);  // an unknown family is left to Qt; the corpus test flags it as a non-bundled run
    QFont f(style.family);
    f.setPixelSize(std::max(1, style.pixelSize));
    f.setStyleStrategy(QFont::StyleStrategy(QFont::PreferAntialias | QFont::NoFontMerging));
    f.setHintingPreference(QFont::PreferNoHinting);
    f.setKerning(true);
    const bool hasBoldFile = style.family == QLatin1String(theme::kUiFamily);
    f.setWeight(hasBoldFile ? style.weight : QFont::Normal);
    return f;
}

}  // namespace mithnah::text
