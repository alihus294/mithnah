// The wall's geometry as a pure function of (window size, text scale, which optional rows exist): no fonts, no clock, no widgets.
// Every text sits in a box; the painter fits the text into its box (wall_painter.h) and a test proves the ink stays inside it. Heights of
// text rows are derived from the text's design size, its role's ink band and the operator's text scale, so a larger text setting makes
// the rows taller and leaves the clock zone (the one flexible area) less room, never overlap.
//
// Design sizes are pixels of a 1920x1080 wall; theme::Metrics turns them into real pixels (unit = min(w/1920, h/1080)).
#pragma once

#include <QRectF>
#include <QSize>
#include <QVector>

#include "theme/tokens.h"

namespace mithnah::wall {

/// A text role: its nominal size and the band of ink around the baseline, in em (above, below). Digits have no marks and no descenders;
/// words reach the alef/lam height and the descender of ي and ق; vocalised text (the salawat, an announcement) needs the tashkeel room.
enum class TextRole {
    Masthead, Location, Warning, Dates, Clock, NextLabel, Countdown, NextName, NextTime,
    EventKind, EventTitle, EventDays, EventMeta, CellName, CellTime, Salawat, Banner, Unavailable,
};
struct RoleSpec {
    double designPx;   ///< nominal size at text scale 1.0 on a 1920x1080 wall
    double above;      ///< em of ink above the baseline
    double below;      ///< em of ink below the baseline
    double minDesignPx = 0;   ///< floor of the size whatever the layout's text scale (0: none); the rows reserve room for it
    double bandEm() const { return above + below; }
    /// The design size at an effective text scale: never below the floor.
    double designAt(double scale) const { return designPx * scale < minDesignPx ? minDesignPx : designPx * scale; }
};
RoleSpec roleSpec(TextRole role);

struct LayoutInput {
    QSize size;
    double textScale = 1.25;
    bool bannerVisible = false;      ///< the announcement banner is on screen (one predicate for layout and paint)
    bool hasLogo = false;
    bool hasLocation = true;
    bool restoreWarning = false;     ///< the settings were restored, or the restore is incomplete: the topmost warning row
    bool restoreIncomplete = false;  ///< the row's text is the "run it again" one (no change of geometry)
    bool updateNotice = false;       ///< the last update's note (D8): it takes the same row as the restore warning, so a second notice never adds one
    bool securityFile = false;       ///< the security file cannot be read (UX-B6): the same row again, never a second one
    bool defaultLocationWarning = false;
    bool timeWarning = false;
    bool hasEvent = true;
    bool prayersAvailable = true;    ///< false: a message replaces the next-prayer block and the cells
    bool hasNext = true;
};

struct WallLayout {
    QSize size;
    double unit = 1;
    double textScale = 1;      ///< the effective text scale: the operator's, reduced when the clock would get less than clockMin
    int cellCount = 0;

    QRectF frameOuter, frameInner;
    QRectF banner, bannerText, bannerClose;
    QRectF masthead, mastheadTitle, ruleStart, ruleEnd, starStart, starEnd;
    /// `restoreWarning` is the masthead's one shared notice row: a restore warning, else the last update's note (WallState noticeRowFor).
    QRectF location, restoreWarning, defaultWarning, timeWarning, dates;
    QRectF logo;
    QRectF corners[4];         ///< top-left, top-right, bottom-left, bottom-right; an empty rect when the logo takes the top-right one
    QRectF clockZone, clock;
    QRectF nextBlock, nextLabel, countdown, nextPair, unavailable;
    QRectF eventStrip;
    QRectF tileBand, prayerRow;
    QVector<QRectF> cells;
    QRectF salawat;

    /// Rectangles that must not overlap each other (the text-bearing zones), for the layout test.
    QVector<QRectF> zones() const;
};

/// The clock keeps at least this much height (design px of a 1080 high wall, scaled by the unit): the text-size setting is a preference that
/// the wall honours as far as it can without shrinking the clock below it.
inline constexpr double kClockMinDesignPx = 150;
inline constexpr double kLowestTextScale = 0.5;

WallLayout computeLayout(const LayoutInput& in);

}  // namespace mithnah::wall
