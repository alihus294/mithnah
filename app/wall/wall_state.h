// What the wall shows at one instant: strings and flags only, no geometry, no colours (those come from wall_layout and the theme).
// A WallState is a pure function of (config, instant, data): wall_model.h. Two states are compared field group by field group
// (changedGroups) so the widget repaints only the rectangles whose content changed.
#pragma once

#include <QPoint>
#include <QString>
#include <QVector>

#include "theme/tokens.h"
#include "wall/wall_layout.h"

namespace mithnah::wall {

struct PrayerCell {
    QString key;     ///< fajr sunrise dhuhr maghrib midnight
    QString name;
    QString time;    ///< "٠٥:١٢ ص" or "--:--"
    bool next = false;
    bool operator==(const PrayerCell& o) const { return key == o.key && name == o.name && time == o.time && next == o.next; }
    bool operator!=(const PrayerCell& o) const { return !(*this == o); }
};

enum class PrayerAvailability {
    Available,
    UnavailableHere,   ///< polar guard / invalid result: the friendly "not available at this latitude" state
    NoData,            ///< the region or zone data could not be read, or the config cannot be calculated
};

/// What the clock row of the wall asks about, most important first (ruling 104): a wrong date or a lost correction (ClockDate) says more about the
/// prayer times than a zone mismatch does, so it wins when both are raised. NoTimeSource is the broken install of ruling 105.
enum class TimeWarning { None, ZoneOffset, ClockDate, NoTimeSource };

/// The ONE place that orders the time warnings: from the bits of time::TimeReading::warnings to the single warning shown. Anything that shows a
/// clock warning (the wall, the phone page's clockWarning) calls this instead of testing the bits in its own order:
///   kTimeWarningCorrectionUnconfirmed | kTimeWarningBeforeLastSeen | kTimeWarningBeforeBuild  ->  ClockDate
///   kTimeWarningOsOffsetDisagrees                                                              ->  ZoneOffset
/// (NoTimeSource has no bit: it is the controller's own state when no time source could be made.)
TimeWarning timeWarningFor(unsigned timeWarningBits);

struct EventLine {
    bool today = false;      ///< today's event (kind label + title) or the upcoming one (label, days, title, meta)
    QString kind;            ///< today: شهادة / ولادة / عيد / مناسبة
    QString title;
    bool honorific = false;
    QString daysLabel;       ///< upcoming only
    QString meta;            ///< upcoming only: "٣ رجب"
    bool operator==(const EventLine& o) const {
        return today == o.today && kind == o.kind && title == o.title && honorific == o.honorific && daysLabel == o.daysLabel && meta == o.meta;
    }
};

struct WallState {
    qint64 utcMs = 0;
    bool twelveHour = true;

    // header
    QString mosqueName;
    QString locationName;
    bool defaultLocation = false;
    TimeWarning timeWarning = TimeWarning::None;
    bool restoreWarning = false;   ///< the settings on the wall are an older backup or the defaults (WallController::setRestoreWarning)
    bool restoreIncomplete = false;   ///< a backup restore was cut off (ruling 110, WallController::setRestoreIncomplete); wins the shared notice row
    QString hijri;
    QString gregorian;

    // clock zone
    QString clockTime;
    QString clockSuffix;
    QPoint drift;                 ///< design px, burn-in protection (applies to the whole clock zone)
    bool hasNext = false;
    QString nextName;
    QString nextTime;
    QString countdown;            ///< "بعد ٣ ساعة و ٢٥ دقيقة"
    qint64 nextAtMs = 0;

    // footer
    PrayerAvailability prayers = PrayerAvailability::Available;
    QVector<PrayerCell> cells;    ///< fajr, sunrise, dhuhr, maghrib, midnight (the widget drops sunrise when narrow); empty unless Available

    // event strip
    bool hasEvent = false;
    EventLine event;

    // look
    theme::Occasion occasion = theme::Occasion::Normal;       ///< effective (override, else today's event)
    theme::Occasion autoOccasion = theme::Occasion::Normal;   ///< from today's events alone (what the theme controller needs)

    // announcement (config)
    bool bannerEnabled = false;
    QString announcement;
    int announcementHideSeconds = 0;
};

/// Field groups of a WallState, for partial repaints.
enum Group : unsigned {
    kGroupNone = 0,
    kGroupMasthead = 1u << 0,    ///< mosque name, location, warnings
    kGroupDates = 1u << 1,
    kGroupClock = 1u << 2,       ///< clock digits, suffix, drift
    kGroupNextBlock = 1u << 3,   ///< label, prayer name and time (not the countdown)
    kGroupCountdown = 1u << 4,
    kGroupRow = 1u << 5,         ///< prayer cells, availability
    kGroupEvent = 1u << 6,
    kGroupLook = 1u << 7,        ///< occasion: everything repaints
    kGroupBanner = 1u << 8,      ///< enabled flag or text: the layout may change
};

unsigned changedGroups(const WallState& before, const WallState& after);

/// Which optional rows a state needs: the one place that turns a WallState into a LayoutInput (the widget and the golden tests use it).
LayoutInput layoutInputFor(const WallState& state, const QSize& size, double textScale, bool bannerVisible, bool hasLogo);

}  // namespace mithnah::wall
