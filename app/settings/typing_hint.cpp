#include "settings/typing_hint.h"

#include <QChar>

#include "common/wall_text.h"

namespace mithnah::settings::typing {

namespace {

/// The next code point of `t` at `i` (advances `i` over a surrogate pair). A lone surrogate comes back as itself and `lone` is set.
uint nextCodePoint(const QString& t, int& i, bool& lone) {
    const QChar c = t.at(i);
    lone = false;
    if (c.isHighSurrogate()) {
        if (i + 1 < t.size() && t.at(i + 1).isLowSurrogate()) {
            const uint cp = QChar::surrogateToUcs4(c, t.at(i + 1));
            ++i;
            return cp;
        }
        lone = true;
    } else if (c.isLowSurrogate()) {
        lone = true;
    }
    return c.unicode();
}

}  // namespace

bool latinWithoutArabic(const QString& text) {
    bool latin = false;
    for (int i = 0; i < text.size(); ++i) {
        bool lone = false;
        const uint cp = nextCodePoint(text, i, lone);
        if (lone || !QChar::isLetter(cp)) continue;
        const QChar::Script s = QChar::script(cp);
        if (s == QChar::Script_Arabic) return false;
        if (s == QChar::Script_Latin) latin = true;
    }
    return latin;
}

Problem check(const QString& trimmed) {
    if (trimmed.isEmpty()) return Problem::Empty;
    if (common::isWallText(trimmed)) return Problem::None;
    for (int i = 0; i < trimmed.size(); ++i) {
        bool lone = false;
        const uint cp = nextCodePoint(trimmed, i, lone);
        if (lone || !common::isWallTextAllowed(static_cast<char32_t>(cp))) return Problem::BadChars;
    }
    return Problem::NoLetter;
}

bool atLimit(const QString& text, int maxChars) { return maxChars > 0 && text.size() >= maxChars; }

}  // namespace mithnah::settings::typing
