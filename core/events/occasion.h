// Occasion theming (normal / shahadah / wiladah / eid) and the auto-content pick ("دعاء اليوم") from content/data/auto-content.json.
// Namespace mithnah::events.
#pragma once

#include "common/result.h"
#include "events/events.h"
#include "hijri/hijri_calendar.h"

#include <QByteArray>
#include <QString>

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace mithnah::events {

enum class Occasion { Normal, Shahadah, Wiladah, Eid };
enum class OccasionOverride { Auto, Normal, Shahadah, Wiladah, Eid };

/// Config value `occasionOverride`: "normal" | "shahadah" | "wiladah" | "eid"; anything else is Auto (as the old config.js).
OccasionOverride parseOccasionOverride(const std::string& text);
/// "normal" | "shahadah" | "wiladah" | "eid".
const char* occasionToString(Occasion occasion);

/// Override other than Auto wins. Auto: from today's events (eventsOn of the pivoted day) by priority shahadah > eid > wiladah;
/// significant/other kinds and no event give Normal. (The old renderer took the kind of whichever event its 12-second rotation
/// showed; on a day with two events of different kinds the theme flipped. One fixed priority replaces that, mourning first.)
Occasion occasionFor(const std::vector<Event>& todaysEvents, OccasionOverride override);

struct DeckRef {
    std::string kind;  ///< "dua" | "ziyarah" | "taqib"
    std::string id;
};

inline bool operator==(const DeckRef& a, const DeckRef& b) { return a.kind == b.kind && a.id == b.id; }

/// The tables of auto-content.json (schema mithnah-data-auto-content/1).
struct AutoContentRules {
    std::map<std::string, DeckRef> eventToDeck;
    std::map<int, DeckRef> weekdayFallback;  ///< 0 = Sunday .. 6 = Saturday
    std::vector<std::string> kindPriority;
    int ramadanMonth = 9;
    DeckRef ramadanDeck;
};

/// Total parser ("autocontent.json_invalid", "autocontent.field_invalid").
common::Result<AutoContentRules> parseAutoContent(const QByteArray& json);
common::Result<AutoContentRules> loadAutoContent(const QString& path);

/// The old pickAutoDeck rules: (1) among today's events, ordered by kindPriority (unknown kinds last, ties in file order), the
/// first one in eventToDeck; (2) else Hijri month == ramadanMonth -> ramadanDeck; (3) else weekdayFallback[weekday]; nullopt when
/// that is missing. `hijriToday` nullopt skips rule 2.
/// Caller contract: todaysEvents and hijriToday are for the maghrib-pivoted day (as the event strip); `weekday` is the weekday of
/// the LOCAL civil date, not pivoted, because the table maps Thursday to Kumayl for the night of Friday.
std::optional<DeckRef> pickAutoDeck(const AutoContentRules& rules, const std::vector<Event>& todaysEvents,
                                    std::optional<hijri::HijriDate> hijriToday, int weekday);

}  // namespace mithnah::events
