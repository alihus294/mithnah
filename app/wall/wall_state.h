// What the wall shows at one instant: strings and flags only, no geometry, no colours (those come from wall_layout and the theme).
// A WallState is a pure function of (config, instant, data): wall_model.h. Two states are compared field group by field group
// (changedGroups) so the widget repaints only the rectangles whose content changed.
#pragma once

#include <QPoint>
#include <QString>
#include <QVector>

#include "theme/tokens.h"
#include "wall/wall_layout.h"
#include "wall/wall_looks.h"

namespace mithnah::wall {

struct PrayerCell {
    QString key;     ///< fajr sunrise dhuhr maghrib midnight
    QString name;
    QString time;    ///< "٠٥:١٢ ص" or "--:--": the whole time (the model's tests read it; the painter draws `digits` and `suffix`, and this only if `digits` is empty)
    QString digits;  ///< "٠٥:١٢" or "--:--": the run the five cells share one size for (M-G2 D3)
    QString suffix;  ///< "ص" / "م" with the 12 h clock, drawn as its own run at 0.6 of the digits (rule R7); empty with 24 h and with no time
    QString wallName;   ///< the full name the wall draws ("منتصف الليل"); `name` is the short form
    QString wallTime;   ///< what the wall draws: "٥:١٢" (wallTimeText); in the next cell the NEXT instant's time, which after midnight's is tomorrow's fajr
    bool next = false;
    bool operator==(const PrayerCell& o) const {
        return key == o.key && name == o.name && time == o.time && digits == o.digits && suffix == o.suffix && wallName == o.wallName && wallTime == o.wallTime && next == o.next;
    }
    bool operator!=(const PrayerCell& o) const { return !(*this == o); }
};

enum class PrayerAvailability {
    Available,
    UnavailableHere,   ///< polar guard / invalid result: the friendly "not available at this latitude" state
    NoData,            ///< the region or zone data could not be read, or the config cannot be calculated; wins over ClockUnset (ruling 624)
    ClockUnset,        ///< the time is certainly wrong: no times are shown until somebody sets it. Not a fault of the install (the health guard)
};

/// What the clock row of the wall says: one value for each time::TimeTrust that is not Trusted. A wrong or doubtful clock says more about the prayer
/// times than a zone mismatch does (ruling 104), so trustOf() puts it first. NoTimeSource is the broken install of ruling 105.
enum class TimeWarning { None, ZoneOffset, ClockDoubt, ClockUnset, NoTimeSource };

/// The time warning of time::TimeReading::warnings, through time::trustOf() (rulings 549, 624): the order of the bits, and what a bit nobody knows
/// counts as, are decided there. Anything that shows a clock warning (the wall, the phone page's clockWarning) calls this instead of testing bits.
/// (NoTimeSource has no bit: it is the controller's own state when no time source could be made.)
TimeWarning timeWarningFor(unsigned timeWarningBits);

/// What the wall says about the last update (D8, ruling 569): one value, whichever happened last; its words are strings::updateDone() and
/// strings::updateRolledBack(). The integration reads it from the update ledger (UpdateController::notice(), saved, its day counted only while the row is drawn: ruling 815).
enum class UpdateNote { None, Updated, RolledBack };

/// The event as the bottom line says it, nothing twice: today the title, with the kind before it only when the title does not say it; else
/// "بعد ٣٣ يوماً: ..." with the title.
struct EventLine;
QString eventLineText(const EventLine& event);
/// Today's event is a martyrdom: the line is drawn at its largest.
bool isMartyrdom(const EventLine& event);

/// The sentence of the warning row; empty for None.
QString timeWarningText(TimeWarning warning);
/// The sentence in the place of the prayer times; empty for Available.
QString prayersMissingText(PrayerAvailability prayers);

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
    /// The note of the last update, as the wall shows it: None while a warning about the time or about the prayer times is due (computeWall), because
    /// those are what a person at the wall must act on. It shares the restore warning's row, which wins it (noticeRowFor).
    UpdateNote updateNote = UpdateNote::None;
    /// The security file cannot be read (UX-B6, ruling 817), said only after the quiet re-reads failed (Integration::lookAtSecurityFile). It shares the notice
    /// row: below an unfinished restore, above the restore warning and the update's note. It never hides a time warning and is never hidden by one.
    bool securityFile = false;
    QString hijri;
    QString gregorian;
    QString wallDate;       ///< "الاثنين ٧ شوال" / "ليلة الثلاثاء ٨ شوال": the wall's first date line (the weekday alone when there is no Hijri date)
    QString wallGregorian;  ///< "١٥ مارس"

    // clock zone
    QString clockTime;
    QString clockSuffix;
    QString wallClock;            ///< the clock as the wall draws it: "٧:٣٠", no leading zero and no ص / م
    QPoint drift;                 ///< design px, burn-in protection (applies to the whole clock zone)
    bool hasNext = false;
    QString nextLabel;            ///< the line above the next block (B16: it names a time, not a prayer, for sunrise and midnight); set and cleared with nextName
    QString nextName;
    QString nextTime;
    QString countdown;            ///< "بعد ٣ ساعات و ٢٥ دقيقة" (remainingText); drawn only under a next cell, so timeUnconfirmed() is never on the wall: its notice says why
    qint64 nextAtMs = 0;

    // footer
    PrayerAvailability prayers = PrayerAvailability::Available;
    QVector<PrayerCell> cells;    ///< fajr, sunrise, dhuhr, maghrib, midnight (all five are shown at every width); empty unless Available

    // event strip
    bool hasEvent = false;
    EventLine event;
    bool minorNoticeTurn = false;   ///< the less serious of two notices has the shared line now (wall_turns.h, visibleNotice)
    bool secondTurn = false;      ///< whose minute it is on the bottom line (wall_turns.h bottomLineFor)

    // look
    theme::Occasion occasion = theme::Occasion::Normal;       ///< effective (override, else today's event)
    theme::Occasion autoOccasion = theme::Occasion::Normal;   ///< from today's events alone (what the theme controller needs)

    Look look = Look::Day;                                    ///< the plate and the three text colours (wall_looks.h)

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
    kGroupEvent = 1u << 6,       ///< the event and whose turn the bottom line is
    kGroupLook = 1u << 7,        ///< look or occasion: everything repaints
    kGroupBanner = 1u << 8,      ///< enabled flag or text: the layout may change
};

unsigned changedGroups(const WallState& before, const WallState& after);

/// What the masthead's one shared notice row says, in the order of what a person at the wall has to do first: a restore that was cut off, a security file
/// that cannot be read (ruling 817), an older backup, then the last update (a rollback before a success, as it is the one that happened last when both
/// are there). None: the row does not exist.
enum class NoticeRow { None, RestoreIncomplete, SecurityFile, RestoreWarning, RolledBack, Updated, DefaultLocation };
NoticeRow noticeRowFor(const WallState& state);
/// What the one shared line says at this minute: noticeRowFor or the default location. When both are due they take turns, so neither is dropped and the prayers
/// keep their room: the more serious one (the location is wrong before an update's news, right after a fault) has two minutes of three. A warning about the
/// time is not among them: it has a line of its own, always (rulings 817, 887).
NoticeRow visibleNotice(const WallState& state);

/// Which optional rows a state needs: the one place that turns a WallState into a LayoutInput (the widget and the golden tests use it).
LayoutInput layoutInputFor(const WallState& state, const QSize& size, double textScale, bool bannerVisible, bool hasLogo);

}  // namespace mithnah::wall
