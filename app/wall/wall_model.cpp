#include "wall/wall_model.h"

#include <algorithm>

#include "events/occasion.h"
#include "hijri/maghrib_pivot.h"
#include "prayer/prayer_service.h"
#include "time/time_source.h"
#include "wall/wall_format.h"
#include "wall/wall_strings.h"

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

prayer::DayRequest requestFor(const config::Config& c, const common::CivilDate& date) {
    prayer::DayRequest r;
    r.latitude = c.location.lat;
    r.longitude = c.location.lng;
    r.date = date;
    r.method = c.method.toStdString();
    r.madhab = c.madhab == QLatin1String("Hanafi") ? prayer::adhan::Madhab::Hanafi : prayer::adhan::Madhab::Shafi;
    r.adjustments.fajr = c.adjustmentsMinutes[0];
    r.adjustments.sunrise = c.adjustmentsMinutes[1];
    r.adjustments.dhuhr = c.adjustmentsMinutes[2];
    r.adjustments.asr = c.adjustmentsMinutes[3];
    r.adjustments.maghrib = c.adjustmentsMinutes[4];
    r.adjustments.isha = c.adjustmentsMinutes[5];
    r.maghribDelayMinutes = c.maghribDelayMinutes;
    return r;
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
    s.drift = burnInDrift(now.utc);
    s.mosqueName = cfg.mosqueName;
    s.locationName = cfg.location.name;
    s.defaultLocation = isDefaultLocation(cfg);
    s.restoreWarning = ctx.restoreWarning;
    if (now.warnings & time::kTimeWarningOsOffsetDisagrees) s.timeWarning = TimeWarning::ZoneOffset;
    else if (now.warnings & (time::kTimeWarningBeforeBuild | time::kTimeWarningBeforeLastSeen)) s.timeWarning = TimeWarning::ClockDate;
    s.gregorian = gregorianText(now.wall.date);
    s.bannerEnabled = cfg.features.announcementBanner;
    s.announcement = cfg.announcementText;
    s.announcementHideSeconds = cfg.announcementAutoHideSeconds;

    // ---- prayer times (the civil date of the mosque's wall clock) ----
    const prayer::RegionTable emptyRegions;
    const bool auto_ = cfg.method == QLatin1String("Auto");
    const prayer::RegionTable& regions = data.regions ? *data.regions : emptyRegions;
    auto local = [&](UtcMs t) {
        return ctx.zone ? ctx.zone->wallAt(t) : common::utcFieldsFromUtcMs(common::plusMs(t, static_cast<std::int64_t>(now.offsetSeconds) * common::kMsPerSecond));
    };
    auto timeText = [&](UtcMs t) {
        const common::CivilDateTime f = local(t);
        return timeOfDayText(f.hour, f.minute, s.twelveHour);
    };

    std::optional<prayer::PrayerDay> todayDay;
    if (auto_ && !data.regions) {
        s.prayers = PrayerAvailability::NoData;
    } else {
        const prayer::DayRequest req = requestFor(cfg, now.wall.date);
        auto r = prayer::calculateDay(req, regions);
        if (r.ok()) {
            todayDay = r.value();
        } else {
            s.prayers = prayer::isUnavailableAtLocation(r.error()) ? PrayerAvailability::UnavailableHere : PrayerAvailability::NoData;
        }
    }

    std::optional<prayer::PrayerDay> yesterdayDay;
    if (todayDay) {
        auto y = prayer::calculateDay(requestFor(cfg, common::addDays(now.wall.date, -1)), regions);
        if (y.ok()) yesterdayDay = y.value();
        out.schedule = tracker::scheduleFromDays(yesterdayDay, todayDay);
        out.maghribToday = todayDay->maghrib;

        const prayer::PrayerDay& d = *todayDay;
        auto cell = [&](const char* key, std::optional<UtcMs> t) {
            PrayerCell c;
            c.key = QLatin1String(key);
            c.name = strings::prayerName(c.key);
            c.time = t ? timeText(*t) : strings::noTime();
            s.cells.push_back(c);
        };
        cell("fajr", d.fajr);
        cell("sunrise", d.sunrise);
        cell("dhuhr", d.dhuhr);
        cell("maghrib", d.maghrib);
        cell("midnight", d.midnight);

        std::optional<prayer::NextPrayer> next = prayer::nextPrayerWithinDay(d, now.utc);
        if (!next) {
            auto t = prayer::calculateDay(requestFor(cfg, common::addDays(now.wall.date, 1)), regions);
            if (t.ok()) next = prayer::NextPrayer{prayer::NextPrayerName::Fajr, t.value().fajr, true};
        }
        if (next) {
            s.hasNext = true;
            s.nextAtMs = next->at.ms;
            const QString key = QLatin1String(nextKey(next->name));
            s.nextName = strings::prayerName(key);
            s.nextTime = timeText(next->at);
            s.countdown = strings::countdownPrefix() + QLatin1Char(' ') + countdownText(next->at.ms - now.utc.ms);
            for (PrayerCell& c : s.cells) c.next = c.key == key;   // tomorrow's fajr highlights the fajr cell, as the old row did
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
    const events::OccasionOverride ov = events::parseOccasionOverride(cfg.occasionOverride.toStdString());
    s.autoOccasion = mapOccasion(events::occasionFor(todays, events::OccasionOverride::Auto));
    s.occasion = mapOccasion(events::occasionFor(todays, ov));

    // ---- the next instant at which anything shown can differ ----
    qint64 delay = common::kMsPerMinute - (static_cast<qint64>(now.wall.second) * 1000 + now.wall.millisecond);   // the clock's next minute
    if (delay <= 0) delay = common::kMsPerMinute;
    if (s.hasNext) delay = std::min<qint64>(delay, countdownNextChangeMs(s.nextAtMs - now.utc.ms));
    if (cfg.features.maghribPivot && out.maghribToday && now.utc < *out.maghribToday) delay = std::min<qint64>(delay, common::diffMs(*out.maghribToday, now.utc));
    if (cfg.features.maghribPivot && todayDay && now.utc < todayDay->fajr) delay = std::min<qint64>(delay, common::diffMs(todayDay->fajr, now.utc));   // "ليلة" ends
    if (todays.size() > 1) delay = std::min<qint64>(delay, kEventRotationMs - common::floorMod(now.utc.ms, kEventRotationMs));
    out.nextChangeMs = std::max<qint64>(1, delay);
    return out;
}

}  // namespace mithnah::wall
