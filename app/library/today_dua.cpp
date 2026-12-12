#include "library/today_dua.h"

#include "hijri/calendar_id.h"
#include "hijri/maghrib_pivot.h"

namespace mithnah::library {

std::optional<events::DeckRef> pickTodaysDeck(const TodayInputs& in) {
    if (!in.events || !in.rules || !in.calendar) return std::nullopt;
    const hijri::PivotedDay pivoted = hijri::pivotedDay(in.localDate, in.now, in.maghribToday, in.pivotEnabled);
    std::vector<events::Event> todays;
    const auto ev = events::eventsOn(*in.events, *in.calendar, pivoted.civil);
    if (ev.ok()) todays = ev.value();
    std::optional<hijri::HijriDate> hijriToday;
    const auto h = in.calendar->toHijri(pivoted.civil);
    if (h.ok()) hijriToday = h.value();
    return events::pickAutoDeck(*in.rules, todays, hijriToday, common::weekday(in.localDate));
}

struct TodayDuaSource::Impl {
    const common::Clock& clock;
    const config::ConfigStore& config;
    ContentPaths paths;
    bool loaded = false;
    std::optional<events::EventTable> events;
    std::optional<events::AutoContentRules> rules;
    MaghribFn maghrib;

    Impl(const common::Clock& c, const config::ConfigStore& cfg, ContentPaths p) : clock(c), config(cfg), paths(std::move(p)) {}

    void load() {
        if (loaded) return;
        loaded = true;
        if (auto e = events::loadEvents(paths.data(QStringLiteral("events.json"))); e.ok()) events = e.value();
        if (auto r = events::loadAutoContent(paths.data(QStringLiteral("auto-content.json"))); r.ok()) rules = r.value();
    }
};

TodayDuaSource::TodayDuaSource(const common::Clock& clock, const config::ConfigStore& config, ContentPaths paths)
    : impl_(new Impl(clock, config, std::move(paths))) {}
TodayDuaSource::~TodayDuaSource() = default;

void TodayDuaSource::setMaghribProvider(MaghribFn fn) { impl_->maghrib = std::move(fn); }

std::optional<events::DeckRef> TodayDuaSource::pick() {
    impl_->load();
    if (!impl_->events || !impl_->rules) return std::nullopt;
    const config::Config& c = impl_->config.config();
    if (!c.features.autoContentToday) return std::nullopt;
    const common::ClockReading now = impl_->clock.read();

    const auto parsed = hijri::parseCalendarId(c.calendar.toStdString());
    const hijri::CalendarId id = parsed ? parsed->id : hijri::CalendarId::Jafari;
    std::optional<hijri::MonthCorrection> corr;
    if (c.hijriCorrection) corr = hijri::MonthCorrection{c.hijriCorrection->year, c.hijriCorrection->month, c.hijriCorrection->deltaDays};
    auto cal = hijri::HijriCalendar::create(id, {}, corr);
    if (!cal.ok()) cal = hijri::HijriCalendar::create(id);
    if (!cal.ok()) return std::nullopt;

    TodayInputs in;
    in.events = &*impl_->events;
    in.rules = &*impl_->rules;
    in.calendar = &cal.value();
    in.localDate = now.wall.date;
    in.now = now.utc;
    if (impl_->maghrib) in.maghribToday = impl_->maghrib();
    in.pivotEnabled = c.features.maghribPivot;
    return pickTodaysDeck(in);
}

}  // namespace mithnah::library
