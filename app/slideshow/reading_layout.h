// Where and how big the reading text of a slideshow page is: ONE pure function of (window size, text-size scale, slideshow font scale,
// lines per page), used by the paginator (which decides how many lines make a page) and by the overlay (which draws them), so the
// page count the phone is told is the page count the wall shows (DIRECTOR-VERDICT: pages are the unit; old defects 20-22: the DOM
// measurement that disagreed with the page badge).
//
// The font scale (0.7 .. 2.0, step 0.15, the old slideshow's range) multiplies the dua text size on top of the one text-size setting.
// A scale that would not let even ONE policy line box fit the stage is capped (the size shrinks until it does); lines per page (default 2)
// shrink to what fits the stage height. Both caps are part of the result, so pagination and painting cannot disagree about them.
#pragma once

#include <QRect>
#include <QSize>

namespace mithnah::slideshow {

inline constexpr int kDefaultLinesPerPage = 2;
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
    int linesPerPage = 1;    ///< effective lines per page (1 .. requested), after the cap
    double pitch = 0;        ///< policy line pitch at pixelSize
    bool operator==(const ReadingGeometry& o) const {
        return window == o.window && stage == o.stage && pixelSize == o.pixelSize && linesPerPage == o.linesPerPage;
    }
    bool operator!=(const ReadingGeometry& o) const { return !(*this == o); }
};

/// `textScale`: theme::ThemeController::textScale(). Window sizes below 320x240 are treated as 320x240 (a window that is not shown yet).
ReadingGeometry readingGeometry(QSize window, double textScale, double fontScale, int linesPerPage = kDefaultLinesPerPage);

}  // namespace mithnah::slideshow
