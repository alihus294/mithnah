#include "wall/wall_state.h"

#include "time/time_source.h"
#include "wall/wall_strings.h"

namespace mithnah::wall {

TimeWarning timeWarningFor(unsigned bits) {
    switch (time::trustOf(bits)) {
        case time::TimeTrust::Trusted: return TimeWarning::None;
        case time::TimeTrust::Zone: return TimeWarning::ZoneOffset;
        case time::TimeTrust::Unset: return TimeWarning::ClockUnset;
        case time::TimeTrust::Doubt: break;
    }
    return TimeWarning::ClockDoubt;
}

QString timeWarningText(TimeWarning w) {
    switch (w) {
        case TimeWarning::ZoneOffset: return strings::timeZoneWarning();
        case TimeWarning::ClockDoubt: return strings::clockDoubtWarning();
        case TimeWarning::ClockUnset: return strings::clockUnsetWarning();
        case TimeWarning::NoTimeSource: return strings::noTimeSourceWarning();
        case TimeWarning::None: break;
    }
    return QString();
}

QString prayersMissingText(PrayerAvailability a) {
    switch (a) {
        case PrayerAvailability::UnavailableHere: return strings::prayersUnavailable();
        case PrayerAvailability::NoData: return strings::prayersNoData();
        case PrayerAvailability::ClockUnset: return strings::clockUnsetSentence();
        case PrayerAvailability::Available: break;
    }
    return QString();
}

bool isMartyrdom(const EventLine& e) { return e.today && e.kind == strings::eventKindShahadah(); }

QString eventLineText(const EventLine& e) {
    if (!e.today) return e.daysLabel + QStringLiteral(": ") + e.title;
    // "ولادة: مولد ..." would say it twice as well
    const bool said = e.title.contains(e.kind) || (e.kind == QStringLiteral("ولادة") && e.title.contains(QStringLiteral("مولد")));
    return e.kind.isEmpty() || said ? e.title : e.kind + QStringLiteral(": ") + e.title;
}

unsigned changedGroups(const WallState& a, const WallState& b) {
    unsigned g = kGroupNone;
    if (a.mosqueName != b.mosqueName || a.locationName != b.locationName || a.defaultLocation != b.defaultLocation || a.timeWarning != b.timeWarning ||
        a.restoreWarning != b.restoreWarning || a.restoreIncomplete != b.restoreIncomplete || a.updateNote != b.updateNote || a.securityFile != b.securityFile || visibleNotice(a) != visibleNotice(b))
        g |= kGroupMasthead;
    if (a.hijri != b.hijri || a.gregorian != b.gregorian || a.wallDate != b.wallDate || a.wallGregorian != b.wallGregorian) g |= kGroupDates;
    if (a.clockTime != b.clockTime || a.clockSuffix != b.clockSuffix || a.wallClock != b.wallClock) g |= kGroupClock;
    if (a.drift != b.drift) g |= kGroupClock | kGroupNextBlock | kGroupCountdown;   // the whole clock zone moves
    if (a.hasNext != b.hasNext || a.nextLabel != b.nextLabel || a.nextName != b.nextName || a.nextTime != b.nextTime) g |= kGroupNextBlock;
    if (a.countdown != b.countdown) g |= kGroupCountdown;
    if (a.prayers != b.prayers || a.cells != b.cells) g |= kGroupRow;
    if (a.hasEvent != b.hasEvent || !(a.event == b.event) || a.secondTurn != b.secondTurn) g |= kGroupEvent;
    if (a.occasion != b.occasion || a.look != b.look) g |= kGroupLook;
    if (a.bannerEnabled != b.bannerEnabled || a.announcement != b.announcement || a.announcementHideSeconds != b.announcementHideSeconds)
        g |= kGroupBanner;
    if (a.twelveHour != b.twelveHour) g |= kGroupClock | kGroupRow | kGroupNextBlock;
    return g;
}

NoticeRow noticeRowFor(const WallState& s) {
    if (s.restoreIncomplete) return NoticeRow::RestoreIncomplete;
    if (s.securityFile) return NoticeRow::SecurityFile;
    if (s.restoreWarning) return NoticeRow::RestoreWarning;
    if (s.updateNote == UpdateNote::RolledBack) return NoticeRow::RolledBack;
    if (s.updateNote == UpdateNote::Updated) return NoticeRow::Updated;
    return NoticeRow::None;
}

NoticeRow visibleNotice(const WallState& s) {
    const NoticeRow row = noticeRowFor(s);
    if (!s.defaultLocation) return row;
    if (row == NoticeRow::None) return NoticeRow::DefaultLocation;
    const bool news = row == NoticeRow::RolledBack || row == NoticeRow::Updated;
    return news != s.minorNoticeTurn ? NoticeRow::DefaultLocation : row;
}

LayoutInput layoutInputFor(const WallState& s, const QSize& size, double textScale, bool bannerVisible, bool hasLogo) {
    LayoutInput in;
    in.size = size;
    in.textScale = textScale;
    in.announcement = bannerVisible;
    in.hasLogo = hasLogo;
    in.timeWarning = s.timeWarning != TimeWarning::None;
    in.notice = visibleNotice(s) != NoticeRow::None;        // one row, whatever it says (rulings 817, 834)
    in.eventToday = s.hasEvent && s.event.today;
    in.prayersAvailable = s.prayers == PrayerAvailability::Available;
    in.cells = s.cells.isEmpty() ? 5 : s.cells.size();
    for (int i = 0; i < s.cells.size(); ++i)
        if (s.cells[i].next) in.next = i;
    return in;
}

}  // namespace mithnah::wall
