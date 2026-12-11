// Hijri events (content/data/events.json): parsing, today's events and the upcoming list with real date arithmetic.
// Namespace mithnah::events. Depends on core/hijri for the calendar.
#pragma once

#include "common/civil_date.h"
#include "common/result.h"
#include "hijri/hijri_calendar.h"

#include <QByteArray>
#include <QString>

#include <string>
#include <vector>

namespace mithnah::events {

enum class EventKind { Shahadah, Wiladah, Eid, Significant, Other };

struct Event {
    std::string id;
    int month = 1;
    int day = 1;
    /// The kind as written in the file ("significant" when the field is absent, as the old auto-content did).
    std::string kindText;
    EventKind kind = EventKind::Significant;
    QString figure;
    QString titleAr;
    QString descriptionAr;
};

/// Events in file order (the order breaks ties everywhere).
struct EventTable {
    std::vector<Event> events;
};

/// Events whose day is 30 and whose month has 29 days this year. Old app: rolled to day 1 of the next month (spec item 13).
/// Ruling pending from the religious reviewer (PHASE2-ORDERS owner question): shown on the 29th.
enum class Day30Rule { ShowOnDay29, Skip };
constexpr Day30Rule kDay30Rule = Day30Rule::ShowOnDay29;

constexpr int kUpcomingDaysAhead = 40;
constexpr int kUpcomingLimit = 3;

/// Parses events.json (schema mithnah-data-events/1). Total: any input gives a table or an error ("events.json_invalid",
/// "events.field_invalid", "events.duplicate_id"); never a crash. An unknown `kind` string is kept as EventKind::Other.
common::Result<EventTable> parseEvents(const QByteArray& json);
/// Reads and parses a file ("events.read_failed" when it cannot be read).
common::Result<EventTable> loadEvents(const QString& path);

/// The events shown on civil day `day` (already maghrib-pivoted by the caller), applying kDay30Rule. File order.
/// Errors: those of HijriCalendar::toHijri.
common::Result<std::vector<Event>> eventsOn(const EventTable& table, const hijri::HijriCalendar& calendar, const common::CivilDate& day);

struct UpcomingEvent {
    Event event;
    hijri::HijriDate hijriTarget;  ///< the Hijri date the event is shown on (day 29 for a day-30 event in a 29-day month)
    common::CivilDate date;        ///< the civil day it is shown on
    int daysAway = 0;              ///< whole days from `today`, 1..daysAhead
};

/// Up to `limit` events shown on the days today+1 .. today+daysAhead (today's own events are skipped: they are a separate query),
/// nearest first, ties in file order. Real day-by-day arithmetic through `calendar`, so the Hijri year wraps naturally and every
/// result is a whole day. Errors: those of toHijri (only past the calendar years 1300..1700 AH, i.e. after 2271; Phase 3 ruling 8).
common::Result<std::vector<UpcomingEvent>> upcomingEvents(const EventTable& table, const hijri::HijriCalendar& calendar,
                                                          const common::CivilDate& today, int daysAhead = kUpcomingDaysAhead,
                                                          int limit = kUpcomingLimit);

}  // namespace mithnah::events
