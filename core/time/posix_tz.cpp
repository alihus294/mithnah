#include "time/posix_tz.h"

#include "common/civil_date.h"

#include <algorithm>
#include <utility>

namespace mithnah::time {

namespace {

using common::Error;
using common::Result;

constexpr int kMaxNameLength = 32;
constexpr std::int64_t kSecondsPerDay = 86400;

class Parser {
public:
    explicit Parser(const std::string& s) : s_(s) {}

    bool atEnd() const { return pos_ >= s_.size(); }
    char peek() const { return atEnd() ? '\0' : s_[pos_]; }
    bool consume(char c) {
        if (peek() != c || atEnd()) return false;
        ++pos_;
        return true;
    }

    // std / dst designation: <[A-Za-z0-9+-]{3,}> or [A-Za-z]{3,}
    bool name() {
        if (consume('<')) {
            std::size_t n = 0;
            while (!atEnd() && peek() != '>') {
                const char c = peek();
                const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' || c == '-';
                if (!ok) return false;
                ++pos_;
                ++n;
                if (n > static_cast<std::size_t>(kMaxNameLength)) return false;
            }
            if (!consume('>')) return false;
            return n >= 3;
        }
        std::size_t n = 0;
        while (!atEnd()) {
            const char c = peek();
            if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))) break;
            ++pos_;
            ++n;
            if (n > static_cast<std::size_t>(kMaxNameLength)) return false;
        }
        return n >= 3;
    }

    // Unsigned decimal of 1..maxDigits digits.
    bool number(int maxDigits, int* out) {
        int v = 0;
        int n = 0;
        while (!atEnd() && peek() >= '0' && peek() <= '9') {
            if (n == maxDigits) return false;
            v = v * 10 + (peek() - '0');
            ++pos_;
            ++n;
        }
        if (n == 0) return false;
        *out = v;
        return true;
    }

    // [+-]h[h..][:mm[:ss]] -> signed seconds. maxHours bounds the hour field.
    bool hms(int maxHours, int* out) {
        int sign = 1;
        if (consume('+')) {
        } else if (consume('-')) {
            sign = -1;
        }
        int h = 0, m = 0, sec = 0;
        if (!number(3, &h) || h > maxHours) return false;
        if (consume(':')) {
            if (!number(2, &m) || m > 59) return false;
            if (consume(':')) {
                if (!number(2, &sec) || sec > 59) return false;
            }
        }
        *out = sign * (h * 3600 + m * 60 + sec);
        return true;
    }

    bool rule(PosixTzDateRule* r) {
        if (consume('M')) {
            r->kind = PosixTzDateRule::Kind::MonthWeekDay;
            if (!number(2, &r->month) || r->month < 1 || r->month > 12) return false;
            if (!consume('.')) return false;
            if (!number(1, &r->week) || r->week < 1 || r->week > 5) return false;
            if (!consume('.')) return false;
            if (!number(1, &r->weekday) || r->weekday > 6) return false;
        } else if (consume('J')) {
            r->kind = PosixTzDateRule::Kind::JulianNoLeap;
            if (!number(3, &r->day) || r->day < 1 || r->day > 365) return false;
        } else {
            r->kind = PosixTzDateRule::Kind::ZeroBasedDay;
            if (!number(3, &r->day) || r->day > 365) return false;
        }
        r->timeSeconds = 7200;
        if (consume('/')) {
            if (!hms(167, &r->timeSeconds)) return false;  // RFC 8536 3.3.1: -167..167 hours
        }
        return true;
    }

private:
    const std::string& s_;
    std::size_t pos_ = 0;
};

Result<PosixTz> fail(const char* code, const std::string& text) {
    return Error{code, "POSIX TZ string '" + text + "' rejected"};
}

int yearOf(std::int64_t localSeconds) {
    return common::civilFromDays(common::floorDiv(localSeconds, kSecondsPerDay)).y;
}

/// Seconds since the epoch of the rule's local wall time in `year`, before the shift to UTC.
std::int64_t ruleLocalSeconds(const PosixTzDateRule& r, int year) {
    std::int64_t days = 0;
    switch (r.kind) {
    case PosixTzDateRule::Kind::MonthWeekDay: {
        const std::int64_t first = common::daysFromCivil(common::CivilDate{year, r.month, 1});
        const int wd = common::weekday(common::CivilDate{year, r.month, 1});
        int day = 1 + ((r.weekday - wd + 7) % 7) + (r.week - 1) * 7;
        const int dim = common::daysInMonth(year, r.month);
        while (day > dim) day -= 7;
        days = first + (day - 1);
        break;
    }
    case PosixTzDateRule::Kind::JulianNoLeap:
        days = common::daysFromCivil(common::CivilDate{year, 1, 1}) + (r.day - 1) +
               ((common::isLeapYear(year) && r.day >= 60) ? 1 : 0);
        break;
    case PosixTzDateRule::Kind::ZeroBasedDay:
        days = common::daysFromCivil(common::CivilDate{year, 1, 1}) + r.day;
        break;
    }
    return days * kSecondsPerDay + r.timeSeconds;
}

std::int64_t clampSeconds(std::int64_t t) {
    return std::max(-kPosixTzMaxAbsSeconds, std::min(kPosixTzMaxAbsSeconds, t));
}

}  // namespace

Result<PosixTz> PosixTz::parse(const std::string& text) {
    if (text.empty()) return fail("posixtz.empty", text);
    if (text.size() > 255) return fail("posixtz.too_long", text);
    Parser p(text);
    PosixTz tz;
    tz.text_ = text;
    int westOffset = 0;
    if (!p.name()) return fail("posixtz.bad_name", text);
    if (!p.hms(24, &westOffset)) return fail("posixtz.bad_offset", text);
    tz.stdOffset_ = -westOffset;
    if (p.atEnd()) {
        tz.dstOffset_ = tz.stdOffset_;
        return tz;
    }
    if (!p.name()) return fail("posixtz.bad_name", text);
    tz.hasDst_ = true;
    if (!p.atEnd() && p.peek() != ',') {
        int dstWest = 0;
        if (!p.hms(24, &dstWest)) return fail("posixtz.bad_offset", text);
        tz.dstOffset_ = -dstWest;
    } else {
        tz.dstOffset_ = tz.stdOffset_ + 3600;
    }
    if (!p.consume(',')) return fail("posixtz.missing_rule", text);
    if (!p.rule(&tz.start_)) return fail("posixtz.bad_rule", text);
    if (!p.consume(',')) return fail("posixtz.missing_rule", text);
    if (!p.rule(&tz.end_)) return fail("posixtz.bad_rule", text);
    if (!p.atEnd()) return fail("posixtz.trailing_text", text);
    return tz;
}

std::int64_t PosixTz::startUtc(int year) const { return ruleLocalSeconds(start_, year) - stdOffset_; }  // local is standard time
std::int64_t PosixTz::endUtc(int year) const { return ruleLocalSeconds(end_, year) - dstOffset_; }      // local is DST time

int PosixTz::offsetAt(std::int64_t utcSeconds) const {
    if (!hasDst_) return stdOffset_;
    const std::int64_t t = clampSeconds(utcSeconds);
    const int year = yearOf(t + stdOffset_);
    // Events of the neighbouring years too: rule times up to 167 h and southern-hemisphere rules cross the year boundary.
    // Ties sort the smaller offset first (the same order as tests/data/tzif.py, which reproduces the golden data).
    std::pair<std::int64_t, int> events[6];
    int n = 0;
    for (int y = year - 1; y <= year + 1; ++y) {
        events[n++] = {startUtc(y), dstOffset_};
        events[n++] = {endUtc(y), stdOffset_};
    }
    std::sort(events, events + n);
    int cur = stdOffset_;
    for (int i = 0; i < n; ++i) {
        if (events[i].first <= t) cur = events[i].second;
        else break;
    }
    return cur;
}

std::vector<std::int64_t> PosixTz::eventInstants(std::int64_t lo, std::int64_t hi) const {
    std::vector<std::int64_t> out;
    if (!hasDst_ || lo >= hi) return out;
    const std::int64_t clo = clampSeconds(lo);
    const std::int64_t chi = clampSeconds(hi);
    const int ylo = yearOf(clo + stdOffset_) - 1;
    const int yhi = std::min(yearOf(chi + stdOffset_) + 1, ylo + 10000);
    for (int y = ylo; y <= yhi; ++y) {
        for (const std::int64_t at : {startUtc(y), endUtc(y)}) {
            if (at >= lo && at < hi) out.push_back(at);
        }
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

}  // namespace mithnah::time
