// Hijri calendar ids, the mapping of the old app's ids, and the Arabic month names. Namespace mithnah::hijri.
#pragma once

#include <QString>

#include <optional>
#include <string>

namespace mithnah::hijri {

/// The three calendars the new app offers (Phase 2 order 2C).
///   Jafari       the default. Base = the Umm al-Qura table; the Shia community's own month starts come from the operator's
///                per-month correction and from month-start data shipped in updates (precedence: HijriCalendar::create).
///   UmmAlQura    the Umm al-Qura table (ICU islamic-umalqura), same base as Jafari.
///   IslamicCivil tabular civil Hijri (ICU islamic-civil, epoch 16 July 622 Julian, 30-year cycle).
enum class CalendarId { Jafari, UmmAlQura, IslamicCivil };

/// Result of reading a stored calendar id. `legacy` is true when the id is one of the old app's dropped ids that was mapped.
struct ParsedCalendarId {
    CalendarId id = CalendarId::Jafari;
    bool legacy = false;
};

/// Stable id strings: "jafari", "umm-al-qura", "islamic-civil".
const char* calendarIdToString(CalendarId id);

/// Accepts the three ids above plus the old app's ids, mapped as follows (the old `jafari` was ICU's astronomical `islamic`,
/// which the new `jafari` no longer is: its base is the Umm al-Qura table):
///   "intl-islamic" -> jafari        (was identical to the old jafari: ICU `islamic`)
///   "islamic"      -> jafari        (the ICU calendar name the old jafari used)
///   "astronomical" -> jafari        (named in the old calendars.js header comment for ICU `islamic`)
///   "islamic-tbla" -> islamic-civil (tabular, astronomical epoch 15 July 622: the same 30-year cycle one day earlier, so after
///                                    the mapping those users see a Hijri day one LESS than before, e.g. 2026-04-19 was 1447/11/3
///                                    under islamic-tbla and is 1447/11/2 under islamic-civil; an operator correction of +1
///                                    restores the old day for the current month)
/// Anything else, including case variants and surrounding spaces, gives nullopt: the caller falls back to jafari and logs it.
std::optional<ParsedCalendarId> parseCalendarId(const std::string& text);

/// Arabic month name for month 1..12 (spelling from the old app: src/main/hijri/calendars.js HIJRI_MONTHS). Empty for other values.
QString monthNameAr(int month);

}  // namespace mithnah::hijri
