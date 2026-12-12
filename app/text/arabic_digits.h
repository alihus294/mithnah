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

}  // namespace mithnah::text
