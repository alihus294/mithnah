// Where and how big the reading text of a slideshow page is: ONE pure function of (window size, text-size scale, slideshow font scale),
// used by the paginator (which decides how many lines make a page) and by the overlay (which draws them), so the
// page count the phone is told is the page count the wall shows (DIRECTOR-VERDICT: pages are the unit; old defects 20-22: the DOM
// measurement that disagreed with the page badge).
//
// The font scale (0.7 .. 2.0, step 0.15, the old slideshow's range) multiplies the dua text size on top of the one text-size setting.
// A scale too large for the stage is capped; the lines of a page (three at most) shrink to what fits the
// stage height. Both caps are part of the result, so pagination and painting cannot disagree about them.
//
// The lines of a page stand closer than the policy line box (text/line_box.h, 2.95 em): between two baselines the ink of the real decks needs
// less than 2.05 em, and a page's outer lines reach 1.49 em up and 0.88 em down (tests/visual/slideshow/test_slideshow_corpus.cpp paints them all).
#pragma once

#include <QPointF>
#include <QRect>
#include <QSize>

#include "text/text_layout.h"

namespace mithnah::slideshow {

inline constexpr int kMaxLinesPerPage = 3;
inline constexpr double kMinFontScale = 0.7;
inline constexpr double kMaxFontScale = 2.0;
inline constexpr double kFontScaleStep = 0.15;

/// Clamps to [0.7, 2.0] and rounds to two decimals; NaN and infinities give 1.0.
double clampFontScale(double scale);
/// One step up or down from `scale` (clamped).
double steppedFontScale(double scale, int direction);

struct ReadingGeometry {
    QSize window;            ///< the window size this was computed for
    QRect stage;             ///< where page text goes (window coordinates)
    int pixelSize = 0;       ///< reading font size in whole pixels, after the cap
    int linesPerPage = 1;    ///< lines of a full page (1 .. kMaxLinesPerPage)
    double pitch = 0;        ///< between the baselines of two lines, whole pixels
    bool operator==(const ReadingGeometry& o) const {
        return window == o.window && stage == o.stage && pixelSize == o.pixelSize && linesPerPage == o.linesPerPage;
    }
    bool operator!=(const ReadingGeometry& o) const { return !(*this == o); }
};

/// `textScale`: theme::ThemeController::textScale(). Window sizes below 320x240 are treated as 320x240 (a window that is not shown yet).
ReadingGeometry readingGeometry(QSize window, double textScale, double fontScale);

/// The height of `lines` lines on a page: the ink's room above the first and under the last, and the pitch between.
double blockHeight(const ReadingGeometry& geometry, int lines);
/// The corner to give LaidText::paintLine so that line `line` of `page` (all the lines of one page) stands on its baseline, the block in the
/// middle of the stage.
QPointF lineOrigin(const ReadingGeometry& geometry, const text::LaidText& page, int line);

}  // namespace mithnah::slideshow
