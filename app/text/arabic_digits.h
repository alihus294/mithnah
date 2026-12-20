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
/// draw inside right-to-left text: digits in the wall's script (toArabicIndic; Arabic-Indic input is kept), every digit run forced left to
/// right with U+202D .. U+202C, the whole text in a left-to-right isolate.
///
/// Why the override: Arabic-Indic digits are bidi class AN, and a space or a hyphen between two groups of them resolves to the right-to-left
/// level even inside an LTR isolate (UAX 9, rule N1), so «055 123 4567» is drawn «4567 123 055» (checked with libfribidi; the F1 help golden
/// shows it). Inside U+202D the digits and the separators between them are plain left-to-right text.
///
/// A digit run is digits plus the separators + ( ) - . / : and the spaces BETWEEN them; a separator at its edge (a trailing space, a full
/// stop, a colon after a word) stays outside, and a ')' joins the run only when its '(' is in the run. Words before, between or after runs keep
/// their own direction. Bidi formatting characters already in the input (U+202A..U+202E, U+2066..U+2069) are dropped so typed text cannot end
/// the isolate early. Empty input gives an empty string.
QString typedNumberIsolate(const QString& typed);

}  // namespace mithnah::text
