// The approved wall's geometry (ruling 887) as a pure function of (window size, text size, what is on the wall): no fonts, no clock, no widgets.
// The channel painted on the plate divides NOW (the clock, the mosque, the date) from the PRAYERS under it. Every text has a Slot: the box its
// ink must stay in, the baseline it stands on, and its nominal size; the painter only makes a text smaller, never larger, to fit its box.
//
// Design numbers are pixels of a 1920x1080 wall and are the approved design's own; `unit` = min(w/1920, h/1080) turns them into real pixels. A
// taller window gives its extra height to the two zones in the proportion the channel divides them.
#pragma once

#include <QRectF>
#include <QSize>
#include <QString>
#include <QVector>

#include "theme/tokens.h"

namespace mithnah::wall {

enum class TextRole { MosqueName, Date, Gregorian, Clock, CellName, CellTime, NextName, NextTime, Remaining, Bottom, Notice, Unavailable };

/// The approved sizes, in design px at the text size "large" (the default).
namespace design {
inline constexpr double kClock = 350;
inline constexpr double kMosque = 72, kMosqueLong = 48, kMosqueLongest = 40;
inline constexpr double kDate = 72, kGregorian = 54;
inline constexpr double kCellName = 72, kCellNameMost = 76, kCellTime = 136;   // a waiting name takes no more: the room is the times'
inline constexpr double kNextName = 88, kNextTime = 192, kRemaining = 74;
inline constexpr double kBottom = 54, kTodayEvent = 72, kBottomTwoLines = 48;
inline constexpr double kNotice = 64;   // a warning is read from across the hall: the same at every text size
inline constexpr double kUnavailable = 68;
inline constexpr double kNextWidth = 572;                         // of the remaining time under the next prayer's
inline constexpr double kColumnsMargin = 48, kMargin = 96;
/// What stands clear between two prayers beside each other: of the waiting times' size between the times, in px between the names.
inline constexpr double kTimesGapEm = 0.35, kNamesGap = 24;
}  // namespace design

/// The text size the design was drawn at: textScale 1.25 ("large") gives the numbers above, the other settings scale every text but the clock.
inline constexpr double kDesignTextScale = 1.25;
/// Rule R1: whatever the wall says and at every window size, the clock keeps at least this size (design px).
inline constexpr double kClockMinDesignPx = 150;

/// The width of a time as the wall draws it, in em: the bold digits' advances and the colon's. A table, so that the layout needs no font; a text that
/// is no time gets the widest time's. The tests hold it, and the names' (nameEm), against the font.
double timeEm(const QString& time);
/// The width of the bold name in column `cell` (fajr, sunrise, dhuhr, maghrib, midnight), in em.
double nameEm(int cell);

struct LayoutInput {
    QSize size;
    double textScale = kDesignTextScale;
    bool hasLogo = false;
    double logoAspect = 1;           ///< width / height of the logo
    bool notice = false;             ///< the one warning row (noticeRowFor)
    bool announcement = false;       ///< an announcement is on the wall
    int announcementLines = 1;       ///< 1 or 2: the lines one page of it takes (WallPainter::announcement)
    bool prayersAvailable = true;    ///< false: a sentence takes the prayers' place
    int cells = 5;
    int next = -1;                   ///< which cell is the next prayer, or -1 (the time is not certain): five equal sizes then
    QVector<double> timeEms;         ///< the width of each cell's time (timeEm); a cell without one counts as the widest
    /// Beside a notice an announcement shows one line at a time: the prayers come before it.
    int announcementMaxLines() const { return notice ? 1 : 2; }
    bool operator==(const LayoutInput& o) const {
        return size == o.size && textScale == o.textScale && hasLogo == o.hasLogo && logoAspect == o.logoAspect && notice == o.notice &&
               announcement == o.announcement &&
               announcementLines == o.announcementLines && prayersAvailable == o.prayersAvailable && cells == o.cells && next == o.next && timeEms == o.timeEms;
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
    double content = 1;      ///< the prayers' own factor: textFactor, or less when a warning takes room from them or the times would crowd each other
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
    Slot notice;                      ///< the warning row, right under the channel
    QRectF prayerRow;                 ///< everything under it and above the bottom line
    QRectF unavailable;               ///< the sentence in the prayers' place
    double unavailablePx = 0;
    QRectF bottom;                    ///< the bottom line's whole area, both lines of an announcement
    Slot bottomLine, bottomUpper;     ///< its line, and the line above it for an announcement in two
    Slot bottomLarge;                 ///< an event of today
    QRectF bottomClose;               ///< the announcement's close mark
    QRectF menu;                      ///< the shell's «القائمة» (shell::menuPillRect)

    /// The rectangles that must not overlap each other.
    QVector<QRectF> zones() const;
};

WallLayout computeLayout(const LayoutInput& in);

}  // namespace mithnah::wall
