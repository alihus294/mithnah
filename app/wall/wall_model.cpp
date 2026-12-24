#include "wall/wall_model.h"

#include <algorithm>

#include "events/occasion.h"
#include "hijri/maghrib_pivot.h"
#include "prayer/prayer_names.h"
#include "prayer/prayer_service.h"
#include "text/arabic_digits.h"
#include "time/time_source.h"
#include "wall/prayer_instants.h"
#include "wall/wall_format.h"
#include "wall/wall_strings.h"
#include "wall/wall_turns.h"

namespace mithnah::wall {

namespace {

using common::UtcMs;

theme::Occasion mapOccasion(events::Occasion o) {
    switch (o) {
        case events::Occasion::Shahadah: return theme::Occasion::Shahadah;
        case events::Occasion::Wiladah: return theme::Occasion::Wiladah;
        case events::Occasion::Eid: return theme::Occasion::Eid;
        case events::Occasion::Normal: break;
    }
    return theme::Occasion::Normal;
}

QString kindLabel(events::EventKind k) {
    switch (k) {
        case events::EventKind::Shahadah: return strings::eventKindShahadah();
        case events::EventKind::Wiladah: return strings::eventKindWiladah();
        case events::EventKind::Eid: return strings::eventKindEid();
        case events::EventKind::Significant:
        case events::EventKind::Other: break;
    }
    return strings::eventKindOther();
}

/// The full name of a cell: the wall has the room for "منتصف الليل" (ruling 887).
QString fullName(const QString& key) {
    for (const prayer::names::Name& n : prayer::names::kAll)
        if (key == QLatin1String(n.key)) return QString::fromUtf8(n.ar);
    return QString();
}

const char* nextKey(prayer::NextPrayerName n) {
    switch (n) {
        case prayer::NextPrayerName::Fajr: return "fajr";
        case prayer::NextPrayerName::Sunrise: return "sunrise";
        case prayer::NextPrayerName::Dhuhr: return "dhuhr";
        case prayer::NextPrayerName::Maghrib: return "maghrib";
        case prayer::NextPrayerName::Midnight: return "midnight";
    }
    return "fajr";
}

}  // namespace

WallComputation computeWall(const WallContext& ctx, const Moment& now) {
    WallComputation out;
    WallState& s = out.state;
    const config::Config& cfg = ctx.config;
    const WallData& data = *ctx.data;

    s.utcMs = now.utc.ms;
    s.twelveHour = cfg.clockFormat == QLatin1String("12");
    const ClockText clk = clockText(now.wall.hour, now.wall.minute, s.twelveHour);
    s.clockTime = clk.time;
    s.clockSuffix = clk.suffix;
    s.wallClock = wallTimeText(now.wall.hour, now.wall.minute, s.twelveHour);
    s.secondTurn = secondTurn(now.utc);
    s.minorNoticeTurn = minorNoticeTurn(now.utc);
    s.drift = burnInDrift(now.utc);
    // typed free text: a telephone number in it keeps its typed order (text::keepPhoneNumbers, ruling 629); any other text is unchanged
    s.mosqueName = text::keepPhoneNumbers(cfg.mosqueName);
    s.locationName = text::keepPhoneNumbers(cfg.location.name);
    s.defaultLocation = isDefaultLocation(cfg);
    s.restoreWarning = ctx.restoreWarning;
    s.restoreIncomplete = ctx.restoreIncomplete;
    s.securityFile = ctx.securityFile;   // drawn with a time warning too, never in its place (ruling 817; the layout holds both at 20 px)
    s.timeWarning = now.noTimeSource ? TimeWarning::NoTimeSource : timeWarningFor(now.warnings);
    // nobody confirmed this time (or it is another zone's): the times stay, but nothing is counted down to them and no cell is pointed at. One
    // function says it for the wall and the phone (item 70, rulings 549 and 807): a phone's time that is kept counts down under a zone warning.
    const bool unsure = !now.noTimeSource && !time::countsDown(time::trustOf(now.warnings), now.tied);
    s.gregorian = gregorianText(now.wall.date);
    s.wallGregorian = wallGregorianText(now.wall.date);
    s.wallDate = strings::weekdayName(common::weekday(now.wall.date));   // until the calendar gives the Hijri day below
    s.bannerEnabled = cfg.features.announcementBanner;
    s.announcement = text::keepPhoneNumbers(cfg.announcementText);
    s.announcementHideSeconds = cfg.announcementAutoHideSeconds;

    // ---- prayer times (the civil date of the mosque's wall clock) ----
    auto local = [&](UtcMs t) {
        return ctx.zone ? ctx.zone->wallAt(t) : common::utcFieldsFromUtcMs(common::plusMs(t, static_cast<std::int64_t>(now.offsetSeconds) * common::kMsPerSecond));
    };
    auto timeText = [&](UtcMs t) {
        const common::CivilDateTime f = local(t);
        return timeOfDayText(f.hour, f.minute, s.twelveHour);
    };

    // one code path with prayer_instants.h (ruling 125): the phone page and the wall read the same instants
    const PrayerDayResult todayRes = prayerDayFor(cfg, data, now.wall.date);
    const std::optional<prayer::PrayerDay>& todayDay = todayRes.day;
    if (!todayDay) s.prayers = todayRes.availability;

    std::optional<prayer::PrayerDay> yesterdayDay;
    if (todayDay) {
        yesterdayDay = prayerDayFor(cfg, data, common::addDays(now.wall.date, -1)).day;
        out.schedule = tracker::scheduleFromDays(yesterdayDay, todayDay);
        out.maghribToday = todayDay->maghrib;

        const prayer::PrayerDay& d = *todayDay;
        auto cell = [&](const char* key, std::optional<UtcMs> t) {
            PrayerCell c;
            c.key = QLatin1String(key);
            c.name = strings::prayerName(c.key);
            c.wallName = fullName(c.key);
            if (t) {
                const common::CivilDateTime f = local(*t);
                const ClockText split = clockText(f.hour, f.minute, s.twelveHour);   // the one split timeOfDayText joins (M-G2 D3)
                c.digits = split.time;
                c.suffix = split.suffix;
                c.time = timeText(*t);
                c.wallTime = wallTimeText(f.hour, f.minute, s.twelveHour);
            } else {
                c.digits = c.time = c.wallTime = strings::noTime();
            }
            s.cells.push_back(c);
        };
        cell("fajr", d.fajr);
        cell("sunrise", d.sunrise);
        cell("dhuhr", d.dhuhr);
        cell("maghrib", d.maghrib);
        cell("midnight", d.midnight);

        std::optional<prayer::NextPrayer> next = prayer::nextPrayerWithinDay(d, now.utc);
        if (!next) {
            const auto t = prayerDayFor(cfg, data, common::addDays(now.wall.date, 1)).day;
            if (t) next = prayer::NextPrayer{prayer::NextPrayerName::Fajr, t->fajr, true};
        }
        if (next) {
            s.hasNext = true;
            s.nextAtMs = next->at.ms;
            const QString key = QLatin1String(nextKey(next->name));
            s.nextLabel = strings::nextPrayerLabel();   // B16 gives sunrise and midnight their own words in 1.0.5, with Q4 (ruling 871 A)
            s.nextName = strings::prayerName(key);
            s.nextTime = timeText(next->at);
            s.countdown = unsure ? strings::timeUnconfirmed() : remainingText(now.utc, next->at);
            const common::CivilDateTime nextLocal = local(next->at);
            for (PrayerCell& c : s.cells) {
                c.next = !unsure && c.key == key;   // tomorrow's fajr highlights the fajr cell, as the old row did
                if (c.next) c.wallTime = wallTimeText(nextLocal.hour, nextLocal.minute, s.twelveHour);   // and says tomorrow's time, which "remaining" counts to
            }
        }
        s.prayers = PrayerAvailability::Available;
    }

    // ---- Hijri date, events, occasion: the maghrib-pivoted day ----
    const hijri::PivotedDay pivot = hijri::pivotedDay(now.wall.date, now.utc, out.maghribToday, cfg.features.maghribPivot);
    std::vector<events::Event> todays;
    if (ctx.calendar) {
        auto h = ctx.calendar->toHijri(pivot.civil);
        if (h.ok()) {
            // "ليلة": the Islamic day began at maghrib, and the night lasts until fajr, so the word also stays after civil midnight
            const bool afterMidnightNight = cfg.features.maghribPivot && yesterdayDay && todayDay && now.utc < todayDay->fajr;
            s.hijri = hijriText(h.value(), pivot.eve || afterMidnightNight);
            s.wallDate = wallDateText(pivot.civil, h.value(), pivot.eve || afterMidnightNight);
        }
        if (data.events) {
            auto te = events::eventsOn(*data.events, *ctx.calendar, pivot.civil);
            if (te.ok()) todays = te.value();
            if (!todays.empty()) {
                const std::int64_t slot = common::floorDiv(now.utc.ms, kEventRotationMs);
                const events::Event& e = todays[static_cast<std::size_t>(slot % static_cast<std::int64_t>(todays.size()))];
                s.hasEvent = true;
                s.event.today = true;
                s.event.kind = kindLabel(e.kind);
                s.event.title = e.titleAr;
                s.event.honorific = isHonorific(e.titleAr);
            } else {
                auto up = events::upcomingEvents(*data.events, *ctx.calendar, pivot.civil);
                if (up.ok() && !up.value().empty()) {
                    const events::UpcomingEvent& u = up.value().front();
                    s.hasEvent = true;
                    s.event.today = false;
                    s.event.title = u.event.titleAr;
                    s.event.honorific = isHonorific(u.event.titleAr);
                    s.event.daysLabel = daysLabel(u.daysAway);
                    s.event.meta = hijriDayMonth(u.hijriTarget);
                }
            }
        }
    }
    // ---- the clock is not set: nothing that was worked out from it is shown, and a wrong date does not dress the wall (ruling 624) ----
    if (s.timeWarning == TimeWarning::ClockUnset) {
        if (s.prayers != PrayerAvailability::NoData) s.prayers = PrayerAvailability::ClockUnset;
        s.cells.clear();
        s.hasNext = false;
        s.nextLabel.clear();
        s.nextName.clear();
        s.nextTime.clear();
        s.countdown.clear();
        s.nextAtMs = 0;
        s.clockTime = strings::noTime();
        s.wallClock = strings::noTime();
        s.clockSuffix.clear();
        s.hijri.clear();
        s.gregorian.clear();
        s.wallDate.clear();
        s.wallGregorian.clear();
        s.hasEvent = false;
        s.event = EventLine();
        todays.clear();
        out.schedule = tracker::PrayerSchedule();   // the tracker chooses no prayer by a time nobody has (ruling 682)
        out.schedule.timeUnset = true;
        out.maghribToday.reset();
    }
    // ---- the last update's note gives way to anything said about the time or the prayer times: those are what a person at the wall has to act on ----
    s.updateNote = s.timeWarning == TimeWarning::None && s.prayers == PrayerAvailability::Available ? ctx.updateNote : UpdateNote::None;
    const events::OccasionOverride ov = events::parseOccasionOverride(cfg.occasionOverride.toStdString());
    s.autoOccasion = mapOccasion(events::occasionFor(todays, events::OccasionOverride::Auto));
    s.occasion = mapOccasion(events::occasionFor(todays, ov));

    std::optional<LookTimes> lookTimes;
    if (todayDay && s.timeWarning != TimeWarning::ClockUnset) lookTimes = LookTimes{todayDay->sunrise, todayDay->maghrib};
    s.look = lookAt(now.utc, lookTimes, s.occasion);

    // ---- the next instant at which anything shown can differ ----
    qint64 delay = common::kMsPerMinute - (static_cast<qint64>(now.wall.second) * 1000 + now.wall.millisecond);   // the clock's next minute
    if (delay <= 0) delay = common::kMsPerMinute;
    if (s.hasNext && !unsure) delay = std::min<qint64>(delay, remainingNextChangeMs(now.utc, common::UtcMs{s.nextAtMs}));
    if (const auto change = nextLookChange(now.utc, lookTimes, s.occasion)) delay = std::min<qint64>(delay, common::diffMs(*change, now.utc));
    if (cfg.features.maghribPivot && out.maghribToday && now.utc < *out.maghribToday) delay = std::min<qint64>(delay, common::diffMs(*out.maghribToday, now.utc));
    if (cfg.features.maghribPivot && todayDay && now.utc < todayDay->fajr) delay = std::min<qint64>(delay, common::diffMs(todayDay->fajr, now.utc));   // "ليلة" ends
    if (todays.size() > 1) delay = std::min<qint64>(delay, kEventRotationMs - common::floorMod(now.utc.ms, kEventRotationMs));
    out.nextChangeMs = std::max<qint64>(1, delay);
    return out;
}

}  // namespace mithnah::wall
