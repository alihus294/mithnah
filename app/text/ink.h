// Ink scans: draw one line on an empty canvas and report where pixels landed. Tests and diagnostics use it, and so does the product, once per size and set of texts,
// to measure the box a line of the settings screen needs (settings/kit.cpp inkSpan, ruling 749).
#pragma once

#include <QRect>

#include "text/text_layout.h"

namespace mithnah::text {

/// Bounding box of every non-transparent pixel of line `line` drawn alone, in block coordinates (line's top-left at (0, line*pitch)).
/// `margin` pixels of empty canvas are kept around the policy box on every side, so ink that leaves the box is seen. Null rect: no ink.
/// `minAlpha`: the least coverage that counts as ink. 1 (every touched pixel) for boxes that must hold all of it; more to place a line by its visible ink
/// (kit::drawButton, row 26, uses 30 %).
QRect rasterInk(const LaidText& text, int line, int margin, int minAlpha = 1);

}  // namespace mithnah::text
