#include "launcher/core/data_dir.h"

namespace mithnah::launcher {

namespace {

bool isSeparator(char16_t c) { return c == u'\\' || c == u'/'; }
bool isAsciiLetter(char16_t c) { return (c >= u'A' && c <= u'Z') || (c >= u'a' && c <= u'z'); }
char16_t asciiLower(char16_t c) { return c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c - u'A' + u'a') : c; }

bool equalsAsciiFolded(const std::u16string& s, std::size_t pos, std::size_t len, const char* lower) {
    for (std::size_t i = 0; i < len; ++i, ++lower)
        if (*lower == '\0' || asciiLower(s[pos + i]) != static_cast<char16_t>(*lower)) return false;
    return *lower == '\0';
}

// CON, PRN, AUX, NUL, COM1-9, LPT1-9, also with an extension ("nul.txt"): Win32 maps them to devices in any folder. The same rule as
// isReservedDeviceName in formats.cpp, on UTF-16.
bool isReservedDeviceName(const std::u16string& s, std::size_t pos, std::size_t len) {
    std::size_t baseLen = 0;
    while (baseLen < len && s[pos + baseLen] != u'.') ++baseLen;
    for (const char* n : {"con", "prn", "aux", "nul"})
        if (equalsAsciiFolded(s, pos, baseLen, n)) return true;
    if (baseLen == 4 && (equalsAsciiFolded(s, pos, 3, "com") || equalsAsciiFolded(s, pos, 3, "lpt")) && s[pos + 3] >= u'1' && s[pos + 3] <= u'9')
        return true;
    return false;
}

// One folder name between separators (README section 2 segment rule, the same as isSafeRelativePath in formats.cpp).
bool isSafeSegment(const std::u16string& s, std::size_t pos, std::size_t len) {
    if (len == 0) return false;  // doubled or trailing separator
    bool onlyDots = true;
    for (std::size_t i = 0; i < len; ++i)
        if (s[pos + i] != u'.') onlyDots = false;
    if (onlyDots) return false;  // ".", "..", "..."
    const char16_t last = s[pos + len - 1];
    if (last == u'.' || last == u' ') return false;  // Win32 drops it: the folder used would not be the folder named
    return !isReservedDeviceName(s, pos, len);
}

}  // namespace

bool isAcceptableDataDir(const std::u16string& path) {
    if (path.empty() || path.size() > kMaxDataDirUnits) return false;
    // "X:\" first: this alone refuses relative, drive-relative, root-relative, UNC and every \\?\ \\.\ \??\ form.
    if (path.size() < 4 || !isAsciiLetter(path[0]) || path[1] != u':' || !isSeparator(path[2])) return false;
    for (std::size_t i = 0; i < path.size(); ++i) {
        const char16_t c = path[i];
        if (c < 0x20 || c == 0x7F) return false;
        switch (c) {
        case u'*': case u'?': case u'"': case u'<': case u'>': case u'|': return false;
        case u':':
            if (i != 1) return false;  // an alternate data stream, or no valid name at all
            break;
        default: break;
        }
        if (c >= 0xD800 && c <= 0xDBFF) {  // high surrogate: must be followed by a low one
            if (i + 1 >= path.size() || path[i + 1] < 0xDC00 || path[i + 1] > 0xDFFF) return false;
            ++i;
        } else if (c >= 0xDC00 && c <= 0xDFFF) {
            return false;  // a low surrogate alone
        }
    }
    std::size_t start = 3;
    for (;;) {
        std::size_t end = start;
        while (end < path.size() && !isSeparator(path[end])) ++end;
        if (!isSafeSegment(path, start, end - start)) return false;
        if (end == path.size()) return true;
        start = end + 1;
    }
}

bool isAppDataDirArgument(const std::u16string& token) {
    std::size_t name = 0;
    if (token.compare(0, 2, u"--") == 0) name = 2;
    else if (token.compare(0, 1, u"-") == 0) name = 1;
    else return false;
    static const std::u16string kName = u"data-dir";
    if (token.compare(name, kName.size(), kName) != 0) return false;
    const std::size_t after = name + kName.size();
    return token.size() == after || token[after] == u'=';
}

DataDirChoice defaultDataDir(const std::u16string& appData, const std::u16string& root) {
    std::u16string base = appData;
    while (!base.empty() && isSeparator(base.back())) base.pop_back();
    if (!base.empty()) {
        std::u16string candidate = base + u"\\Mithnah";
        if (isAcceptableDataDir(candidate)) return {candidate, "appdata"};
    }
    return {root + u"\\data", "fallback"};
}

}  // namespace mithnah::launcher
