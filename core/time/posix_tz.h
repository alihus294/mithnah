// POSIX TZ rule strings as they appear in the footer of a TZif v2+ file (RFC 8536 section 3.3, with the v3 extensions: rule
// times from -167 to 167 hours, and DST all year). The footer is what gives the offset for instants after the last explicit
// transition of the table (the bundled files are 'fat' up to 2037; the footer covers every year after that).
// Pure C++17, no Qt, no OS calls. All instants are whole seconds since 1970-01-01T00:00Z; offsets are seconds EAST of UTC
// (the opposite sign of the POSIX text). Namespace mithnah::time.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "common/result.h"

namespace mithnah::time {

/// One change of the UTC offset: at `utcSeconds` (the first second with the new offset) the offset goes from `before` to `after`.
struct OffsetTransition {
    std::int64_t utcSeconds = 0;
    int before = 0;
    int after = 0;
};

inline bool operator==(const OffsetTransition& a, const OffsetTransition& b) {
    return a.utcSeconds == b.utcSeconds && a.before == b.before && a.after == b.after;
}
inline bool operator!=(const OffsetTransition& a, const OffsetTransition& b) { return !(a == b); }

/// Instants are clamped to +-kPosixTzMaxAbsSeconds (about 317,000 years) before a rule is evaluated, so the evaluation is total
/// for every int64 input (no overflow); beyond that range the answer is the one at the clamp.
constexpr std::int64_t kPosixTzMaxAbsSeconds = 10000000000000LL;

/// A date rule of a POSIX TZ string ("M3.2.0/2", "J60", "59/-1").
struct PosixTzDateRule {
    enum class Kind { MonthWeekDay, JulianNoLeap, ZeroBasedDay };
    Kind kind = Kind::MonthWeekDay;
    int month = 1;          ///< Mm.w.d: 1..12
    int week = 1;           ///< Mm.w.d: 1..5 (5 = the last such weekday of the month)
    int weekday = 0;        ///< Mm.w.d: 0 = Sunday .. 6
    int day = 0;            ///< Jn: 1..365 (29 February never counted); n: 0..365 (counted)
    int timeSeconds = 7200; ///< local wall time of the change, -167h..+167h (default 02:00)
};

class PosixTz {
public:
    /// Parses a footer string (without the surrounding newlines). Strict: anything outside the grammar is an error
    /// "posixtz.<reason>"; a DST zone without explicit rules is rejected (the implementation-defined default is not guessed).
    static common::Result<PosixTz> parse(const std::string& text);

    /// UTC offset in seconds east at the instant (whole seconds since the epoch). Total for every input.
    int offsetAt(std::int64_t utcSeconds) const;

    /// Every instant in [lo, hi) at which a rule event fires (DST start or end), ascending, without duplicates. Not every event
    /// changes the offset (DST all year); callers compare offsetAt(t - 1) with offsetAt(t). The span is capped at 10,000 years.
    std::vector<std::int64_t> eventInstants(std::int64_t lo, std::int64_t hi) const;

    const std::string& text() const { return text_; }
    bool hasDst() const { return hasDst_; }
    int standardOffset() const { return stdOffset_; }
    int dstOffset() const { return dstOffset_; }

private:
    std::int64_t startUtc(int year) const;
    std::int64_t endUtc(int year) const;

    std::string text_;
    int stdOffset_ = 0;
    int dstOffset_ = 0;
    bool hasDst_ = false;
    PosixTzDateRule start_;
    PosixTzDateRule end_;
};

}  // namespace mithnah::time
