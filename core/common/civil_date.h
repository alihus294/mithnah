// Civil (proleptic Gregorian) dates, day numbers and the UtcMs instant type. Pure C++17, no Qt, no OS calls, no time zones:
// everything here is arithmetic on numbers, so it is identical on every platform and under every TZ setting.
// Shared by core/prayer, core/time, core/hijri and core/events. Namespace mithnah::common.
#pragma once

#include <cstdint>

namespace mithnah::common {

constexpr std::int64_t kMsPerSecond = 1000;
constexpr std::int64_t kMsPerMinute = 60 * kMsPerSecond;
constexpr std::int64_t kMsPerHour = 60 * kMsPerMinute;
constexpr std::int64_t kMsPerDay = 24 * kMsPerHour;

/// Years the application accepts as valid dates (isValid). The conversion functions themselves are total: they never exhibit
/// undefined behaviour for any input, but only valid dates round-trip.
constexpr int kMinYear = 1;
constexpr int kMaxYear = 9999;

/// A calendar date without a time zone: year (astronomical, so year 0 exists), month 1..12, day 1..31.
struct CivilDate {
    int y = 1970;
    int m = 1;
    int d = 1;
};

inline bool operator==(const CivilDate& a, const CivilDate& b) { return a.y == b.y && a.m == b.m && a.d == b.d; }
inline bool operator!=(const CivilDate& a, const CivilDate& b) { return !(a == b); }
inline bool operator<(const CivilDate& a, const CivilDate& b) {
    if (a.y != b.y) return a.y < b.y;
    if (a.m != b.m) return a.m < b.m;
    return a.d < b.d;
}
inline bool operator>(const CivilDate& a, const CivilDate& b) { return b < a; }
inline bool operator<=(const CivilDate& a, const CivilDate& b) { return !(b < a); }
inline bool operator>=(const CivilDate& a, const CivilDate& b) { return !(a < b); }

/// A civil date plus a time of day. Which clock the fields belong to (UTC, the OS wall clock, a zone) is the caller's knowledge: the
/// type does not carry it. millisecond is 0..999.
struct CivilDateTime {
    CivilDate date;
    int hour = 0;
    int minute = 0;
    int second = 0;
    int millisecond = 0;
};

inline bool operator==(const CivilDateTime& a, const CivilDateTime& b) {
    return a.date == b.date && a.hour == b.hour && a.minute == b.minute && a.second == b.second && a.millisecond == b.millisecond;
}
inline bool operator!=(const CivilDateTime& a, const CivilDateTime& b) { return !(a == b); }

/// A real instant: milliseconds since 1970-01-01T00:00:00 UTC (leap seconds ignored, like POSIX). A distinct type so a UTC instant is
/// never mixed up with "local milliseconds" or a duration by accident.
struct UtcMs {
    std::int64_t ms = 0;
};

inline bool operator==(UtcMs a, UtcMs b) { return a.ms == b.ms; }
inline bool operator!=(UtcMs a, UtcMs b) { return a.ms != b.ms; }
inline bool operator<(UtcMs a, UtcMs b) { return a.ms < b.ms; }
inline bool operator>(UtcMs a, UtcMs b) { return a.ms > b.ms; }
inline bool operator<=(UtcMs a, UtcMs b) { return a.ms <= b.ms; }
inline bool operator>=(UtcMs a, UtcMs b) { return a.ms >= b.ms; }
/// The instant `deltaMs` later (negative: earlier).
inline UtcMs plusMs(UtcMs t, std::int64_t deltaMs) { return UtcMs{t.ms + deltaMs}; }
/// a - b in milliseconds.
inline std::int64_t diffMs(UtcMs a, UtcMs b) { return a.ms - b.ms; }

// ---- calendar ---------------------------------------------------------------------------------------------------------------

bool isLeapYear(int year);
/// 28..31, or 0 when month is outside 1..12.
int daysInMonth(int year, int month);
/// True when y is in [kMinYear, kMaxYear], m in 1..12 and d in 1..daysInMonth.
bool isValid(const CivilDate& date);
/// True when the date is valid and hour 0..23, minute 0..59, second 0..59, millisecond 0..999.
bool isValid(const CivilDateTime& dt);

// ---- day numbers ------------------------------------------------------------------------------------------------------------

/// Days since 1970-01-01 (that day is 0, earlier days are negative). Exact for every valid date; total (no UB) for any input.
std::int64_t daysFromCivil(const CivilDate& date);
/// Inverse of daysFromCivil. Day numbers beyond +-365 million days (and years beyond +-999000) saturate instead of overflowing.
CivilDate civilFromDays(std::int64_t days);
/// 0 = Sunday .. 6 = Saturday.
int weekday(const CivilDate& date);
/// 1..366 (1 = January 1st).
int dayOfYear(const CivilDate& date);
/// The date `days` later (negative: earlier).
CivilDate addDays(const CivilDate& date, std::int64_t days);
/// b - a in days.
std::int64_t daysBetween(const CivilDate& a, const CivilDate& b);

// ---- instants <-> fields (UTC only; zone rules live in core/time) -----------------------------------------------------------

/// The instant whose UTC fields are `dt`. Fields out of range are not normalised: this is plain arithmetic, so validate with
/// isValid first when the fields came from outside.
UtcMs utcMsFromUtcFields(const CivilDateTime& dt);
/// The UTC fields of an instant (floor semantics: instants before 1970 get the right date and a time of day in 0..24h).
CivilDateTime utcFieldsFromUtcMs(UtcMs t);
/// Day number (days since 1970-01-01) of the UTC day containing t.
std::int64_t utcDayNumber(UtcMs t);
/// Floor division and modulo for int64 (C++ `/` truncates toward zero). b must be > 0.
std::int64_t floorDiv(std::int64_t a, std::int64_t b);
std::int64_t floorMod(std::int64_t a, std::int64_t b);

}  // namespace mithnah::common
