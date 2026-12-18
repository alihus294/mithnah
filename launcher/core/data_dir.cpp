#include "launcher/core/data_dir.h"

#include "launcher/core/formats.h"

namespace mithnah::launcher {

namespace {

bool isSeparator(char16_t c) { return c == u'\\' || c == u'/'; }
bool isAsciiLetter(char16_t c) { return (c >= u'A' && c <= u'Z') || (c >= u'a' && c <= u'z'); }

// One segment as UTF-8, for the shared reserved-name rule (formats.h). Surrogates were checked already: pairs are well formed.
std::string toUtf8(const std::u16string& s, std::size_t pos, std::size_t len) {
    std::string out;
    for (std::size_t i = pos; i < pos + len; ++i) {
        unsigned long c = s[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < pos + len) c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00);
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (c >> 18));
            out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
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
    return !isReservedDeviceName(toUtf8(s, pos, len));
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
    constexpr char16_t kName[] = u"data-dir";
    constexpr std::size_t kNameLen = sizeof(kName) / sizeof(kName[0]) - 1;
    if (token.compare(name, kNameLen, kName) != 0) return false;
    const std::size_t after = name + kNameLen;
    return token.size() == after || token[after] == u'=';
}

DataDirChoice defaultDataDir(const std::u16string& appData, const std::u16string& root) {
    // Ruling 436: the strict rule is the flag's only. APPDATA is the user's real folder: anything absolute (drive-absolute, or UNC and
    // the other forms that start with two separators) is used as before, whatever its length; only an empty or relative value, which
    // would resolve against the install folder or the current drive, falls back.
    const bool driveAbsolute = appData.size() >= 3 && isAsciiLetter(appData[0]) && appData[1] == u':' && isSeparator(appData[2]);
    const bool doubleSeparator = appData.size() >= 2 && isSeparator(appData[0]) && isSeparator(appData[1]);
    std::u16string base = appData;
    while (!base.empty() && isSeparator(base.back())) base.pop_back();
    if ((driveAbsolute || doubleSeparator) && !base.empty()) return {base + u"\\Mithnah", "appdata"};
    return {root + u"\\data", "fallback"};
}

}  // namespace mithnah::launcher
