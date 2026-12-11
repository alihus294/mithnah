// Strict reader of TZif files (RFC 8536), the zone data bundled under content/tz/ (zic -b fat, no leap seconds).
// Only the version 2+ (64-bit) data block and the footer are used; the version 1 block is skipped by its declared size.
// The reader is total: any byte string yields TzifData or an Error "tzif.<reason>", never undefined behaviour. Every length is
// computed in 64-bit unsigned arithmetic and compared with the bytes that remain BEFORE anything is allocated, so an oversized
// count is rejected, not allocated (this matters on the 32-bit product). Pure C++17, no Qt. Namespace mithnah::time.
#pragma once

#include "common/result.h"
#include "time/posix_tz.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mithnah::time {

/// Largest file accepted (the biggest bundled zone is under 4 KiB).
constexpr std::size_t kTzifMaxBytes = 256 * 1024;
/// Transition times beyond +-1e14 s (about 3 million years) are rejected so that seconds * 1000 always fits an int64.
constexpr std::int64_t kTzifMaxAbsTransitionSeconds = 100000000000000LL;

struct TzifType {
    int utOffset = 0;            ///< seconds east of UTC, -89999..93599
    bool isDst = false;
    std::uint8_t abbrIndex = 0;  ///< index into TzifData::abbreviations
};

struct TzifData {
    char version = '2';                       ///< '2', '3' or '4'
    std::vector<std::int64_t> transitions;    ///< strictly ascending, seconds since the epoch
    std::vector<std::uint8_t> typeIndex;      ///< one per transition, each < types.size()
    std::vector<TzifType> types;              ///< at least one
    std::string abbreviations;                ///< NUL-separated designations
    std::string footerText;                   ///< POSIX TZ string between the newlines; may be empty
    bool hasFooter = false;                   ///< footerText parsed (non-empty)
    PosixTz footer;                           ///< valid when hasFooter
};

/// Parses a whole TZif file. Rejected (error codes): tzif.too_large, tzif.truncated, tzif.bad_magic, tzif.v1_unsupported,
/// tzif.bad_version, tzif.bad_counts, tzif.leap_unsupported, tzif.time_out_of_range, tzif.not_ascending, tzif.bad_type_index,
/// tzif.bad_type, tzif.bad_abbreviation, tzif.bad_indicator, tzif.bad_footer, tzif.trailing_data.
common::Result<TzifData> parseTzif(const unsigned char* data, std::size_t size);
common::Result<TzifData> parseTzif(const std::string& bytes);

}  // namespace mithnah::time
