#include "hijri/maghrib_pivot.h"

namespace mithnah::hijri {

PivotedDay pivotedDay(const common::CivilDate& localDate, common::UtcMs now, std::optional<common::UtcMs> maghribToday,
                      bool pivotEnabled) {
    if (pivotEnabled && maghribToday && now >= *maghribToday) return PivotedDay{common::addDays(localDate, 1), true};
    return PivotedDay{localDate, false};
}

}  // namespace mithnah::hijri
