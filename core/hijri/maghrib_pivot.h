// Maghrib pivot: from maghrib on, the Islamic day is already the next one ("ليلة ..."). Takes the maghrib instant as a parameter, so
// core/hijri does not depend on core/prayer. Namespace mithnah::hijri.
#pragma once

#include "common/civil_date.h"

#include <optional>

namespace mithnah::hijri {

/// The civil date whose Hijri date is "today" for display and events, and whether it is the eve (the evening before that day).
struct PivotedDay {
    common::CivilDate civil;
    bool eve = false;
};

/// localDate: today's local civil date (from core/time). now: the current instant. maghribToday: today's maghrib instant for that
/// local date (from core/prayer), nullopt when unavailable (polar day, error). pivotEnabled: the `maghribPivot` feature flag.
/// now >= maghribToday with the pivot on -> {localDate + 1 day, eve = true}; otherwise {localDate, false}. Without a maghrib instant
/// there is no pivot. Plain day arithmetic: no "+24 h" on instants, no zone.
PivotedDay pivotedDay(const common::CivilDate& localDate, common::UtcMs now, std::optional<common::UtcMs> maghribToday,
                      bool pivotEnabled);

}  // namespace mithnah::hijri
