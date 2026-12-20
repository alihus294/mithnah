#include "launcher/core/formats.h"

#include <algorithm>
#include <array>
#include <map>
#include <set>

namespace mithnah::launcher {

namespace {

// The rules and limits of docs/rebuild/UPDATE-PACKAGE-RULES.md (ids P1-P11, S1-S3, L1-L3), the same as the app's (core/update/path_rules.cpp,
// manifest.h). launcher.exe is replaced only by the installer, so a value here stays in the field for years. The sizes are 64-bit on purpose:
// the exe is a 32-bit one.
constexpr std::size_t kMaxPathBytes = 200;                        // P1
constexpr std::size_t kMaxPathDepth = 16;                         // P7
constexpr std::size_t kMaxFiles = 5000;                           // L1
constexpr std::uint64_t kMaxFileBytes = 256ULL * 1024 * 1024;     // L2
constexpr std::uint64_t kMaxTreeBytes = 1024ULL * 1024 * 1024;    // L3
constexpr std::size_t kMaxSizeDigits = 12;

// P10: the zeros of the decimal digits of the BMP, each the first of ten in a row: what QChar::isDigit() finds, which looks at one UTF-16 unit
// and so never sees a digit above U+FFFF.
constexpr char32_t kDecimalZeros[] = {
    0x0030, 0x0660, 0x06F0, 0x07C0, 0x0966, 0x09E6, 0x0A66, 0x0AE6, 0x0B66, 0x0BE6, 0x0C66, 0x0CE6, 0x0D66, 0x0DE6, 0x0E50, 0x0ED0, 0x0F20, 0x1040, 0x1090,
    0x17E0, 0x1810, 0x1946, 0x19D0, 0x1A80, 0x1A90, 0x1B50, 0x1BB0, 0x1C40, 0x1C50, 0xA620, 0xA8D0, 0xA900, 0xA9D0, 0xA9F0, 0xAA50, 0xABF0, 0xFF10};
static_assert(sizeof(kDecimalZeros) / sizeof(kDecimalZeros[0]) == 37, "37 runs of ten digits");

bool isDecimalDigit(char32_t c) {
    for (const char32_t zero : kDecimalZeros)
        if (c >= zero && c < zero + 10) return true;
    return false;
}

// P2: reads the code point at *pos and moves *pos behind it. False: not valid UTF-8 (a stray or missing continuation byte, an overlong form, a
// surrogate, above U+10FFFF). Windows would turn such bytes into U+FFFD, and two different paths into one.
bool nextCodePoint(const std::string& s, std::size_t* pos, char32_t* out) {
    const auto byte = [&s](std::size_t i) { return static_cast<unsigned char>(s[i]); };
    const unsigned char lead = byte(*pos);
    std::size_t more = 0;
    char32_t c = lead, least = 0;
    if (lead >= 0x80) {
        if (lead >= 0xC0 && lead < 0xE0) { more = 1; c = lead & 0x1Fu; least = 0x80; }
        else if (lead >= 0xE0 && lead < 0xF0) { more = 2; c = lead & 0x0Fu; least = 0x800; }
        else if (lead >= 0xF0 && lead < 0xF8) { more = 3; c = lead & 0x07u; least = 0x10000; }
        else return false;
    }
    if (s.size() - *pos <= more) return false;
    for (std::size_t i = 1; i <= more; ++i) {
        const unsigned char b = byte(*pos + i);
        if ((b & 0xC0) != 0x80) return false;
        c = (c << 6) | (b & 0x3Fu);
    }
    if (c < least || (c >= 0xD800 && c < 0xE000) || c > 0x10FFFF) return false;
    *pos += more + 1;
    *out = c;
    return true;
}

// Splits into lines (LF or CRLF). A final newline is optional; any other empty line makes the text invalid (returns false).
bool splitLines(const std::string& text, std::vector<std::string>* out) {
    out->clear();
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        std::string line = text.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) return false;
        if (line.find('\r') != std::string::npos) return false;
        out->push_back(line);
        pos = nl + 1;
    }
    return true;
}

// "key value" with exactly one space; value non-empty.
bool keyValue(const std::string& line, const std::string& key, std::string* value) {
    if (line.size() <= key.size() + 1 || line.compare(0, key.size(), key) != 0 || line[key.size()] != ' ') return false;
    *value = line.substr(key.size() + 1);
    return !value->empty();
}

bool allDigits(const std::string& s) {
    if (s.empty()) return false;
    for (char c : s)
        if (c < '0' || c > '9') return false;
    return true;
}

bool isLowerHex(const std::string& s, std::size_t n) {
    if (s.size() != n) return false;
    for (char c : s)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}


// "N.N.N", 1-9 digits each (the same rule as core/src/version.cpp, which the Qt-free launcher does not link).
bool parseOrdered(const std::string& v, std::array<long, 3>* out) {
    std::size_t pos = 0;
    for (int part = 0; part < 3; ++part) {
        const std::size_t start = pos;
        long value = 0;
        while (pos < v.size() && v[pos] >= '0' && v[pos] <= '9') {
            if (pos - start >= 9) return false;
            value = value * 10 + (v[pos++] - '0');
        }
        if (pos == start) return false;
        (*out)[static_cast<std::size_t>(part)] = value;
        if (part < 2 && (pos >= v.size() || v[pos++] != '.')) return false;
    }
    return pos == v.size();
}

// Non-negative decimal of at most 15 digits (no overflow possible).
bool parseMs(const std::string& s, std::int64_t* out) {
    if (!allDigits(s) || s.size() > 15) return false;
    *out = static_cast<std::int64_t>(std::stoll(s));
    return true;
}

Status malformed(const std::string& why) { return Status::failure(kErrMalformed, why); }

}  // namespace

std::string foldCase(const std::string& s) {
    std::string out = s;
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

bool isReservedDeviceName(const std::string& segment) {
    // The name before the first dot, without the spaces before that dot: Win32 ignores them ("CON .txt" is CON).
    std::string base = foldCase(segment.substr(0, segment.find('.')));
    while (!base.empty() && base.back() == ' ') base.pop_back();
    // The app upper-cases the name with QString::toUpper(), which makes an I of U+0131 (C4 B1): "con\u0131n$" is CONIN$ there, so it is here. No other
    // character outside ASCII becomes a letter of these names.
    for (std::size_t i = base.find("\xC4\xB1"); i != std::string::npos; i = base.find("\xC4\xB1")) base.replace(i, 2, "i");
    for (const char* n : {"con", "prn", "aux", "nul", "conin$", "conout$", "clock$"})
        if (base == n) return true;
    if (base.compare(0, 3, "com") != 0 && base.compare(0, 3, "lpt") != 0) return false;
    const std::string digit = base.substr(3);
    // COM0-COM9 and LPT0-LPT9, also with the superscript digits Win32 accepts there (U+00B9, U+00B2, U+00B3 in UTF-8)
    return (digit.size() == 1 && digit[0] >= '0' && digit[0] <= '9') || digit == "\xC2\xB9" || digit == "\xC2\xB2" || digit == "\xC2\xB3";
}

bool isSafeRelativePath(const std::string& path) {
    if (path.empty() || path.size() > kMaxPathBytes || path[0] == '/') return false;
    if (foldCase(path) == ".mithnah-tree") return false;  // any case: NTFS would let it overwrite the tree file
    bool afterTilde = false;
    for (std::size_t pos = 0; pos < path.size();) {
        char32_t c = 0;
        if (!nextCodePoint(path, &pos, &c)) return false;
        if (c < 0x20 || c == 0x7F) return false;
        switch (c) {
        case U'\\': case U':': case U'*': case U'?': case U'"': case U'<': case U'>': case U'|': return false;
        default: break;
        }
        if (afterTilde && isDecimalDigit(c)) return false;  // "PROGRA~1": the 8.3 alias of another name
        afterTilde = c == U'~';
    }
    std::size_t start = 0, depth = 0;
    while (true) {
        if (++depth > kMaxPathDepth) return false;
        const std::size_t slash = path.find('/', start);
        const std::string seg = path.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        if (seg.empty() || seg == "." || seg == "..") return false;
        if (seg.back() == '.' || seg.back() == ' ') return false;
        if (isReservedDeviceName(seg)) return false;
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    return true;
}

bool isValidVersion(const std::string& v) {
    if (v.empty() || v.size() > 32) return false;
    for (char c : v) {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '.' || c == '+' || c == '-';
        if (!ok) return false;
    }
    return true;
}

bool isOrderedVersion(const std::string& version) {
    std::array<long, 3> v{};
    return parseOrdered(version, &v);
}

bool isNewerVersion(const std::string& candidate, const std::string& installed) {
    std::array<long, 3> c{}, i{};
    if (!parseOrdered(candidate, &c)) return false;
    if (!parseOrdered(installed, &i)) return true;
    return c > i;
}

Result<ArmedMarker> parseArmedMarker(const std::string& text) {
    std::vector<std::string> lines;
    ArmedMarker m;
    std::string utc, uptime;
    if (!splitLines(text, &lines) || lines.size() != 4 || lines[0] != "mithnah-armed 1" || !keyValue(lines[1], "version", &m.version) ||
        !keyValue(lines[2], "utc_ms", &utc) || !keyValue(lines[3], "uptime_ms", &uptime) || !isValidVersion(m.version) ||
        !parseMs(utc, &m.utcMs) || !parseMs(uptime, &m.uptimeMs))
        return Error{kErrMalformed, "bad armed marker"};
    return m;
}

std::string markerId(const ArmedMarker& marker) { return std::to_string(marker.utcMs) + " " + std::to_string(marker.uptimeMs); }

std::string armedRefusal(const ArmedMarker& marker, const std::string& stagedVersion, const ArmClock& now) {
    if (marker.version != stagedVersion) return "version";
    const std::int64_t wallAge = now.utcMs - marker.utcMs;
    const std::int64_t bootAge = now.uptimeMs - marker.uptimeMs;
    if (wallAge < 0 || bootAge < 0) return "future";  // the clock was set back, or the PC restarted since
    if (wallAge > kArmedMaxAgeMs || bootAge > kArmedMaxAgeMs) return "stale";
    return std::string();
}

Result<TreeManifest> parseManifest(const std::string& text, ManifestKind kind) {
    std::vector<std::string> lines;
    if (!splitLines(text, &lines)) return malformed("empty or blank line").error();
    const char* header = kind == ManifestKind::Tree ? "mithnah-tree 1" : "mithnah-staging 1";
    if (lines.size() < 3 || lines[0] != header) return malformed("missing or unknown header").error();
    TreeManifest m;
    if (!keyValue(lines[1], "version", &m.version) || !isValidVersion(m.version)) return malformed("bad version line").error();
    std::size_t i = 2;
    if (kind == ManifestKind::Staging && lines[i].compare(0, 5, "base ") == 0) {
        if (!keyValue(lines[i], "base", &m.base) || !isValidVersion(m.base)) return malformed("bad base line").error();
        ++i;
    }
    std::set<std::string> seen;
    std::uint64_t total = 0;
    for (; i < lines.size(); ++i) {
        std::string rest;
        if (!keyValue(lines[i], "file", &rest)) return malformed("unknown line").error();
        const std::size_t s1 = rest.find(' ');
        if (s1 == std::string::npos) return malformed("short file line").error();
        const std::size_t s2 = rest.find(' ', s1 + 1);
        if (s2 == std::string::npos) return malformed("short file line").error();
        ManifestEntry e;
        e.sha512 = rest.substr(0, s1);
        const std::string size = rest.substr(s1 + 1, s2 - s1 - 1);
        e.path = rest.substr(s2 + 1);
        if (!isLowerHex(e.sha512, 128)) return malformed("bad hash").error();
        if (!allDigits(size) || size.size() > kMaxSizeDigits) return malformed("bad size").error();
        e.size = std::stoull(size);  // <= 12 digits: no overflow, no exception
        if (e.size > kMaxFileBytes) return malformed("file too large").error();
        total += e.size;
        if (total > kMaxTreeBytes) return malformed("tree too large").error();
        if (!isSafeRelativePath(e.path)) return malformed("unsafe path").error();
        if (!seen.insert(foldCase(e.path)).second) return malformed("duplicate path").error();
        // A file and a directory of the same name ("a" and "a/b") cannot both exist.
        m.files.push_back(e);
        if (m.files.size() > kMaxFiles) return malformed("too many files").error();
    }
    if (m.files.empty()) return malformed("no files").error();
    std::map<std::string, std::string> directories;  // folded -> as spelled
    for (const ManifestEntry& e : m.files) {
        const std::string p = foldCase(e.path);
        for (std::size_t slash = p.find('/'); slash != std::string::npos; slash = p.find('/', slash + 1)) {
            if (seen.count(p.substr(0, slash))) return malformed("path is both file and directory").error();
            // "Plugins/a" and "plugins/b" share ONE directory on Windows, so the built tree could never list both spellings back.
            const std::string exact = e.path.substr(0, slash);
            if (directories.emplace(p.substr(0, slash), exact).first->second != exact)
                return malformed("two spellings of one directory").error();
        }
    }
    return m;
}

std::string serializeTree(const TreeManifest& m) {
    std::string out = "mithnah-tree 1\nversion " + m.version + "\n";
    for (const ManifestEntry& e : m.files) out += "file " + e.sha512 + " " + std::to_string(e.size) + " " + e.path + "\n";
    return out;
}

const char* phaseName(Phase p) {
    switch (p) {
    case Phase::Build: return "build";
    case Phase::Swap: return "swap";
    case Phase::Trial: return "trial";
    case Phase::Rollback: return "rollback";
    }
    return "build";
}

Result<Journal> parseJournal(const std::string& text) {
    std::vector<std::string> lines;
    if (!splitLines(text, &lines) || lines.size() < 6 || lines.size() > 9 || lines[0] != "mithnah-journal 1")
        return Error{kErrJournal, "bad journal header or line count"};
    Journal j;
    std::string phase, attempts;
    if (!keyValue(lines[1], "phase", &phase) || !keyValue(lines[2], "version", &j.version) ||
        !keyValue(lines[3], "previous", &j.previous) || !keyValue(lines[4], "attempts", &attempts) ||
        !keyValue(lines[5], "reason", &j.reason))
        return Error{kErrJournal, "bad journal keys"};
    if (phase == "build") j.phase = Phase::Build;
    else if (phase == "swap") j.phase = Phase::Swap;
    else if (phase == "trial") j.phase = Phase::Trial;
    else if (phase == "rollback") j.phase = Phase::Rollback;
    else return Error{kErrJournal, "unknown phase"};
    if (!isValidVersion(j.version) || !(j.previous == "unknown" || isValidVersion(j.previous)))
        return Error{kErrJournal, "bad version"};
    if (!allDigits(attempts) || attempts.size() > 6) return Error{kErrJournal, "bad attempts"};
    for (char c : j.reason)
        if (!((c >= 'a' && c <= 'z') || c == '.' || c == '_' || c == '-')) return Error{kErrJournal, "bad reason"};
    j.attempts = std::stoi(attempts);
    std::size_t i = 6;  // the optional lines, in this order
    if (i < lines.size() && keyValue(lines[i], "marker", &j.marker)) {
        const std::size_t space = j.marker.find(' ');
        if (space == std::string::npos || !allDigits(j.marker.substr(0, space)) || !allDigits(j.marker.substr(space + 1)))
            return Error{kErrJournal, "bad marker"};
        ++i;
    }
    std::string interrupted;
    if (i < lines.size() && keyValue(lines[i], "interrupted", &interrupted)) {
        if (!allDigits(interrupted) || interrupted.size() > 6) return Error{kErrJournal, "bad interrupted count"};
        j.interrupted = std::stoi(interrupted);
        ++i;
    }
    if (i < lines.size() && lines[i] == "restored yes") {
        j.restored = true;
        ++i;
    }
    if (i != lines.size()) return Error{kErrJournal, "unknown line"};
    return j;
}

std::string serializeJournal(const Journal& j) {
    return std::string("mithnah-journal 1\nphase ") + phaseName(j.phase) + "\nversion " + j.version + "\nprevious " + j.previous +
           "\nattempts " + std::to_string(j.attempts) +
           "\nreason " + j.reason + "\n" + (j.marker.empty() ? "" : "marker " + j.marker + "\n") +
           (j.interrupted > 0 ? "interrupted " + std::to_string(j.interrupted) + "\n" : "") + (j.restored ? "restored yes\n" : "");
}

std::vector<std::string> parseBadVersions(const std::string& text) {
    std::vector<std::string> out;
    for (std::size_t pos = 0; pos < text.size();) {
        std::size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        std::size_t from = pos, to = nl;
        auto blank = [&text](std::size_t i) { return text[i] == ' ' || text[i] == '\t' || text[i] == '\r'; };
        while (from < to && blank(from)) ++from;
        while (to > from && blank(to - 1)) --to;
        const std::string line = text.substr(from, to - from);
        if (isOrderedVersion(line) && std::find(out.begin(), out.end(), line) == out.end()) out.push_back(line);
        pos = nl + 1;
    }
    return out;
}

std::string serializeBadVersions(const std::vector<std::string>& versions) {
    std::string out = "mithnah-bad-versions 1\n";
    for (const std::string& v : versions) out += v + "\n";
    return out;
}

std::string serializeLastResult(const LastResult& r) {
    return "mithnah-update-result 1\nresult " + r.result + "\nversion " + r.version + "\nreason " + r.reason + "\n" +
           (r.count > 0 ? "count " + std::to_string(r.count) + "\n" : "");
}

Result<LastResult> parseLastResult(const std::string& text) {
    std::vector<std::string> lines;
    LastResult r;
    std::string count;
    if (!splitLines(text, &lines) || lines.size() < 4 || lines.size() > 5 || lines[0] != "mithnah-update-result 1" ||
        !keyValue(lines[1], "result", &r.result) || !keyValue(lines[2], "version", &r.version) ||
        !keyValue(lines[3], "reason", &r.reason))
        return Error{kErrMalformed, "bad last-result"};
    if (lines.size() == 5) {
        if (!keyValue(lines[4], "count", &count) || !allDigits(count) || count.size() > 6) return Error{kErrMalformed, "bad last-result count"};
        r.count = std::stoi(count);
    }
    return r;
}

}  // namespace mithnah::launcher
