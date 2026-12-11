#include "hijri/hijri_calendar.h"

#include <algorithm>
#include <string>

namespace mithnah::hijri {

namespace {

#include "hijri/umm_al_qura_table.inc"

static_assert(kUqFirstYear == kFirstSupportedYear && kUqLastYear == kLastSupportedYear,
              "the generated Umm al-Qura table must cover exactly the supported years");

static_assert(kFirstCalendarYear < kFirstSupportedYear && kLastCalendarYear > kLastSupportedYear,
              "the civil margin must surround the data years on both sides");

constexpr std::size_t kMonthCount = static_cast<std::size_t>(kLastCalendarYear - kFirstCalendarYear + 1) * 12;
// Index of 1 Muharram kFirstSupportedYear / of 1 Muharram kLastSupportedYear + 1 in starts_.
constexpr std::size_t kDataFirst = static_cast<std::size_t>(kFirstSupportedYear - kFirstCalendarYear) * 12;
constexpr std::size_t kDataEnd = static_cast<std::size_t>(kLastSupportedYear + 1 - kFirstCalendarYear) * 12;

// Islamic civil (tabular) calendar: epoch 1 Muharram 1 AH = 16 July 622 Julian = JD 1948439.5; 1970-01-01 = JD 2440587.5.
constexpr std::int64_t kCivilEpochDay = 1948440 - 2440588;  // day number of 1 Muharram 1 AH = -492148

std::int64_t civilMonthStart(std::int64_t year, std::int64_t month) {
    // Years with an extra day in Dhu al-Hijja: the 2, 5, 7, 10, 13, 16, 18, 21, 24, 26, 29th of each 30-year cycle, i.e. the
    // leap days before year y are floor((11 * y + 3) / 30). Months alternate 30/29 days starting with 30: ceil(29.5 * (m - 1)).
    return kCivilEpochDay + (year - 1) * 354 + common::floorDiv(11 * year + 3, 30) + 29 * (month - 1) + month / 2;
}

bool validLength(std::int64_t len) { return len == 29 || len == 30; }

common::Status err(const char* code, const std::string& message) { return common::Status::failure(code, message); }

std::string monthText(int year, int month) { return std::to_string(year) + "/" + std::to_string(month); }

// Sets starts[idx] = newStart (|shift| <= 1), then moves neighbouring starts by the same amount, outward, as long as a month would be
// outside 29..30 days. Every base month is 29 or 30 days, so a one-day shift is absorbed by the first month that has room. Moving the
// first start or the end start moves the edge of the supported range by that day; that is accepted. A start marked in `pinned` may not be moved by that cascade (pinned == nullptr: nothing is pinned).
common::Status moveStart(std::vector<std::int64_t>& starts, std::size_t idx, std::int64_t newStart, const std::vector<char>* pinned,
                         const char* conflictCode) {
    const std::int64_t shift = newStart - starts[idx];
    if (shift == 0) return common::Status::success();
    starts[idx] = newStart;
    // Forward: month j-1 = [starts[j-1], starts[j]). starts.size() - 1 is the end of the last month (may move too).
    for (std::size_t j = idx + 1; j < starts.size(); ++j) {
        if (validLength(starts[j] - starts[j - 1])) break;
        if (pinned && (*pinned)[j]) return err(conflictCode, "moving a month start collides with a start set by shipped data");
        starts[j] += shift;  // restores month j-1's length; month j absorbs the shift or the loop goes on
    }
    // Backward: month j = [starts[j], starts[j+1]).
    for (std::size_t j = idx; j-- > 0;) {
        if (validLength(starts[j + 1] - starts[j])) break;
        if (pinned && (*pinned)[j]) return err(conflictCode, "moving a month start collides with a start set by shipped data");
        starts[j] += shift;
    }
    return common::Status::success();
}

}  // namespace

std::optional<std::size_t> HijriCalendar::monthIndex(int year, int month) {
    if (year < kFirstCalendarYear || year > kLastCalendarYear || month < 1 || month > 12) return std::nullopt;
    return static_cast<std::size_t>(year - kFirstCalendarYear) * 12 + static_cast<std::size_t>(month - 1);
}

bool HijriCalendar::isDataMonth(int year, int month) {
    return year >= kFirstSupportedYear && year <= kLastSupportedYear && month >= 1 && month <= 12;
}

common::Result<HijriCalendar> HijriCalendar::create(CalendarId id, const std::vector<MonthStart>& shipped,
                                                    std::optional<MonthCorrection> correction) {
    HijriCalendar cal;
    cal.id_ = id;
    cal.starts_.resize(kMonthCount + 1);
    // Civil arithmetic everywhere first (ruling 8: the fallback outside the data years), then the Umm al-Qura table over the data
    // years for the calendars that use it.
    for (std::size_t i = 0; i <= kMonthCount; ++i) {
        const std::int64_t y = kFirstCalendarYear + static_cast<std::int64_t>(i / 12);
        cal.starts_[i] = civilMonthStart(y, static_cast<std::int64_t>(i % 12) + 1);
    }
    if (id != CalendarId::IslamicCivil) {
        std::int64_t day = kUqFirstDay;
        if (day != cal.starts_[kDataFirst]) return common::Result<HijriCalendar>::failure("hijri.table_corrupt", "Umm al-Qura start seam");
        for (std::size_t i = kDataFirst; i < kDataEnd; ++i) {
            cal.starts_[i] = day;
            const std::size_t k = i - kDataFirst;
            day += (kUqMonthMasks[k / 12] >> (k % 12)) & 1u ? 30 : 29;
        }
        if (day != kUqEndDay) return common::Result<HijriCalendar>::failure("hijri.table_corrupt", "Umm al-Qura table sum mismatch");
        // The table ends on the civil start of 1 Muharram 1501 (checked here): the civil months after it continue without a seam.
        if (day != cal.starts_[kDataEnd]) return common::Result<HijriCalendar>::failure("hijri.table_corrupt", "Umm al-Qura end seam");
    }

    // Shipped month-start data, in month order.
    std::vector<std::pair<std::size_t, std::int64_t>> entries;
    entries.reserve(shipped.size());
    for (const MonthStart& s : shipped) {
        const auto idx = isDataMonth(s.year, s.month) ? monthIndex(s.year, s.month) : std::nullopt;
        if (!idx) return common::Result<HijriCalendar>::failure("hijri.shipped_out_of_range", "shipped month " + monthText(s.year, s.month));
        if (!common::isValid(s.firstDay))
            return common::Result<HijriCalendar>::failure("hijri.shipped_out_of_range", "shipped month " + monthText(s.year, s.month) + " has an invalid date");
        entries.emplace_back(*idx, common::daysFromCivil(s.firstDay));
    }
    std::sort(entries.begin(), entries.end());
    std::vector<char> pinned(kMonthCount + 1, 0);
    for (std::size_t k = 0; k < entries.size(); ++k) {
        const std::size_t idx = entries[k].first;
        if (k > 0 && entries[k - 1].first == idx)
            return common::Result<HijriCalendar>::failure("hijri.shipped_duplicate", "two shipped starts for one month");
        const std::int64_t shift = entries[k].second - cal.starts_[idx];
        if (shift < -1 || shift > 1)
            return common::Result<HijriCalendar>::failure("hijri.shipped_implausible", "a shipped start moves a month by more than one day");
        const common::Status st = moveStart(cal.starts_, idx, entries[k].second, &pinned, "hijri.shipped_conflict");
        if (!st) return st.error();
        pinned[idx] = 1;
    }

    // Operator correction (wins over shipped data).
    if (correction && correction->deltaDays != 0) {
        if (correction->deltaDays < -1 || correction->deltaDays > 1)
            return common::Result<HijriCalendar>::failure("hijri.correction_invalid", "correction must be -1, 0 or +1 day");
        const auto idx = isDataMonth(correction->year, correction->month) ? monthIndex(correction->year, correction->month) : std::nullopt;
        if (!idx)
            return common::Result<HijriCalendar>::failure("hijri.correction_out_of_range", "correction month " + monthText(correction->year, correction->month));
        const std::vector<std::int64_t> before = cal.starts_;
        const common::Status st = moveStart(cal.starts_, *idx, cal.starts_[*idx] - correction->deltaDays, nullptr, "hijri.correction_conflict");
        if (!st) return st.error();
        std::size_t last = *idx;  // the last start the correction moved
        for (std::size_t k = *idx; k < cal.starts_.size(); ++k)
            if (cal.starts_[k] != before[k]) last = k;
        // The civil margin absorbs every cascade (at most a few months), so neither outer edge moved and starts_[last + 1] exists.
        if (cal.starts_.front() != before.front() || cal.starts_.back() != before.back() || last + 1 >= cal.starts_.size())
            return common::Result<HijriCalendar>::failure("hijri.correction_conflict", "a correction cascade reached the calendar edge");
        cal.correctionSettles_ = cal.starts_[last + 1];
    }
    return cal;
}

common::Result<HijriDate> HijriCalendar::toHijri(const common::CivilDate& date) const {
    if (!common::isValid(date)) return common::Result<HijriDate>::failure("hijri.invalid_date", "invalid civil date");
    const std::int64_t day = common::daysFromCivil(date);
    if (day < starts_.front() || day >= starts_.back())
        return common::Result<HijriDate>::failure("hijri.out_of_range", "date outside the Hijri calendar years 1300..1700");
    // Last start <= day.
    const auto it = std::upper_bound(starts_.begin(), starts_.end(), day);
    const std::size_t idx = static_cast<std::size_t>(it - starts_.begin()) - 1;
    HijriDate h;
    h.y = kFirstCalendarYear + static_cast<int>(idx / 12);
    h.m = static_cast<int>(idx % 12) + 1;
    h.d = static_cast<int>(day - starts_[idx]) + 1;
    return h;
}

common::Result<int> HijriCalendar::monthLength(int year, int month) const {
    if (month < 1 || month > 12) return common::Result<int>::failure("hijri.invalid_date", "month outside 1..12");
    const auto idx = monthIndex(year, month);
    if (!idx) return common::Result<int>::failure("hijri.out_of_range", "year outside the Hijri calendar years 1300..1700");
    return static_cast<int>(starts_[*idx + 1] - starts_[*idx]);
}

common::Result<common::CivilDate> HijriCalendar::fromHijri(const HijriDate& date) const {
    if (date.d < 1 || date.d > 30) return common::Result<common::CivilDate>::failure("hijri.invalid_date", "day outside 1..30");
    const common::Result<int> len = monthLength(date.y, date.m);
    if (!len) return len.error();
    if (date.d > len.value()) return common::Result<common::CivilDate>::failure("hijri.no_such_day", "day 30 of a 29-day month");
    const std::size_t idx = *monthIndex(date.y, date.m);
    return common::civilFromDays(starts_[idx] + date.d - 1);
}

common::CivilDate HijriCalendar::firstDay() const { return common::civilFromDays(starts_.front()); }
common::CivilDate HijriCalendar::lastDay() const { return common::civilFromDays(starts_.back() - 1); }

std::optional<common::CivilDate> HijriCalendar::correctionSettlesOn() const {
    if (!correctionSettles_) return std::nullopt;
    return common::civilFromDays(*correctionSettles_);
}

}  // namespace mithnah::hijri
