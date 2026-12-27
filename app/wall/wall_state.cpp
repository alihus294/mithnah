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

namespace {
/// A title of two parts whose second begins with the first ("X — X of so and so") says it twice: the second part says it all. "ال" on the first makes no difference.
QString titleOnce(const QString& title) {
    const QString dash = QStringLiteral(" — "), article = QStringLiteral("ال");
    const int at = title.indexOf(dash);
    if (at <= 0) return title;
    const QString rest = title.mid(at + dash.size()).trimmed();
    auto bare = [&](const QString& word) { return word.startsWith(article) ? word.mid(article.size()) : word; };
    return bare(rest.section(QLatin1Char(' '), 0, 0)) == bare(title.left(at).trimmed()) ? rest : title;
}
}  // namespace

QString eventLineText(const EventLine& e) {
    const QString title = titleOnce(e.title);
    if (!e.today) return e.daysLabel + QStringLiteral(": ") + title;
    // "ولادة: مولد ..." would say it twice as well
    const bool said = title.contains(e.kind) || (e.kind == QStringLiteral("ولادة") && title.contains(QStringLiteral("مولد")));
    return e.kind.isEmpty() || said ? title : e.kind + QStringLiteral(": ") + title;
}

unsigned changedGroups(const WallState& a, const WallState& b) {
    unsigned g = kGroupNone;
    if (a.mosqueName != b.mosqueName || a.locationName != b.locationName || a.defaultLocation != b.defaultLocation || a.timeWarning != b.timeWarning ||
        noticeRowFor(a) != noticeRowFor(b))
        g |= kGroupMasthead;
    if (a.hijri != b.hijri || a.gregorian != b.gregorian || a.wallDate != b.wallDate || a.wallGregorian != b.wallGregorian) g |= kGroupDates;
    if (a.clockTime != b.clockTime || a.clockSuffix != b.clockSuffix || a.wallClock != b.wallClock) g |= kGroupClock;
    if (a.drift != b.drift) g |= kGroupClock;   // only the clock moves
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
    switch (s.timeWarning) {
        case TimeWarning::ZoneOffset:
        case TimeWarning::ClockDoubt: return NoticeRow::Time;
        case TimeWarning::ClockUnset: return s.prayers == PrayerAvailability::ClockUnset ? NoticeRow::None : NoticeRow::Time;
        case TimeWarning::NoTimeSource: return NoticeRow::NoTimeData;
        case TimeWarning::None: break;
    }
    if (s.restoreIncomplete) return NoticeRow::RestoreIncomplete;
    if (s.restoreWarning) return NoticeRow::RestoreWarning;
    return s.defaultLocation ? NoticeRow::DefaultLocation : NoticeRow::None;
}

QString noticeText(NoticeRow row) {
    switch (row) {
        case NoticeRow::Time: return strings::timeInDoubt();
        case NoticeRow::NoTimeData: return strings::noTimeData();
        case NoticeRow::RestoreIncomplete: return strings::restoreIncomplete();
        case NoticeRow::RestoreWarning:
        case NoticeRow::DefaultLocation: return strings::placeInDoubt();
        case NoticeRow::None: break;
    }
    return QString();
}

LayoutInput layoutInputFor(const WallState& s, const QSize& size, double textScale, bool bannerVisible, bool hasLogo) {
    LayoutInput in;
    in.size = size;
    in.textScale = textScale;
    in.announcement = bannerVisible;
    in.hasLogo = hasLogo;
    in.notice = noticeRowFor(s) != NoticeRow::None;
    in.prayersAvailable = s.prayers == PrayerAvailability::Available;
    in.cells = s.cells.isEmpty() ? 5 : s.cells.size();
    for (int i = 0; i < s.cells.size(); ++i) {
        if (s.cells[i].next) in.next = i;
        in.timeEms << timeEm(s.cells[i].wallTime);
    }
    return in;
}

}  // namespace mithnah::wall
