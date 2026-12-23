// The wall's geometry as a pure function of (window size, text scale, which optional rows exist): no fonts, no clock, no widgets.
// Every text sits in a box; the painter fits the text into its box (wall_painter.h) and a test proves the ink stays inside it. Heights of
// text rows are derived from the text's design size, its role's ink band and the operator's text scale, so a larger text setting makes
// the rows taller and leaves the clock zone (the one flexible area) less room, never overlap.
//
// Design sizes are pixels of a 1920x1080 wall; theme::Metrics turns them into real pixels (unit = min(w/1920, h/1080)).
#pragma once

#include <algorithm>

#include <QRectF>
#include <QSize>
#include <QVector>

#include "theme/tokens.h"

namespace mithnah::wall {

/// A text role: its nominal size and the band of ink around the baseline, in em (above, below). Digits have no marks and no descenders;
/// words reach the alef/lam height and the descender of ي and ق; vocalised text (the salawat, an announcement) needs the tashkeel room.
enum class TextRole {
    Masthead, Location, Warning, Dates, Clock, NextLine,
    EventKind, EventTitle, EventDays, CellName, CellTime, Salawat, Banner, Unavailable,
};
struct RoleSpec {
    double designPx;   ///< nominal size at text scale 1.0 on a 1920x1080 wall
    double above;      ///< em of ink above the baseline
    double below;      ///< em of ink below the baseline
    double minDesignPx = 0;   ///< hard floor of the size whatever the layout does (0: none); the rows reserve room for it
    double softFloor = 0;     ///< the size the role keeps while the wall yields room (M-G2 stage 2); crossed only in stage 7, the crowded corner (rule R4)
    double bandEm() const { return above + below; }
    /// The design size at an effective text scale: never below the hard floor, nor below `softFloorScale` x the soft floor (0: no soft floor, the
    /// painter's call; 1: the full soft floor; between: stage 7 lowering every soft floor together).
    double designAt(double scale, double softFloorScale = 0) const { return std::max({designPx * scale, softFloor * softFloorScale, minDesignPx}); }
};
RoleSpec roleSpec(TextRole role);

/// The clock keeps at least this much height (design px of a 1080 high wall, scaled by the unit): the text-size setting is a preference that
/// the wall honours as far as it can without shrinking the clock below it (rule R1: 150 everywhere).
inline constexpr double kClockMinDesignPx = 150;
/// The clock's late emergency step (rule R1, M-G2 stage 5): only after every other yield but the five times', in the crowded corners.
inline constexpr double kClockEmergencyDesignPx = 132;
inline constexpr double kLowestTextScale = 0.5;
/// The gap between two rows at the wall's targets, and the nominal gap between the large line's pill and what is under it: one number, so that the pill, an
/// event's strip and the five cells stand evenly on an ordinary day and on an occasion.
inline constexpr double kRowGapDesignPx = 12;
inline constexpr double kNextPadDesignPx = 30;

struct LayoutInput {
    QSize size;
    double textScale = 1.25;
    bool bannerVisible = false;      ///< the announcement banner is on screen (one predicate for layout and paint)
    bool hasLogo = false;
    bool hasLocation = true;
    bool restoreWarning = false;     ///< the settings were restored, or the restore is incomplete: the shared notice row, below the time's row (ruling 834)
    bool restoreIncomplete = false;  ///< the row's text is the "run it again" one (no change of geometry)
    bool updateNotice = false;       ///< the last update's note (D8): it takes the same row as the restore warning, so a second notice never adds one
    bool securityFile = false;       ///< the security file cannot be read (UX-B6): the same row again, never a second one
    bool defaultLocationWarning = false;
    bool timeWarning = false;
    bool hasEvent = true;
    bool eventToday = false;         ///< the event is today's (EventLine::today): its strip is never hidden (M-G2 D5); meaningful only with hasEvent
    bool prayersAvailable = true;    ///< false: a message replaces the next-prayer block and the cells
    bool hasNext = true;
    double clockMinDesignPx = kClockMinDesignPx;              ///< the constants, except in the compare sheets' variants (M-G2 section 5); no golden changes them
    double clockEmergencyDesignPx = kClockEmergencyDesignPx;
};

struct WallLayout {
    QSize size;
    double unit = 1;
    double textScale = 1;      ///< the secondary scale s: every role but the five times; the operator's, reduced as the wall yields room (M-G2 D1)
    double timesScale = 1;     ///< the five times' scale r: the operator's, lowered only at stage 6 and never below 1 + 0.5 (S - 1) (rule R2)
    double softFloorScale = 0; ///< how much of the soft floors this layout keeps (RoleSpec::designAt): 1 normally, below 1 only when `crowded`
    int stage = 0;             ///< the ladder stage that gave this layout (computeLayout): 0 targets, 1 tile band, 2 secondary text, 3 upcoming strip,
                               ///< 4 compaction, 5 clock emergency, 6 five times, 7 soft floors off, 8 degraded
    bool eventHidden = false;  ///< an upcoming event's strip yielded its room (stage 3; never on the event's own day)
    bool emergency = false;    ///< the clock may be below clockMin, down to clockEmergency (stage 5 and after)
    bool crowded = false;      ///< secondary text went below its soft floors (stage 7 and after: the R4 corner)
    bool degraded = false;     ///< outside the tested domain: even the end of the ladder leaves the clock less than clockEmergency
    int cellCount = 0;

    QRectF frameOuter, frameInner;
    QRectF banner, bannerText, bannerClose;
    QRectF masthead, mastheadTitle, ruleStart, ruleEnd, starStart, starEnd;
    /// `restoreWarning` is the masthead's one shared notice row: a restore warning, else the last update's note (WallState noticeRowFor).
    QRectF location, restoreWarning, defaultWarning, timeWarning, dates;
    QRectF logo;
    QRectF corners[4];         ///< top-left, top-right, bottom-left, bottom-right; the top-right one is empty when the logo takes it, the bottom-left one
                               ///< always (the menu pill's corner, B15)
    QRectF menuPill;           ///< the shell's menu pill («القائمة»), always there; a zone the rows keep clear of only while `pillRoom` (B15)
    bool pillRoom = true;      ///< the rows keep clear of the pill; the first room the ladder gives up (ruling 864), after which it lies over the corner as in 1.0.3
    QRectF clockZone, clock;
    QRectF nextBlock, countdown, unavailable;   ///< the next line: one box, `countdown` is all of it (the widget repaints either)
    QRectF eventStrip;
    QRectF tileBand, prayerRow;
    QVector<QRectF> cells;
    QRectF salawat;

    /// Rectangles that must not overlap each other (the text-bearing zones), for the layout test.
    QVector<QRectF> zones() const;
    /// The design size this layout gave a role: the five times at `timesScale`, every other role at `textScale` with `softFloorScale` of its soft floor.
    double designPx(TextRole role) const;
};

/// One point of the ladder: the knobs a layout is computed at (M-G2 section 3). `gap` is the row gap and `nextPad` the next block's padding, in
/// design px; `tile` and `event` say whether the tile band and the event strip keep their room, `pillRoom` whether the rows keep clear of the
/// menu pill.
struct LayoutKnobs {
    double s = 1.25;
    double r = 1.25;
    bool tile = true;
    bool event = true;
    bool pillRoom = true;
    double gap = kRowGapDesignPx;
    double nextPad = kNextPadDesignPx;
    double softFloorScale = 1;
};

/// The geometry at fixed knobs, with no search: what computeLayout bisects over. Exposed so that the tests can check the ladder's decisions
/// against the geometry itself.
WallLayout layoutWith(const LayoutInput& in, const LayoutKnobs& knobs);

/// The layout of `in`: the targets of the operator's text size if the clock keeps clockMin, else the first stage of the ladder whose
/// fully-yielded end leaves the clock its minimum, bisected inside that stage. A pure function of `in`.
WallLayout computeLayout(const LayoutInput& in);

}  // namespace mithnah::wall
