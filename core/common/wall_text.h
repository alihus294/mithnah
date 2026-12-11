// WallText (Phase 3 ruling 13; remote/protocol README 2.1): the one rule for every free text a person reads on the wall or a
// phone (device names, announcement, search queries, typed place names). One C++ implementation for the remote server, the
// config importer and the wall's own editors.
//
// The rule, per code point: allowed are letters, marks, numbers, punctuation, symbols and plain spaces (Unicode general categories
// L, M, N, P, S, Zs), U+200C ZWNJ and U+200D ZWJ; everything else (controls, format characters such as U+200B and the bidi
// controls, surrogates, private use, unassigned code points and noncharacters, line/paragraph separators, and the blank-rendering
// U+115F, U+1160, U+3164, U+FFA0, U+2800) is refused anywhere. At least one letter or number is required.
//
// The code-point table is generated (tools/protocol/gen-walltext.mjs) from remote/protocol/wall-text-ranges.json, the same table
// the protocol schema's $defs/WallText pattern is generated from; it does not depend on the Unicode version of Qt (QChar).
// Nothing is stripped or normalised here: a caller that wants to clean text (an importer) decides that itself.
#pragma once

#include <QString>

namespace mithnah::common {

/// The code point may appear in a WallText.
bool isWallTextAllowed(char32_t codePoint);
/// The code point counts as visible (a letter or number); implies isWallTextAllowed.
bool isWallTextVisible(char32_t codePoint);

/// `text` (UTF-16) is a WallText: well-formed (no lone surrogate), only allowed code points, at least one visible one.
bool isWallText(const QString& text);
/// The empty string or a WallText (`$defs/WallTextOrEmpty`: "" clears an announcement).
bool isWallTextOrEmpty(const QString& text);

/// The Unicode version the table was generated from (e.g. "17.0").
const char* wallTextUnicodeVersion();

}  // namespace mithnah::common
