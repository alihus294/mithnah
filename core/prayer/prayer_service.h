// Prayer service: the old app's calculator semantics (src/main/prayer-times/{calculator,cache,index,config}.js) on top of the adhan
// port, plus the Phase 1 ruling-7 validity guard. Input is a civil date + coordinates; output is UTC instants. No clock, no time zone:
// the caller passes the local civil date (core/time works it out) and, for the next prayer, the current instant.
//
// Semantics kept from the old app (pinned by tests/golden/legacy-*.json):
//   - "Auto" resolves the method from the coordinates (regions.h) before anything else, as cache.js did;
//   - polar guard: |lat| > 65 is refused unless the method is MoonsightingCommittee (exactly 65 passes);
//   - shar'i midnight = (adjusted maghrib + adjusted next-day fajr) / 2, computed BEFORE the maghrib delay;
//   - the maghrib delay is applied only when finite and > 0, as Math.round(delay) minutes, unclamped here (the 0..60 clamp belongs to
//     the stored configuration: clampMaghribDelayMinutes);
//   - per-prayer adjustments are adhan adjustments (minutes, before rounding);
//   - next prayer: first of fajr, sunrise, dhuhr, maghrib, midnight with time >= now, else tomorrow's fajr.
// Added (Phase 1 ruling 7 as amended by Phase 3 ruling 1): the validity guard flags only real garbage, on the method's own times
// UNROUNDED (method adjustments included; user adjustments, rounding and the maghrib delay not): a missing value (Invalid Date),
// asr before dhuhr, or asr after sunset, with non-strict comparisons (asr == dhuhr or asr == sunset passes). Such a day is
// "unavailable at this latitude", the same state as the polar guard. Nothing else is compared: adhan's high-latitude fallback fajr
// and isha are valid even when they cross sunrise or maghrib (e.g. isha before maghrib at 64.8 N in late summer).
// Added (Phase 3 ruling 3): dates outside 1900-01-01 .. 2200-12-31 are refused (prayer.bad_date); years 0..99, which JavaScript's
// Date.UTC maps to 1900..1999, are therefore never computed.
// Added (Phase 3 ruling 2): nextPrayer reports "unavailable" as a state, never as an error.
// Dropped on purpose: the old cache keyed by UTC day but computed by local day (tests/golden/NOTES.md); there is no cache here.
#pragma once

#include <optional>
#include <string>

#include "common/civil_date.h"
#include "common/result.h"
#include "prayer/adhan_port.h"
#include "prayer/regions.h"

namespace mithnah::prayer {

/// Stable error codes (common::Error::code).
namespace errors {
constexpr const char* kBadLocation = "prayer.bad_location";      // lat/lng NaN or out of range
constexpr const char* kBadMethod = "prayer.bad_method";          // not "Auto" and not one of the 15 ids
constexpr const char* kBadDate = "prayer.bad_date";              // invalid civil date, or outside kMinDate..kMaxDate
constexpr const char* kPolarLatitude = "prayer.polar_latitude";  // |lat| > 65 with a method other than MoonsightingCommittee
constexpr const char* kInvalidResult = "prayer.invalid_result";  // adhan produced an Invalid Date for one of the six times
constexpr const char* kOutOfOrder = "prayer.out_of_order";       // ruling-7 guard
}  // namespace errors

/// Phase 3 ruling 3: the dates the service computes (inclusive). README "Exactness rules" proves the pow terms for this range.
constexpr common::CivilDate kMinDate{1900, 1, 1};
constexpr common::CivilDate kMaxDate{2200, 12, 31};
bool inSupportedRange(const common::CivilDate& date);

/// True when the error means "prayer times are not available at this latitude" (polar guard, invalid result, ruling-7 guard): the
/// wall shows the friendly state, not a fault.
bool isUnavailableAtLocation(const common::Error& error);

struct DayRequest {
    double latitude = 0;
    double longitude = 0;
    /// The civil date whose times are wanted (adhan's notion of the day; see tests/golden/NOTES.md item 6).
    common::CivilDate date;
    /// "Auto" or one of the 15 ids in methods.h.
    std::string method = "Auto";
    adhan::Madhab madhab = adhan::Madhab::Shafi;
    adhan::PrayerAdjustments adjustments;
    double maghribDelayMinutes = 0;
};

struct PrayerDay {
    common::CivilDate date;
    std::string method;  // resolved (never "Auto")
    adhan::Madhab madhab = adhan::Madhab::Shafi;
    common::UtcMs fajr;
    common::UtcMs sunrise;
    common::UtcMs dhuhr;
    common::UtcMs asr;
    common::UtcMs maghrib;  // includes the maghrib delay
    common::UtcMs isha;
    std::optional<common::UtcMs> midnight;  // shar'i midnight; absent when the next day's fajr is invalid
};

/// cache.js resolveMethod: "Auto" -> region method or fallback; any other string unchanged.
std::string resolveMethod(const std::string& method, double latitude, double longitude, const RegionTable& regions);

/// config.js clampInt(value, 0, 60, 0): non-finite -> 0, else Math.round clamped to 0..60.
int clampMaghribDelayMinutes(double raw);

common::Result<PrayerDay> calculateDay(const DayRequest& request, const RegionTable& regions);

enum class NextPrayerName { Fajr, Sunrise, Dhuhr, Maghrib, Midnight };
struct NextPrayer {
    NextPrayerName name = NextPrayerName::Fajr;
    common::UtcMs at;
    bool nextDay = false;
};

/// The first of fajr, sunrise, dhuhr, maghrib, midnight (when present) whose time is >= now; nothing when all have passed.
std::optional<NextPrayer> nextPrayerWithinDay(const PrayerDay& today, common::UtcMs now);

/// The answer of nextPrayer: the next prayer, or "unavailable" (the friendly wall state) with the reason's error code.
struct NextPrayerState {
    std::optional<NextPrayer> next;  ///< nothing: unavailable
    std::string unavailableCode;     ///< when unavailable: errors::kPolarLatitude / kInvalidResult / kOutOfOrder / kBadDate
    bool available() const { return next.has_value(); }
};

/// index.js getTodayAndNext: `request.date` must be the local civil date of `now`. Today's remaining prayers come first, whatever
/// tomorrow holds; when today has nothing left, the next civil day's fajr (nextDay = true). Phase 3 ruling 2: when today, or
/// tomorrow once today has nothing left, is unavailable at this location (isUnavailableAtLocation), the result is the
/// "unavailable" state, never an error; so is a tomorrow past kMaxDate. Errors are returned only for bad input (location,
/// method, date of today).
common::Result<NextPrayerState> nextPrayer(const DayRequest& request, common::UtcMs now, const RegionTable& regions);

}  // namespace mithnah::prayer
