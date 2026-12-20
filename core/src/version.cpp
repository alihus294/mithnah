#include "mithnah/version.h"

#include "version_config.h"

namespace mithnah {

namespace {

// Parses one decimal component starting at `pos`; advances `pos`. Rejects empty, non-digit and over-long input.
bool parsePart(const std::string& s, std::size_t& pos, int* out) {
    const std::size_t start = pos;
    long value = 0;
    while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
        if (pos - start == 9) return false;  // before the tenth digit is added: `long` has 32 bits on Windows, and the text can be a file name
        value = value * 10 + (s[pos] - '0');
        ++pos;
    }
    if (pos == start) return false;
    *out = static_cast<int>(value);
    return true;
}

}  // namespace

Version currentVersion() { return Version{MITHNAH_VERSION_MAJOR, MITHNAH_VERSION_MINOR, MITHNAH_VERSION_PATCH}; }

const char* versionString() { return MITHNAH_VERSION_STRING; }

const char* gitRevision() { return MITHNAH_GIT_REV; }

bool parseVersion(const std::string& text, Version* out) {
    Version v;
    std::size_t pos = 0;
    if (!parsePart(text, pos, &v.major)) return false;
    if (pos >= text.size() || text[pos++] != '.') return false;
    if (!parsePart(text, pos, &v.minor)) return false;
    if (pos >= text.size() || text[pos++] != '.') return false;
    if (!parsePart(text, pos, &v.patch)) return false;
    if (pos != text.size()) return false;
    if (out) *out = v;
    return true;
}

int compareVersions(const Version& a, const Version& b) {
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
    return 0;
}

std::string versionToString(const Version& v) {
    return std::to_string(v.major) + "." + std::to_string(v.minor) + "." + std::to_string(v.patch);
}

}  // namespace mithnah
