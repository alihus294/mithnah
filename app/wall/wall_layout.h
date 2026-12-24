// The approved wall's geometry (ruling 887) as a pure function of (window size, text size, what is on the wall): no fonts, no clock, no widgets.
// The channel painted on the plate divides NOW (the clock, the mosque, the date) from the PRAYERS under it. Every text has a Slot: the box its
// ink must stay in, the baseline it stands on, and its nominal size; the painter only makes a text smaller, never larger, to fit its box.
//
// Design numbers are pixels of a 1920x1080 wall and are the approved design's own; `unit` = min(w/1920, h/1080) turns them into real pixels. A
// taller window gives its extra height to the two zones in the proportion the channel divides them.
#pragma once

#include <QRectF>
#include <QSize>
#include <QVector>

#include "theme/tokens.h"

namespace mithnah::wall {

enum class TextRole { MosqueName, Date, Gregorian, Clock, CellName, CellTime, NextName, NextTime, Remaining, Bottom, Notice, Unavailable };

/// The approved sizes, in design px at the text size "large" (the default).
namespace design {
inline constexpr double kClock = 350;
inline constexpr double kMosque = 72, kMosqueLong = 48, kMosqueLongest = 40;
inline constexpr double kDate = 72, kGregorian = 54;
inline constexpr double kCellName = 68, kCellTime = 104;
inline constexpr double kNextName = 88, kNextTime = 144, kRemaining = 74;
inline constexpr double kBottom = 54, kMartyrdom = 72, kBottomTwoLines = 48;
inline constexpr double kNotice = 44;
inline constexpr double kUnavailable = 68;
inline constexpr double kNextColumn = 610, kMidnightColumn = 320, kColumnsMargin = 72, kMargin = 96;
}  // namespace design

/// The text size the design was drawn at: textScale 1.25 ("large") gives the numbers above, the other settings scale every text but the clock.
inline constexpr double kDesignTextScale = 1.25;
/// Rule R1: whatever the wall says and at every window size, the clock keeps at least this size (design px).
inline constexpr double kClockMinDesignPx = 150;

struct LayoutInput {
    QSize size;
    double textScale = kDesignTextScale;
    bool hasLogo = false;
    double logoAspect = 1;           ///< width / height of the logo
    bool timeWarning = false;
    bool notice = false;             ///< the one shared notice row (noticeRowFor): restore, security file, the last update
    bool defaultLocationWarning = false;
    bool eventToday = false;
    bool announcement = false;       ///< an announcement is on the wall
    int announcementLines = 1;       ///< 1 or 2: the lines one page of it takes (WallPainter::announcement)
    bool prayersAvailable = true;    ///< false: a sentence takes the prayers' place
    int cells = 5;
    int next = -1;                   ///< which cell is the next prayer, or -1 (the time is not certain): five equal columns then
    /// Beside two notices or three an announcement shows one line at a time: the prayers come before it.
    int announcementMaxLines() const { return int(timeWarning) + int(notice) + int(defaultLocationWarning) >= 2 ? 1 : 2; }
    bool operator==(const LayoutInput& o) const {
        return size == o.size && textScale == o.textScale && hasLogo == o.hasLogo && logoAspect == o.logoAspect && timeWarning == o.timeWarning && notice == o.notice &&
               defaultLocationWarning == o.defaultLocationWarning && eventToday == o.eventToday && announcement == o.announcement &&
               announcementLines == o.announcementLines && prayersAvailable == o.prayersAvailable && cells == o.cells && next == o.next;
    }
    bool operator!=(const LayoutInput& o) const { return !(*this == o); }
};

/// Where one line of text goes, in device px. An empty box: the text is not on this wall.
struct Slot {
    QRectF box;        ///< its ink stays inside
    double base = 0;   ///< the baseline
    double px = 0;     ///< the nominal size
    bool isEmpty() const { return box.isEmpty(); }
};

struct WallLayout {
    QSize size;
    double unit = 1;
    double textFactor = 1;   ///< the text size against the design's: 0.8, 1, 1.2
    double content = 1;      ///< the prayers' own factor: textFactor, or less when notices take room from them
    double channel = 0;      ///< the middle of the painted channel

    QRectF logo;
    Slot clock;                       ///< its box holds the burn-in drift too
    Slot mosque;                      ///< the name in one line
    QVector<Slot> mosqueTwo, mosqueThree;   ///< or in two, or in three
    int announcementMaxLines = 2;
    Slot date, gregorian;
    struct Cell {
        QRectF box;
        Slot name, time;
        bool next = false;
    };
    QVector<Cell> cells;              ///< fajr first, at the right
    Slot remaining;                   ///< under the next prayer's time
    QRectF prayerRow;                 ///< everything under the channel and above the notices
    QRectF unavailable;               ///< the sentence in the prayers' place
    double unavailablePx = 0;
    Slot timeWarning, notice, defaultWarning;   ///< in this order, from the top
    QRectF bottom;                    ///< the bottom line's whole area, both lines of an announcement
    Slot bottomLine, bottomUpper;     ///< its line, and the line above it for an announcement in two
    Slot bottomLarge;                 ///< a martyrdom
    QRectF bottomClose;               ///< the announcement's close mark
    QRectF menu;                      ///< the shell's «القائمة» (shell::menuPillRect)

    /// The rectangles that must not overlap each other.
    QVector<QRectF> zones() const;
};

WallLayout computeLayout(const LayoutInput& in);

}  // namespace mithnah::wall
