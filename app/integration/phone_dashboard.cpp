#include "integration/phone_dashboard.h"

#include <QJsonArray>

#include <algorithm>

#include "config/day.h"
#include "events/events.h"
#include "hijri/calendar_id.h"
#include "hijri/maghrib_pivot.h"
#include "prayer/prayer_service.h"
#include "wall/prayer_instants.h"
#include "wall/wall_state.h"
#include "settings/settings_model.h"
#include "settings/strings_ar.h"

namespace mithnah::integration {

namespace {

// $defs/UtcMs: years 2000 to 2100
constexpr std::int64_t kMinUtcMs = 946684800000;
constexpr std::int64_t kMaxUtcMs = 4102444800000;

bool inRange(common::UtcMs t) { return t.ms >= kMinUtcMs && t.ms <= kMaxUtcMs; }

QString two(int n) { return QStringLiteral("%1").arg(n, 2, 10, QLatin1Char('0')); }

const char* nameOf(prayer::NextPrayerName n) {
    switch (n) {
        case prayer::NextPrayerName::Fajr: return "fajr";
        case prayer::NextPrayerName::Sunrise: return "sunrise";
        case prayer::NextPrayerName::Dhuhr: return "dhuhr";
        case prayer::NextPrayerName::Maghrib: return "maghrib";
        case prayer::NextPrayerName::Midnight: return "midnight";
    }
    return "fajr";
}

/// The calculations of one reading, shared by the parts below.
struct Day {
    const DashboardInputs& in;
    prayer::RegionTable noRegions;
    std::optional<prayer::PrayerDay> today;
    wall::PrayerAvailability availability = wall::PrayerAvailability::NoData;   ///< today's, as the wall says it
    std::optional<prayer::PrayerDay> yesterday;
    hijri::PivotedDay pivot;

    explicit Day(const DashboardInputs& i) : in(i) {
        const config::Config& c = *in.config;
        // the wall's own functions (ruling 125): "Auto" without the region table gives no times on the wall, so none here either
        const wall::PrayerDayResult r = wall::prayerDayFor(c, *in.data, in.now.wall.date);
        today = r.day;
        availability = r.availability;
        if (today) yesterday = wall::prayerDayFor(c, *in.data, common::addDays(in.now.wall.date, -1)).day;
        pivot = hijri::pivotedDay(in.now.wall.date, in.now.utc, today ? std::optional<common::UtcMs>(today->maghrib) : std::nullopt, c.features.maghribPivot);
    }
    const prayer::RegionTable& regions() const { return in.data->regions ? *in.data->regions : noRegions; }
};

QJsonObject timeJson(const time::Zone& zone, common::UtcMs t) {
    const common::CivilDateTime w = zone.wallAt(t);
    return QJsonObject{{QStringLiteral("utcMs"), static_cast<qint64>(t.ms)}, {QStringLiteral("local"), two(w.hour) + QLatin1Char(':') + two(w.minute)}};
}

QJsonObject prayerJson(const Day& day) {
    const DashboardInputs& in = day.in;
    const common::CivilDate& d = in.now.wall.date;
    QJsonObject out{{QStringLiteral("status"), QStringLiteral("unavailable")},
                    {QStringLiteral("date"), QStringLiteral("%1-").arg(std::clamp(d.y, 0, 9999), 4, 10, QLatin1Char('0')) + two(d.m) + QLatin1Char('-') + two(d.d)},
                    {QStringLiteral("next"), QJsonValue(QJsonValue::Null)}};
    // Why there are no times (ruling 854 D7, ruling 695's field): every return of `out` while unavailable goes through it; status ok carries none.
    const auto why = [&out](const char* reason) {
        out.insert(QStringLiteral("reason"), QLatin1String(reason));
        return out;
    };
    // the clock is not set: the wall shows no times, so the page gets none (ruling 624). Said as clock_unset whatever the data: the page has read the
    // Unset state so since 1.0.3 (the pair), and a date that is certainly wrong must hide the Hijri day there too.
    if (time::trustOf(in.now.warnings) == time::TimeTrust::Unset) return why("clock_unset");
    // the wall's own reason when it has no day (prayerDayFor's availability)
    if (!day.today) return why(day.availability == wall::PrayerAvailability::UnavailableHere ? "not_here" : "no_data");
    // The schema wants all seven times or none; the midnight is missing only next to a day without prayer times (far north).
    if (!day.today->midnight) return why("not_here");
    prayer::PrayerDay p = *day.today;
    // The wall's fajr cell (W-4): from the last time of the day until civil midnight the next fajr is tomorrow's, and both show that one. Everything else
    // here (the night, the Hijri day) goes on reading today's.
    if (!prayer::nextPrayerWithinDay(p, in.now.utc)) {
        if (const auto tomorrow = wall::prayerDayFor(*in.config, *in.data, common::addDays(d, 1)).day) p.fajr = tomorrow->fajr;
    }
    QJsonObject times;
    const std::pair<const char*, common::UtcMs> all[] = {{"fajr", p.fajr}, {"sunrise", p.sunrise}, {"dhuhr", p.dhuhr}, {"asr", p.asr},
                                                         {"maghrib", p.maghrib}, {"isha", p.isha}, {"midnight", *p.midnight}};
    for (const auto& [name, at] : all) {
        if (!inRange(at)) return why("no_data");   // a time the wire cannot carry (a clock far outside 2000-2100): no data the page can use
        times.insert(QLatin1String(name), timeJson(*in.zone, at));
    }
    out.insert(QStringLiteral("status"), QStringLiteral("ok"));
    out.insert(QStringLiteral("times"), times);
    const auto next = prayer::nextPrayer(config::prayerRequestFor(*in.config, d), in.now.utc, day.regions());
    if (next.ok() && next.value().next && inRange(next.value().next->at)) {
        QJsonObject n = timeJson(*in.zone, next.value().next->at);
        n.insert(QStringLiteral("name"), QLatin1String(nameOf(next.value().next->name)));
        out.insert(QStringLiteral("next"), n);
    }
    return out;
}

hijri::CalendarId calendarOf(const config::Config& c) {
    const auto parsed = hijri::parseCalendarId(c.calendar.toStdString());
    return parsed ? parsed->id : hijri::CalendarId::Jafari;
}

QString calendarName(const config::Config& c) {
    using settings::Str;
    switch (calendarOf(c)) {
        case hijri::CalendarId::Jafari: return settings::str(Str::CalJafari);
        case hijri::CalendarId::UmmAlQura: return settings::str(Str::CalUmmAlQura);
        case hijri::CalendarId::IslamicCivil: return settings::str(Str::CalCivil);
    }
    return settings::str(Str::CalJafari);
}

std::optional<remote::HijriMonth> monthOf(const Day& day) {
    const auto h = config::baseHijriDay(*day.in.config, day.in.now.wall.date, day.in.now.utc,
                                        day.today ? std::optional<common::UtcMs>(day.today->maghrib) : std::nullopt);
    if (!h) return std::nullopt;
    return remote::HijriMonth{h->y, h->m};
}

QJsonObject hijriJson(const Day& day) {
    const config::Config& c = *day.in.config;
    hijri::HijriDate h{1300, 1, 1};   // the first day the schema knows: only for a clock before 1882 or after 2271
    if (day.in.calendar) {
        if (const auto r = day.in.calendar->toHijri(day.pivot.civil); r.ok()) h = r.value();
    }
    const bool afterMidnight = c.features.maghribPivot && day.yesterday && day.today && day.in.now.utc < day.today->fajr;
    int correction = 0;
    if (c.hijriCorrection) {   // an old month's correction stays in the config but no longer is one for this month
        const auto m = monthOf(day);
        if (m && m->year == c.hijriCorrection->year && m->month == c.hijriCorrection->month) correction = c.hijriCorrection->deltaDays;
    }
    return QJsonObject{{QStringLiteral("year"), h.y},
                       {QStringLiteral("month"), h.m},
                       {QStringLiteral("day"), h.d},
                       {QStringLiteral("monthNameAr"), hijri::monthNameAr(h.m)},
                       {QStringLiteral("calendarNameAr"), calendarName(c)},
                       {QStringLiteral("correction"), correction},
                       {QStringLiteral("nightOf"), day.pivot.eve || afterMidnight}};
}

/// False when the entry cannot be sent (a data file with an empty title).
bool eventJson(const events::Event& e, QJsonObject* out) {
    const QString title = remote::wireText(e.titleAr, 200);
    if (title.isEmpty() || e.id.empty()) return false;
    const char* kind = "other";
    switch (e.kind) {
        case events::EventKind::Shahadah: kind = "shahadah"; break;
        case events::EventKind::Wiladah: kind = "wiladah"; break;
        case events::EventKind::Eid: kind = "eid"; break;
        case events::EventKind::Significant: kind = "significant"; break;
        case events::EventKind::Other: break;
    }
    *out = QJsonObject{{QStringLiteral("id"), QString::fromStdString(e.id)}, {QStringLiteral("kind"), QLatin1String(kind)}, {QStringLiteral("titleAr"), title}};
    return true;
}

}  // namespace

QJsonObject phoneDashboard(const DashboardInputs& in) {
    const config::Config& c = *in.config;
    const Day day(in);

    QJsonArray today, upcoming;
    // ruling 681: no occasion is worked out from a date that is certainly wrong (the page hides the Hijri day, which the schema requires)
    if (time::trustOf(in.now.warnings) != time::TimeTrust::Unset && in.calendar && in.data->events) {
        if (const auto r = events::eventsOn(*in.data->events, *in.calendar, day.pivot.civil); r.ok()) {
            for (const events::Event& e : r.value()) {
                QJsonObject o;
                if (today.size() < 10 && eventJson(e, &o)) today.append(o);
            }
        }
        if (const auto r = events::upcomingEvents(*in.data->events, *in.calendar, day.pivot.civil); r.ok()) {
            for (const events::UpcomingEvent& u : r.value()) {
                QJsonObject o;
                if (!eventJson(u.event, &o)) continue;
                o.insert(QStringLiteral("hijri"), QJsonObject{{QStringLiteral("year"), u.hijriTarget.y}, {QStringLiteral("month"), u.hijriTarget.m}, {QStringLiteral("day"), u.hijriTarget.d}});
                o.insert(QStringLiteral("daysAway"), u.daysAway);
                upcoming.append(o);
            }
        }
    }

    // the wall's order of the time warnings (ruling 104): a wrong date or a lost correction before a zone mismatch
    const char* warning = "none";
    switch (wall::timeWarningFor(in.now.warnings)) {
        case wall::TimeWarning::ClockDoubt:
        case wall::TimeWarning::ClockUnset: warning = "clock_behind"; break;
        case wall::TimeWarning::ZoneOffset: warning = "tz_mismatch"; break;
        case wall::TimeWarning::None:
        case wall::TimeWarning::NoTimeSource: break;   // never returned for time bits
    }

    return QJsonObject{
        {QStringLiteral("mosque"), QJsonObject{{QStringLiteral("nameAr"), remote::wireText(c.mosqueName, 80)}, {QStringLiteral("imamNameAr"), remote::wireText(c.imamName, 80)}}},
        {QStringLiteral("clockFormat"), c.clockFormat},
        {QStringLiteral("tz"), c.zone},
        {QStringLiteral("serverTimeUtcMs"), static_cast<qint64>(std::clamp(in.now.utc.ms, kMinUtcMs, kMaxUtcMs))},
        {QStringLiteral("clockWarning"), QLatin1String(warning)},
        // item 70 (ruling 854 D7): the wall's own countsDown(), so the page counts down exactly when the wall does (a phone's time under a zone warning)
        {QStringLiteral("countdown"), time::countsDown(time::trustOf(in.now.warnings), in.now.tied)},
        {QStringLiteral("prayer"), prayerJson(day)},
        {QStringLiteral("hijri"), hijriJson(day)},
        {QStringLiteral("eventsToday"), today},
        {QStringLiteral("upcoming"), upcoming},
        {QStringLiteral("location"), QJsonObject{{QStringLiteral("nameAr"), remote::wireText(c.location.name, 60)},
                                                 {QStringLiteral("lat"), c.location.lat},
                                                 {QStringLiteral("lng"), c.location.lng},
                                                 {QStringLiteral("cityId"), in.cityId ? QJsonValue(*in.cityId) : QJsonValue(QJsonValue::Null)}}},
        {QStringLiteral("method"), QJsonObject{{QStringLiteral("id"), c.method}, {QStringLiteral("nameAr"), remote::wireText(settings::methodNameAr(c.method), 80)}}},
        {QStringLiteral("announcement"), QJsonObject{{QStringLiteral("text"), c.announcementText}, {QStringLiteral("enabled"), c.features.announcementBanner}}},
        // Who to call, as the wall's settings hold it (UX-C11): the phone shows it where a message says to call support. Empty: none registered.
        {QStringLiteral("supportContact"), remote::wireText(c.supportContact.trimmed(), 200)}};
}

std::optional<remote::HijriMonth> correctionMonth(const DashboardInputs& in) { return monthOf(Day(in)); }

}  // namespace mithnah::integration
