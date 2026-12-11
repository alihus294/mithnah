// Gregorian <-> Hijri conversion for one configured calendar. Pure arithmetic on day numbers: no OS calls, no time zones (the caller
// passes the local civil date it got from core/time). Namespace mithnah::hijri.
//
// Model: the calendar is the list of month-start day numbers for every Hijri month of the supported years (1356..1500 AH,
// 1937-03-14 .. 2077-11-16), plus the end of the last month. toHijri finds the month containing a day; fromHijri is start + day - 1.
// Every month has 29 or 30 days, and the round trip fromHijri(toHijri(d)) == d holds for every supported day by construction,
// whatever overrides are applied.
#pragma once

#include "common/civil_date.h"
#include "common/result.h"
#include "hijri/calendar_id.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace mithnah::hijri {

constexpr int kFirstSupportedYear = 1356;
constexpr int kLastSupportedYear = 1500;

struct HijriDate {
    int y = kFirstSupportedYear;
    int m = 1;
    int d = 1;
};

inline bool operator==(const HijriDate& a, const HijriDate& b) { return a.y == b.y && a.m == b.m && a.d == b.d; }
inline bool operator!=(const HijriDate& a, const HijriDate& b) { return !(a == b); }

/// Month-start data shipped in an update: Hijri month (year, month) begins on `firstDay`.
struct MonthStart {
    int year = 0;
    int month = 0;
    common::CivilDate firstDay;
};

/// The operator's correction for one Hijri month. deltaDays +1: "today is one day later than shown" (the month began one day earlier
/// than the data says); -1: the month began one day later. The correction is keyed by its month: it moves no other month start except
/// the neighbours that must move to keep every month 29 or 30 days long (see create). When its month is a 30-day month and the
/// correction is +1 (or a 29-day month and -1), the NEXT month's start moves too, so the effect lasts past the corrected month: the
/// app must keep the record until correctionSettlesOn(); deleting it earlier makes the wall jump back a day.
struct MonthCorrection {
    int year = 0;
    int month = 0;
    int deltaDays = 0;
};

class HijriCalendar {
public:
    /// Builds a calendar. Precedence (Phase 2 order 2C): operator correction > shipped month-start data > base table.
    ///   base      Jafari and UmmAlQura: the Umm al-Qura table (core/hijri/umm_al_qura_table.inc, generated from ICU 78.3);
    ///             IslamicCivil: the tabular arithmetic.
    ///   shipped   applied in month order. Each entry sets its month's start; it may move the current start by at most 1 day
    ///             (else "hijri.shipped_implausible"). Neighbouring starts that would leave a month outside 29..30 days are moved by
    ///             the same day, outward, until a month absorbs it; moving a start that another entry set is "hijri.shipped_conflict".
    ///             Duplicate months: "hijri.shipped_duplicate". Months outside the supported years: "hijri.shipped_out_of_range".
    ///   correction deltaDays must be -1, 0 or +1 ("hijri.correction_invalid"), its month inside the supported years
    ///             ("hijri.correction_out_of_range"). It moves that month's start (after shipped data) by -deltaDays and then moves
    ///             neighbours exactly like shipped data, except that it may move starts set by shipped data (operator wins).
    /// A failed create means: use the calendar without the faulty input (the caller retries without it and logs the error).
    static common::Result<HijriCalendar> create(CalendarId id, const std::vector<MonthStart>& shipped = {},
                                                std::optional<MonthCorrection> correction = std::nullopt);

    CalendarId id() const { return id_; }

    /// "hijri.invalid_date" for an invalid civil date, "hijri.out_of_range" outside firstDay()..lastDay().
    common::Result<HijriDate> toHijri(const common::CivilDate& date) const;
    /// "hijri.invalid_date" for month outside 1..12 or day outside 1..30, "hijri.out_of_range" for a year outside the supported
    /// years, "hijri.no_such_day" for day 30 of a 29-day month.
    common::Result<common::CivilDate> fromHijri(const HijriDate& date) const;
    /// 29 or 30; errors as fromHijri.
    common::Result<int> monthLength(int year, int month) const;

    common::CivilDate firstDay() const;
    common::CivilDate lastDay() const;

    /// With a non-zero correction: the first civil day from which this calendar gives the same Hijri date as the same calendar
    /// without the correction, for that day and every later day (lastDay() + 1 if the shift reaches the end of the table). The app
    /// may drop the stored correction once the local date is on or after this day. nullopt without a correction.
    std::optional<common::CivilDate> correctionSettlesOn() const;

private:
    HijriCalendar() = default;
    static std::optional<std::size_t> monthIndex(int year, int month);

    CalendarId id_ = CalendarId::Jafari;
    /// starts_[i] = day number of the first day of month i (i = (year - kFirstSupportedYear) * 12 + month - 1); starts_.back() = the
    /// day after the last supported day.
    std::vector<std::int64_t> starts_;
    std::optional<std::int64_t> correctionSettles_;
};

}  // namespace mithnah::hijri
