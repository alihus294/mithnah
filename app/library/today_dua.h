// "Today's dua" (work order 4-3; DIRECTOR-VERDICT: auto-content implemented properly as a suggestion card). The choice itself is
// core/events pickAutoDeck; this file supplies its inputs the way its contract demands:
//   - the events and the Hijri date are those of the MAGHRIB-PIVOTED day (from maghrib on, the Islamic day is already the next one);
//   - the weekday is that of the plain local date, not pivoted (the table maps Thursday to Kumayl for the night of Friday).
// pickTodaysDeck() is a pure function (tests drive it with a FakeClock). TodayDuaSource loads the shipped tables lazily and takes today's
// maghrib instant from a callback the wall installs (the wall owns the prayer schedule, work order 4-2); without it there is no pivot
// and the card follows the plain local date. Every failure is an empty answer: the card is simply not shown.
#pragma once

#include <QString>

#include <functional>
#include <memory>
#include <optional>

#include "common/civil_date.h"
#include "common/clock.h"
#include "config/config_store.h"
#include "events/events.h"
#include "events/occasion.h"
#include "hijri/hijri_calendar.h"
#include "library/content_paths.h"

namespace mithnah::library {

struct TodayInputs {
    const events::EventTable* events = nullptr;
    const events::AutoContentRules* rules = nullptr;
    const hijri::HijriCalendar* calendar = nullptr;
    common::CivilDate localDate;                      ///< the date the caretaker sees (OS wall clock)
    common::UtcMs now;
    std::optional<common::UtcMs> maghribToday;        ///< today's maghrib instant, when known
    bool pivotEnabled = true;
};

/// The deck the rules choose for today, or nothing (no tables, no rule, the calendar cannot place the date).
std::optional<events::DeckRef> pickTodaysDeck(const TodayInputs& in);

class TodayDuaSource {
public:
    using MaghribFn = std::function<std::optional<common::UtcMs>()>;
    TodayDuaSource(const common::Clock& clock, const config::ConfigStore& config, ContentPaths paths);
    ~TodayDuaSource();
    void setMaghribProvider(MaghribFn fn);
    std::optional<events::DeckRef> pick();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace mithnah::library
