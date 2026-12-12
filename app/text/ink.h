// Ink scans for tests and diagnostics: draw one line on an empty canvas and report where pixels landed.
#pragma once

#include <QRect>

#include "text/text_layout.h"

namespace mithnah::text {

/// Bounding box of every non-transparent pixel of line `line` drawn alone, in block coordinates (line's top-left at (0, line*pitch)).
/// `margin` pixels of empty canvas are kept around the policy box on every side, so ink that leaves the box is seen. Null rect: no ink.
QRect rasterInk(const LaidText& text, int line, int margin);

}  // namespace mithnah::text
