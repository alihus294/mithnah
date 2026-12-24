// Digits and number text for the wall (spec: "Arabic-Indic digits" everywhere a number is shown; the support code is the one documented
// exception, see errors/catalogue.h). Pure string functions, no fonts.
#pragma once

#include <QString>

#include <cstdint>

namespace mithnah::text {

/// ASCII '0'-'9' become U+0660..U+0669; every other character is kept (Latin letters, ':' '/' and so on).
QString toArabicIndic(const QString& text);
/// A whole number in Arabic-Indic digits; negative numbers keep a leading '-' (hyphen-minus).
QString arabicIndicNumber(std::int64_t value);
/// "٣ من ١٢"-style helpers are built by callers from these; this one pads to at least `width` digits with leading zeros ("٠٥").
QString arabicIndicPadded(std::int64_t value, int width);
/// A time of day as it is shown, "4:05": the hour without a leading zero, the minute on two digits. Latin digits: toArabicIndic for the screen.
inline QString hourMinute(int hour, int minute) { return QStringLiteral("%1:%2").arg(hour).arg(minute, 2, 10, QLatin1Char('0')); }

/// Wraps text in a left-to-right isolate (U+2066 .. U+2069) so Latin digits and letters keep their order inside right-to-left text
/// (the support code "1004" in the error panel).
QString ltrIsolate(const QString& text);

/// Free text a person typed (the announcement, the mosque, imam and place names): keeps the typed order of a TELEPHONE NUMBER in it, and
/// changes nothing else. Digits keep the script they were typed in; there is no outer isolate. A number is wrapped in U+202D .. U+202C, so
/// its groups stand left to right in right-to-left text («للتواصل 055 123 4567» is not drawn «4567 123 055»: a space between two groups of
/// digits resolves to the right-to-left level, UAX 9 N1). A text without such a number comes back byte for byte.
///
/// What is a telephone number (rulings 629, 630; the cases are in tests/data/phone_number_vectors.json, read by the C++ test and by the phone
/// page's test): an optional leading +, then two or more groups of digits (ASCII, Arabic-Indic or Persian; a group may be in brackets, and may hold a single . or / between digits: «123.4567»)
/// joined by ONE space or ONE hyphen each, 7 to 15 digits in all; a leading + alone is enough for a single group (without it the + is drawn
/// at the wrong end). It is NOT one when every group has one or two digits (a list: «10 20 30 40»), when it is three groups shaped like a date
/// (4+1..2+1..2 or 1..2+1..2+4 digits: «2026-12-20», «05-12-2026»), when every group is a year (four digits, 1300-1500 or 1900-2100:
/// «1446-1448»), or when it is joined to more digits by : or a comma before or after (a time, a list «1,2»). Lists, ranges, dates and
/// times therefore stay exactly as they are drawn today (right-to-left reading order, which is right for them).
/// Cannot be told apart, and kept as a telephone number: «100 200 300» and «12 345 678» (three groups of three digits, a thousands grouping
/// with spaces).
QString keepPhoneNumbers(const QString& text);

/// The support contact the operator typed («055 123 4567», «أبو أحمد 055-123-4567»), ready to draw in a right-to-left paragraph (ruling 630):
/// typed bidi controls dropped, trimmed, ASCII digits in the wall's script (Arabic-Indic and Persian digits typed as such are kept), then
/// keepPhoneNumbers. No outer isolate: the paragraph stays right to left, so the name comes first (at the right) and the number whole after it.
/// Empty or blank input gives an empty string.
QString contactText(const QString& typed);

}  // namespace mithnah::text
