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

/// Wraps text in a left-to-right isolate (U+2066 .. U+2069) so Latin digits and letters keep their order inside right-to-left text
/// (the support code "1004" in the error panel).
QString ltrIsolate(const QString& text);

/// Text a person typed that holds numbers (the support contact: «055 123 4567», «+966 55 123 4567», «أبو أحمد 055-123-4567»), made ready to
/// draw inside right-to-left text: trimmed, digits in the wall's script (toArabicIndic; Arabic-Indic and Persian digits typed as such are
/// kept), every digit run that is more than one unbroken group forced left to right with U+202D .. U+202C, the whole text in an LTR isolate.
///
/// Why the override: Arabic-Indic digits are bidi class AN, and a space or a hyphen between two groups of them resolves to the right-to-left
/// level even inside an LTR isolate (UAX 9, rule N1), so «055 123 4567» is drawn «4567 123 055» (checked with libfribidi; the F1 help golden
/// shows it). Inside U+202D the digits and the separators between them are plain left-to-right text.
///
/// The run rule is the phone page's (one rule, two implementations): [+(]*D(?:[D+()\-./ ]*D)?, D = U+0660..U+0669 or U+06F0..U+06F9, space =
/// U+0020 only, greedy, so a run ends at its last digit (a trailing space, a full stop or a ')' after the last digit stays outside). A run that
/// is only digits is NOT wrapped: it never needed it, and wrapping it moves the words around it («مكتب 14 الدعم» became «الدعم ١٤ مكتب» to the
/// reader). Words before, between or after runs keep their own direction. Bidi formatting characters already in the input (U+202A..U+202E,
/// U+2066..U+2069) are dropped so typed text cannot end the isolate early. Empty or blank input gives an empty string.
QString typedNumberIsolate(const QString& typed);

/// Free text a person typed (the announcement, the mosque, imam and place names): keeps the typed order of a TELEPHONE NUMBER in it, and
/// changes nothing else. Digits keep the script they were typed in; there is no outer isolate. A number is wrapped in U+202D .. U+202C, so
/// its groups stand left to right in right-to-left text («للتواصل 055 123 4567» is not drawn «4567 123 055»: a space between two groups of
/// digits resolves to the right-to-left level, UAX 9 N1). A text without such a number comes back byte for byte.
///
/// What is a telephone number (rulings 629, 630; the cases are in tests/data/phone_number_vectors.json, read by the C++ test and by the phone
/// page's test): an optional leading +, then two or more groups of digits (ASCII, Arabic-Indic or Persian; a group may be in brackets)
/// joined by ONE space or ONE hyphen each, 7 to 15 digits in all; a leading + alone is enough for a single group (without it the + is drawn
/// at the wrong end). It is NOT one when every group has one or two digits (a list: «10 20 30 40»), when it is three groups shaped like a date
/// (4+1..2+1..2 or 1..2+1..2+4 digits: «2026-12-20», «05-12-2026»), when every group is a year (four digits, 1300-1500 or 1900-2100:
/// «1446-1448»), or when it is joined to more digits by : / . , before or after (a time, a decimal, a longer number). Lists, ranges, dates and
/// times therefore stay exactly as they are drawn today (right-to-left reading order, which is right for them).
/// Cannot be told apart, and kept as a telephone number: «100 200 300» and «12 345 678» (three groups of three digits, a thousands grouping
/// with spaces).
QString keepPhoneNumbers(const QString& text);
