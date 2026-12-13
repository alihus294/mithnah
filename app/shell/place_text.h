// How a place is written for the operator (ruling 152): nothing in Latin letters except a city that has no Arabic name. One set of functions
// for onboarding, help and the settings screen, so the same place reads the same everywhere.
//
//   zoneOffsetText(+3h)      «غرينتش +٣»          zoneLine(...)   «التوقيت: غرينتش +٣»      (half hours: «غرينتش +٥:٣٠», negative: «غرينتش -٣»)
//   coordinatesText(12.5, 45.25)  «العرض ١٢٫٥٠٠٠، الطول ٤٥٫٢٥٠٠»  (each number labelled so the decimal mark and the comma are never confused;
//                                 Arabic-Indic digits, «٫» (U+066B) for the decimals, the Arabic comma between; latitude first)
//   countryNameAr("IQ")      «العراق»              (content/data/countries-ar.json, generated from Unicode CLDR's Arabic territory names by
//                                                   tools/content/build-countries.py; EMPTY for a code it does not know: the caller then hides
//                                                   the country line, it never prints the code)
// The zone id (Asia/Baghdad) is never shown: the line comes from the offset in force at the given instant, read from the bundled zone rules.
#pragma once

#include <QString>

#include "common/civil_date.h"

namespace mithnah::shell::place {

/// «غرينتش +٣»: the offset of a zone from Greenwich. Whole hours without minutes. No bidi mark: in a right-to-left line the sign is read before its digits, as written.
QString zoneOffsetText(int offsetSeconds);
/// «التوقيت: غرينتش +٣» for an IANA zone at `now`, read from the bundled TZif rules in `tzDir` (content/tz). Empty when the zone cannot be read:
/// the caller then leaves the line out (the id is never a fallback).
QString zoneLine(const QString& zoneId, const QString& tzDir, common::UtcMs now);
/// The value only («غرينتش +٣»), for a row that already has the label.
QString zoneValue(const QString& zoneId, const QString& tzDir, common::UtcMs now);
/// «العرض ١٢٫٥٠٠٠، الطول ٤٥٫٢٥٠٠», four decimals.
QString coordinatesText(double lat, double lng);
/// The Arabic name of a country by its ISO 3166 alpha-2 code (any case); empty when unknown.
QString countryNameAr(const QString& isoCode);
/// The folder of the bundled zone rules by the same rule as the wall: $MITHNAH_CONTENT_DIR, else <application folder>/content, then "/tz".
QString defaultTzDir();

}  // namespace mithnah::shell::place
