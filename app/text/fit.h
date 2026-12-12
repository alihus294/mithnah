// Fit-to-box: the largest whole-pixel size at which a text fits a box (masthead name, next-prayer label, announcement ...).
#pragma once

#include <QSizeF>
#include <QString>

#include "text/text_layout.h"

namespace mithnah::text {

struct FitResult {
    int pixelSize = 0;   ///< the chosen size (minPx when nothing fits)
    bool fits = false;   ///< false: even minPx overflows the box (the caller may truncate or shrink further)
    int lines = 0;       ///< line count at that size
};

/// Largest pixel size in [minPx, maxPx] for which `text` laid out in `box.width()` takes at most `maxLines` lines (<= 0: any number),
/// is at most `box.height()` tall (policy pitch x lines) and no line is wider than the box. `style.pixelSize` is ignored.
FitResult fitToBox(const QString& text, TextStyle style, const QSizeF& box, int minPx, int maxPx, int maxLines = 1);

}  // namespace mithnah::text
