// The wall's rules of time and turn that need no Qt (ruling 887): how long remains until the next time, what the one bottom line says now, and
// which page of a long announcement is on show. Pure functions of their arguments.
#pragma once

#include <algorithm>
#include <cstdint>

#include "common/civil_date.h"

namespace mithnah::wall {

/// What remains until an instant as the wall says it: whole minutes counted between the MINUTES ON SHOW, so that the clock and what remains add up
/// to the time in the column (10:24 and "one hour and 27 minutes" are 11:51, during the whole minute); in the last 60 s, whole seconds.
struct Remaining {
    std::int64_t minutes = 0;   ///< 0 when seconds are shown
    std::int64_t seconds = 0;   ///< meaningful when minutes == 0; 0 once the instant has passed
};
inline Remaining remainingUntil(common::UtcMs now, common::UtcMs at) {
    const std::int64_t left = at.ms - now.ms;
    if (left < common::kMsPerMinute) return {0, std::max<std::int64_t>(0, left) / 1000};
    return {common::floorDiv(at.ms, common::kMsPerMinute) - common::floorDiv(now.ms, common::kMsPerMinute), 0};
}
/// Milliseconds (>= 1) until remainingUntil changes: the next minute or the start of the last 60 s; then every second.
inline std::int64_t remainingNextChangeMs(common::UtcMs now, common::UtcMs at) {
    const std::int64_t left = at.ms - now.ms;
    if (left <= 0) return 1;
    if (left < common::kMsPerMinute) return left % 1000 + 1;
    return std::min<std::int64_t>(common::kMsPerMinute - common::floorMod(now.ms, common::kMsPerMinute), left - common::kMsPerMinute + 1);
}

/// Whose minute it is when two things share the bottom line: false in even minutes of the UTC time, true in odd ones.
inline bool secondTurn(common::UtcMs now) { return common::floorMod(common::floorDiv(now.ms, common::kMsPerMinute), 2) == 1; }

/// When two notices share one line: the less serious one has every third minute, the other one the rest.
inline bool minorNoticeTurn(common::UtcMs now) { return common::floorMod(common::floorDiv(now.ms, common::kMsPerMinute), 3) == 2; }

/// A coming event this near (days, inclusive) has the bottom line alone; a farther one takes turns with the salawat (ruling 893).
inline constexpr int kNearEventDays = 14;

enum class BottomLine { TodayEvent, Announcement, ComingEvent, Salawat };
/// The one thing on the bottom line, whatever notices stand above it (ruling 893). An event, today's or the coming one, is never away from it for more than
/// a minute: it takes turns with an announcement, and a far one with the salawat, which stands alone when no event is coming.
inline BottomLine bottomLineFor(bool eventToday, bool eventComing, bool isNear, bool announcement, bool second) {
    if (announcement && (second || !(eventToday || eventComing))) return BottomLine::Announcement;
    if (eventToday) return BottomLine::TodayEvent;
    return eventComing && (isNear || announcement || !second) ? BottomLine::ComingEvent : BottomLine::Salawat;
}

/// A long announcement's pages change every 12 s, with no animation.
inline constexpr std::int64_t kAnnouncementPageMs = 12000;

}  // namespace mithnah::wall
