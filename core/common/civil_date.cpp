#include "civil_date.h"

namespace mithnah::common {

namespace {
// Howard Hinnant's days_from_civil / civil_from_days (public domain), in int64. Inputs far outside the valid years saturate, so no
// intermediate (days * kMsPerDay included) can overflow for any int input.
constexpr std::int64_t kMaxAbsDays = 365000000;
constexpr std::int64_t kMaxAbsYear = 999000;
}  // namespace

std::int64_t floorDiv(std::int64_t a, std::int64_t b) {
    std::int64_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
    return q;
}

std::int64_t floorMod(std::int64_t a, std::int64_t b) { return a - floorDiv(a, b) * b; }

bool isLeapYear(int year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }

int daysInMonth(int year, int month) {
    static const int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 0;
    return (month == 2 && isLeapYear(year)) ? 29 : kDays[month - 1];
}

bool isValid(const CivilDate& date) {
    if (date.y < kMinYear || date.y > kMaxYear) return false;
    if (date.m < 1 || date.m > 12) return false;
    return date.d >= 1 && date.d <= daysInMonth(date.y, date.m);
}

bool isValid(const CivilDateTime& dt) {
    return isValid(dt.date) && dt.hour >= 0 && dt.hour <= 23 && dt.minute >= 0 && dt.minute <= 59 && dt.second >= 0 && dt.second <= 59 &&
           dt.millisecond >= 0 && dt.millisecond <= 999;
}

std::int64_t daysFromCivil(const CivilDate& date) {
    std::int64_t y = date.y;
    if (y > kMaxAbsYear) y = kMaxAbsYear;  // saturate: keeps every later product far from int64 overflow
    if (y < -kMaxAbsYear) y = -kMaxAbsYear;
    const std::int64_t m = date.m;
    const std::int64_t d = date.d;
    y -= m <= 2 ? 1 : 0;
    const std::int64_t era = floorDiv(y, 400);
    const std::int64_t yoe = y - era * 400;                                   // [0, 399]
    const std::int64_t mp = m > 2 ? m - 3 : m + 9;                            // March = 0
    const std::int64_t doy = (153 * mp + 2) / 5 + d - 1;                      // [0, 365] for valid dates
    const std::int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;           // [0, 146096]
    return era * 146097 + doe - 719468;
}

CivilDate civilFromDays(std::int64_t days) {
    if (days > kMaxAbsDays) days = kMaxAbsDays;
    if (days < -kMaxAbsDays) days = -kMaxAbsDays;
    const std::int64_t z = days + 719468;
    const std::int64_t era = floorDiv(z, 146097);
    const std::int64_t doe = z - era * 146097;                                          // [0, 146096]
    const std::int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;     // [0, 399]
    const std::int64_t y = yoe + era * 400;
    const std::int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);                   // [0, 365]
    const std::int64_t mp = (5 * doy + 2) / 153;                                        // [0, 11]
    const std::int64_t d = doy - (153 * mp + 2) / 5 + 1;                                // [1, 31]
    const std::int64_t m = mp < 10 ? mp + 3 : mp - 9;                                   // [1, 12]
    CivilDate out;
    out.y = static_cast<int>(y + (m <= 2 ? 1 : 0));
    out.m = static_cast<int>(m);
    out.d = static_cast<int>(d);
    return out;
}

int weekday(const CivilDate& date) { return static_cast<int>(floorMod(daysFromCivil(date) + 4, 7)); }  // 1970-01-01 was a Thursday

int dayOfYear(const CivilDate& date) { return static_cast<int>(daysFromCivil(date) - daysFromCivil(CivilDate{date.y, 1, 1})) + 1; }

CivilDate addDays(const CivilDate& date, std::int64_t days) { return civilFromDays(daysFromCivil(date) + days); }

std::int64_t daysBetween(const CivilDate& a, const CivilDate& b) { return daysFromCivil(b) - daysFromCivil(a); }

UtcMs utcMsFromUtcFields(const CivilDateTime& dt) {
    const std::int64_t timeMs = dt.hour * kMsPerHour + dt.minute * kMsPerMinute + dt.second * kMsPerSecond + dt.millisecond;
    return UtcMs{daysFromCivil(dt.date) * kMsPerDay + timeMs};
}

CivilDateTime utcFieldsFromUtcMs(UtcMs t) {
    const std::int64_t days = floorDiv(t.ms, kMsPerDay);
    std::int64_t rest = t.ms - days * kMsPerDay;  // [0, kMsPerDay)
    CivilDateTime out;
    out.date = civilFromDays(days);
    out.hour = static_cast<int>(rest / kMsPerHour);
    rest %= kMsPerHour;
    out.minute = static_cast<int>(rest / kMsPerMinute);
    rest %= kMsPerMinute;
    out.second = static_cast<int>(rest / kMsPerSecond);
    out.millisecond = static_cast<int>(rest % kMsPerSecond);
    return out;
}

std::int64_t utcDayNumber(UtcMs t) { return floorDiv(t.ms, kMsPerDay); }

}  // namespace mithnah::common
