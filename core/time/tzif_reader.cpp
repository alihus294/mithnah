#include "time/tzif_reader.h"

#include <utility>

namespace mithnah::time {

namespace {

using common::Error;
using common::Result;

constexpr std::size_t kHeaderBytes = 44;
constexpr std::size_t kMaxFooterBytes = 255;
constexpr int kMinUtOffset = -89999;  // RFC 8536 3.2: utoff SHOULD be in -89999..93599 (and MUST NOT be -2^31)
constexpr int kMaxUtOffset = 93599;

Result<TzifData> fail(const char* code, std::string message) { return Error{code, std::move(message)}; }

std::uint32_t be32(const unsigned char* p) {
    return (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) | static_cast<std::uint32_t>(p[3]);
}

std::int64_t be64(const unsigned char* p) {
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v = (v << 8) | static_cast<std::uint64_t>(p[i]);
    return static_cast<std::int64_t>(v);  // two's complement (GCC; the only compiler we build with)
}

struct Header {
    char version = 0;
    std::uint64_t isutcnt = 0, isstdcnt = 0, leapcnt = 0, timecnt = 0, typecnt = 0, charcnt = 0;
};

// Requires kHeaderBytes available at p.
bool readHeader(const unsigned char* p, Header* h) {
    if (p[0] != 'T' || p[1] != 'Z' || p[2] != 'i' || p[3] != 'f') return false;
    h->version = static_cast<char>(p[4]);
    h->isutcnt = be32(p + 20);
    h->isstdcnt = be32(p + 24);
    h->leapcnt = be32(p + 28);
    h->timecnt = be32(p + 32);
    h->typecnt = be32(p + 36);
    h->charcnt = be32(p + 40);
    return true;
}

// Every count is < 2^32, so these sums cannot overflow a uint64.
std::uint64_t v1DataBytes(const Header& h) {
    return h.timecnt * 5 + h.typecnt * 6 + h.charcnt + h.leapcnt * 8 + h.isstdcnt + h.isutcnt;
}
std::uint64_t v2DataBytes(const Header& h) {
    return h.timecnt * 9 + h.typecnt * 6 + h.charcnt + h.leapcnt * 12 + h.isstdcnt + h.isutcnt;
}

}  // namespace

Result<TzifData> parseTzif(const unsigned char* data, std::size_t size) {
    if (size > kTzifMaxBytes) return fail("tzif.too_large", "file larger than " + std::to_string(kTzifMaxBytes) + " bytes");
    if (data == nullptr || size < kHeaderBytes) return fail("tzif.truncated", "shorter than the v1 header");

    Header h1;
    if (!readHeader(data, &h1)) return fail("tzif.bad_magic", "missing TZif magic");
    if (h1.version == '\0') return fail("tzif.v1_unsupported", "version 1 file: 64-bit data and footer required");
    if (h1.version < '2' || h1.version > '4') return fail("tzif.bad_version", "unknown TZif version byte");

    const std::uint64_t remaining1 = size - kHeaderBytes;
    const std::uint64_t v1len = v1DataBytes(h1);
    if (v1len > remaining1 || remaining1 - v1len < kHeaderBytes)
        return fail("tzif.truncated", "v1 data block runs past the end, or no v2 header follows");
    const std::size_t off2 = kHeaderBytes + static_cast<std::size_t>(v1len);

    Header h;
    if (!readHeader(data + off2, &h)) return fail("tzif.bad_magic", "missing TZif magic of the v2 header");
    if (h.version < '2' || h.version > '4' || h.version != h1.version) return fail("tzif.bad_version", "v2 header version");

    // RFC 8536 3.1 count rules.
    if (h.typecnt == 0 || h.typecnt > 256) return fail("tzif.bad_counts", "typecnt must be 1..256");
    if (h.charcnt == 0) return fail("tzif.bad_counts", "charcnt must not be zero");
    if (h.isutcnt != 0 && h.isutcnt != h.typecnt) return fail("tzif.bad_counts", "isutcnt must be 0 or typecnt");
    if (h.isstdcnt != 0 && h.isstdcnt != h.typecnt) return fail("tzif.bad_counts", "isstdcnt must be 0 or typecnt");
    if (h.leapcnt != 0) return fail("tzif.leap_unsupported", "leap-second records are not supported (bundle is built with -L /dev/null)");

    const std::size_t start = off2 + kHeaderBytes;
    const std::uint64_t remaining = size - start;
    const std::uint64_t datalen = v2DataBytes(h);
    if (datalen > remaining) return fail("tzif.truncated", "v2 data block runs past the end");
    // From here every count is bounded by the file size (<= kTzifMaxBytes), so the allocations below are small.

    TzifData out;
    out.version = h.version;
    const unsigned char* p = data + start;
    const std::size_t timecnt = static_cast<std::size_t>(h.timecnt);
    const std::size_t typecnt = static_cast<std::size_t>(h.typecnt);
    const std::size_t charcnt = static_cast<std::size_t>(h.charcnt);

    out.transitions.reserve(timecnt);
    for (std::size_t i = 0; i < timecnt; ++i, p += 8) {
        const std::int64_t t = be64(p);
        if (t < -kTzifMaxAbsTransitionSeconds || t > kTzifMaxAbsTransitionSeconds)
            return fail("tzif.time_out_of_range", "transition time outside +-1e14 s");
        if (i > 0 && t <= out.transitions.back()) return fail("tzif.not_ascending", "transition times must strictly ascend");
        out.transitions.push_back(t);
    }
    out.typeIndex.reserve(timecnt);
    for (std::size_t i = 0; i < timecnt; ++i, ++p) {
        if (*p >= typecnt) return fail("tzif.bad_type_index", "transition type index out of range");
        out.typeIndex.push_back(*p);
    }
    out.types.reserve(typecnt);
    for (std::size_t i = 0; i < typecnt; ++i, p += 6) {
        const std::int32_t utoff = static_cast<std::int32_t>(be32(p));
        if (utoff < kMinUtOffset || utoff > kMaxUtOffset) return fail("tzif.bad_type", "utoff outside -89999..93599");
        if (p[4] > 1) return fail("tzif.bad_type", "isdst must be 0 or 1");
        if (p[5] >= charcnt) return fail("tzif.bad_abbreviation", "abbreviation index out of range");
        TzifType ty;
        ty.utOffset = utoff;
        ty.isDst = p[4] == 1;
        ty.abbrIndex = p[5];
        out.types.push_back(ty);
    }
    out.abbreviations.assign(reinterpret_cast<const char*>(p), charcnt);
    if (out.abbreviations.back() != '\0') return fail("tzif.bad_abbreviation", "designations must end with NUL");
    p += charcnt;
    // leapcnt == 0 here. Standard/wall then UT/local indicators: 0 or 1 each; a UT indicator of 1 requires standard = 1.
    const unsigned char* isstd = p;
    p += static_cast<std::size_t>(h.isstdcnt);
    const unsigned char* isut = p;
    p += static_cast<std::size_t>(h.isutcnt);
    for (std::size_t i = 0; i < static_cast<std::size_t>(h.isstdcnt); ++i)
        if (isstd[i] > 1) return fail("tzif.bad_indicator", "standard/wall indicator must be 0 or 1");
    for (std::size_t i = 0; i < static_cast<std::size_t>(h.isutcnt); ++i) {
        if (isut[i] > 1) return fail("tzif.bad_indicator", "UT/local indicator must be 0 or 1");
        if (isut[i] == 1 && (h.isstdcnt == 0 || isstd[i] != 1))
            return fail("tzif.bad_indicator", "UT indicator 1 requires standard indicator 1");
    }

    // Footer: "\n" <POSIX TZ string> "\n", and nothing after it.
    const unsigned char* end = data + size;
    if (p >= end || *p != '\n') return fail("tzif.bad_footer", "footer must start with a newline");
    ++p;
    const unsigned char* q = p;
    while (q < end && *q != '\n') {
        if (*q < 0x20 || *q > 0x7e) return fail("tzif.bad_footer", "footer contains a non-printable byte");
        ++q;
        if (static_cast<std::size_t>(q - p) > kMaxFooterBytes) return fail("tzif.bad_footer", "footer too long");
    }
    if (q >= end) return fail("tzif.bad_footer", "footer is not terminated by a newline");
    out.footerText.assign(reinterpret_cast<const char*>(p), static_cast<std::size_t>(q - p));
    if (q + 1 != end) return fail("tzif.trailing_data", "bytes after the footer");
    if (!out.footerText.empty()) {
        Result<PosixTz> footer = PosixTz::parse(out.footerText);
        if (!footer.ok()) return fail("tzif.bad_footer", footer.error().code + ": " + footer.error().message);
        out.footer = std::move(footer).value();
        out.hasFooter = true;
    }
    return out;
}

Result<TzifData> parseTzif(const std::string& bytes) {
    return parseTzif(reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size());
}

}  // namespace mithnah::time
