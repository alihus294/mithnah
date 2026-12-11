// Port of adhan-js 4.4.3 PrayerTimes and what it uses (lib/cjs/PrayerTimes.js, CalculationParameters.js, DateUtils.js,
// TimeComponents.js, PolarCircleResolution.js, HighLatitudeRule.js, Madhab.js, Rounding.js, Shafaq.js, Prayer.js and the
// season-adjusted twilights of Astronomical.js). Line-faithful, including adhan's quirks (tests/golden/NOTES.md):
//   - whole-second floor chain in TimeComponents before any rounding;
//   - isha = sunset + ishaInterval (not maghrib + interval);
//   - the angle-based maghrib is used only when sunset < it < isha;
//   - Rounding.Nearest/Up only move whole seconds and keep a fractional millisecond;
//   - Rounding.Up adds a full minute even when the seconds are already 0.
//
// Input: a civil date (the date adhan reads with getFullYear/getMonth/getDate) and coordinates. Output: JavaScript time values
// (ms since the epoch, integer-valued doubles) where NaN is adhan's Invalid Date. Nothing here reads a clock or a time zone.
#pragma once

#include <optional>
#include <string>

#include "common/civil_date.h"
#include "prayer/solar_time.h"

namespace mithnah::prayer::adhan {

enum class Madhab { Shafi, Hanafi };
enum class HighLatitudeRule { MiddleOfTheNight, SeventhOfTheNight, TwilightAngle };
enum class PolarCircleResolution { AqrabBalad, AqrabYaum, Unresolved };
enum class Rounding { Nearest, Up, None };
enum class Shafaq { General, Ahmer, Abyad };
enum class Prayer { Fajr, Sunrise, Dhuhr, Asr, Maghrib, Isha, None };

/// Madhab.js shadowLength.
double shadowLength(Madhab madhab);
/// HighLatitudeRule.recommended.
HighLatitudeRule recommendedHighLatitudeRule(const Coordinates& coordinates);

/// Minutes per prayer. adhan reads them as `x || 0`, so NaN counts as 0.
struct PrayerAdjustments {
    double fajr = 0;
    double sunrise = 0;
    double dhuhr = 0;
    double asr = 0;
    double maghrib = 0;
    double isha = 0;
};

struct NightPortions {
    double fajr;
    double isha;
};

/// CalculationParameters.js. `method` is adhan's method string (only "MoonsightingCommittee" changes behaviour).
struct CalculationParameters {
    std::string method = "Other";
    double fajrAngle = 0;
    double ishaAngle = 0;
    double ishaInterval = 0;
    double maghribAngle = 0;
    Madhab madhab = Madhab::Shafi;
    HighLatitudeRule highLatitudeRule = HighLatitudeRule::MiddleOfTheNight;
    PrayerAdjustments adjustments;
    PrayerAdjustments methodAdjustments;
    PolarCircleResolution polarCircleResolution = PolarCircleResolution::Unresolved;
    Rounding rounding = Rounding::Nearest;
    Shafaq shafaq = Shafaq::General;

    NightPortions nightPortions() const;
};

/// A JavaScript Date reduced to its time value: integer-valued ms since 1970-01-01T00:00Z, NaN for an Invalid Date.
struct JsDate {
    double t;
    bool valid() const { return t == t; }
    /// The instant, or nothing for an Invalid Date.
    std::optional<common::UtcMs> utc() const;
};

// ---- DateUtils.js / TimeComponents.js ---------------------------------------------------------------------------------------
JsDate dateByAddingSeconds(JsDate date, double seconds);
JsDate dateByAddingMinutes(JsDate date, double minutes);
JsDate roundedMinute(JsDate date, Rounding rounding = Rounding::Nearest);
/// DateUtils.dayOfYear of the civil date.
int dayOfYear(const common::CivilDate& date);

struct TimeComponents {
    explicit TimeComponents(double num);
    /// `new Date(Date.UTC(year, month0, date, hours, minutes, seconds))`.
    JsDate utcDate(const common::CivilDate& date) const;
    double hours;
    double minutes;
    double seconds;
};

// ---- Astronomical.js season-adjusted twilights (they return Dates) ------------------------------------------------------------
JsDate seasonAdjustedMorningTwilight(double latitude, double dayOfYear, double year, JsDate sunrise);
JsDate seasonAdjustedEveningTwilight(double latitude, double dayOfYear, double year, JsDate sunset, Shafaq shafaq);

// ---- PrayerTimes.js ---------------------------------------------------------------------------------------------------------
class PrayerTimes {
public:
    PrayerTimes(const Coordinates& coordinates, const common::CivilDate& date, const CalculationParameters& parameters);

    JsDate timeForPrayer(Prayer prayer) const;
    /// `date` is a time value (ms); NaN compares false like a JavaScript Date.
    Prayer currentPrayer(double date) const;
    Prayer nextPrayer(double date) const;

    Coordinates coordinates;
    common::CivilDate date;
    CalculationParameters calculationParameters;
    JsDate fajr;
    JsDate sunrise;
    JsDate dhuhr;
    JsDate asr;
    JsDate sunset;
    JsDate maghrib;
    JsDate isha;
};

}  // namespace mithnah::prayer::adhan
