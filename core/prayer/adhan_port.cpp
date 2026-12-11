#include "prayer/adhan_port.h"

#include <cstdint>

#include "prayer/detail/js_math.h"

namespace mithnah::prayer::adhan {

// ---- Madhab.js / HighLatitudeRule.js / CalculationParameters.js -------------------------------------------------------------

double shadowLength(Madhab madhab) {
    switch (madhab) {
    case Madhab::Shafi:
        return 1;
    case Madhab::Hanafi:
        return 2;
    }
    return 1;  // unreachable: every enumerator is handled above
}

HighLatitudeRule recommendedHighLatitudeRule(const Coordinates& coordinates) {
    if (coordinates.latitude > 48) {
        return HighLatitudeRule::SeventhOfTheNight;
    }
    return HighLatitudeRule::MiddleOfTheNight;
}

NightPortions CalculationParameters::nightPortions() const {
    switch (highLatitudeRule) {
    case HighLatitudeRule::MiddleOfTheNight:
        return {1.0 / 2, 1.0 / 2};
    case HighLatitudeRule::SeventhOfTheNight:
        return {1.0 / 7, 1.0 / 7};
    case HighLatitudeRule::TwilightAngle:
        return {fajrAngle / 60, ishaAngle / 60};
    }
    return {1.0 / 2, 1.0 / 2};  // unreachable: adhan throws for an unknown rule, the enum cannot hold one
}

// ---- DateUtils.js -----------------------------------------------------------------------------------------------------------

std::optional<common::UtcMs> JsDate::utc() const {
    if (!valid()) return std::nullopt;
    return common::UtcMs{static_cast<std::int64_t>(t)};
}

namespace {
bool operator<(JsDate a, JsDate b) { return a.t < b.t; }
bool operator>(JsDate a, JsDate b) { return a.t > b.t; }
}  // namespace

JsDate dateByAddingSeconds(JsDate date, double seconds) { return JsDate{js::newDate(date.t + seconds * 1000)}; }

JsDate dateByAddingMinutes(JsDate date, double minutes) { return dateByAddingSeconds(date, minutes * 60); }

JsDate roundedMinute(JsDate date, Rounding rounding) {
    const double seconds = js::getUtcSeconds(date.t);
    double offset = seconds >= 30 ? 60 - seconds : -1 * seconds;
    if (rounding == Rounding::Up) {
        offset = 60 - seconds;
    } else if (rounding == Rounding::None) {
        offset = 0;
    }
    return dateByAddingSeconds(date, offset);
}

int dayOfYear(const common::CivilDate& date) {
    int returnedDayOfYear = 0;
    const int feb = astronomical::isLeapYear(date.y) ? 29 : 28;
    const int months[12] = {31, feb, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    for (int i = 0; i < date.m - 1 && i < 12; i++) {
        returnedDayOfYear += months[i];
    }
    returnedDayOfYear += date.d;
    return returnedDayOfYear;
}

// ---- TimeComponents.js ------------------------------------------------------------------------------------------------------

TimeComponents::TimeComponents(double num) {
    hours = js::floor(num);
    minutes = js::floor((num - hours) * 60);
    seconds = js::floor((num - (hours + minutes / 60)) * 60 * 60);
}

JsDate TimeComponents::utcDate(const common::CivilDate& date) const {
    return JsDate{js::dateUtc(date.y, date.m - 1, date.d, hours, minutes, seconds)};
}

// ---- Astronomical.js season-adjusted twilights ------------------------------------------------------------------------------

namespace {
double seasonAdjustment(double a, double b, double c, double d, double dayOfYear, double year, double latitude) {
    const double dyy = astronomical::daysSinceSolstice(dayOfYear, year, latitude);
    if (dyy < 91) {
        return a + (b - a) / 91.0 * dyy;
    } else if (dyy < 137) {
        return b + (c - b) / 46.0 * (dyy - 91);
    } else if (dyy < 183) {
        return c + (d - c) / 46.0 * (dyy - 137);
    } else if (dyy < 229) {
        return d + (c - d) / 46.0 * (dyy - 183);
    } else if (dyy < 275) {
        return c + (b - c) / 46.0 * (dyy - 229);
    } else {
        return b + (a - b) / 91.0 * (dyy - 275);
    }
}
}  // namespace

JsDate seasonAdjustedMorningTwilight(double latitude, double dayOfYear, double year, JsDate sunrise) {
    const double a = 75 + 28.65 / 55.0 * js::abs(latitude);
    const double b = 75 + 19.44 / 55.0 * js::abs(latitude);
    const double c = 75 + 32.74 / 55.0 * js::abs(latitude);
    const double d = 75 + 48.1 / 55.0 * js::abs(latitude);
    const double adjustment = seasonAdjustment(a, b, c, d, dayOfYear, year, latitude);
    return dateByAddingSeconds(sunrise, js::round(adjustment * -60.0));
}

JsDate seasonAdjustedEveningTwilight(double latitude, double dayOfYear, double year, JsDate sunset, Shafaq shafaq) {
    double a, b, c, d;
    if (shafaq == Shafaq::Ahmer) {
        a = 62 + 17.4 / 55.0 * js::abs(latitude);
        b = 62 - 7.16 / 55.0 * js::abs(latitude);
        c = 62 + 5.12 / 55.0 * js::abs(latitude);
        d = 62 + 19.44 / 55.0 * js::abs(latitude);
    } else if (shafaq == Shafaq::Abyad) {
        a = 75 + 25.6 / 55.0 * js::abs(latitude);
        b = 75 + 7.16 / 55.0 * js::abs(latitude);
        c = 75 + 36.84 / 55.0 * js::abs(latitude);
        d = 75 + 81.84 / 55.0 * js::abs(latitude);
    } else {
        a = 75 + 25.6 / 55.0 * js::abs(latitude);
        b = 75 + 2.05 / 55.0 * js::abs(latitude);
        c = 75 - 9.21 / 55.0 * js::abs(latitude);
        d = 75 + 6.14 / 55.0 * js::abs(latitude);
    }
    const double adjustment = seasonAdjustment(a, b, c, d, dayOfYear, year, latitude);
    return dateByAddingSeconds(sunset, js::round(adjustment * 60.0));
}

// ---- PolarCircleResolution.js -----------------------------------------------------------------------------------------------

namespace {
constexpr double kLatitudeVariationStep = 0.5;  // Degrees to add/remove at each resolution step
constexpr double kUnsafeLatitude = 65;          // Based on https://en.wikipedia.org/wiki/Midnight_sun

bool isValidSolarTime(const SolarTime& solarTime) { return !js::isNaN(solarTime.sunrise) && !js::isNaN(solarTime.sunset); }

struct Resolved {
    SolarTime solarTime;
    SolarTime tomorrowSolarTime;
};

// adhan recurses; the loops below take the same steps in the same order.
std::optional<Resolved> aqrabYaumResolver(const Coordinates& coordinates, const common::CivilDate& date) {
    double daysAdded = 1;
    double direction = 1;
    for (;;) {
        if (daysAdded > js::ceil(365.0 / 2)) {
            return std::nullopt;
        }
        const common::CivilDate testDate = common::addDays(date, static_cast<std::int64_t>(direction * daysAdded));
        const common::CivilDate tomorrow = common::addDays(testDate, 1);
        SolarTime solarTime(testDate, coordinates);
        SolarTime tomorrowSolarTime(tomorrow, coordinates);
        if (!isValidSolarTime(solarTime) || !isValidSolarTime(tomorrowSolarTime)) {
            daysAdded = daysAdded + (direction > 0 ? 0 : 1);
            direction = -direction;
            continue;
        }
        return Resolved{solarTime, tomorrowSolarTime};
    }
}

std::optional<Resolved> aqrabBaladResolver(const Coordinates& coordinates, const common::CivilDate& date, double latitude) {
    for (;;) {
        const Coordinates shifted{latitude, coordinates.longitude};
        SolarTime solarTime(date, shifted);
        const common::CivilDate tomorrow = common::addDays(date, 1);
        SolarTime tomorrowSolarTime(tomorrow, shifted);
        if (!isValidSolarTime(solarTime) || !isValidSolarTime(tomorrowSolarTime)) {
            if (js::abs(latitude) >= kUnsafeLatitude) {
                latitude = latitude - js::sign(latitude) * kLatitudeVariationStep;
                continue;
            }
            return std::nullopt;
        }
        return Resolved{solarTime, tomorrowSolarTime};
    }
}

Resolved polarCircleResolvedValues(PolarCircleResolution resolver, const common::CivilDate& date, const Coordinates& coordinates) {
    std::optional<Resolved> r;
    switch (resolver) {
    case PolarCircleResolution::AqrabYaum:
        r = aqrabYaumResolver(coordinates, date);
        break;
    case PolarCircleResolution::AqrabBalad: {
        const double latitude = coordinates.latitude;
        r = aqrabBaladResolver(coordinates, date, latitude - js::sign(latitude) * kLatitudeVariationStep);
        break;
    }
    case PolarCircleResolution::Unresolved:
        break;
    }
    if (r) return *r;
    return Resolved{SolarTime(date, coordinates), SolarTime(common::addDays(date, 1), coordinates)};
}
}  // namespace

// ---- PrayerTimes.js ---------------------------------------------------------------------------------------------------------

PrayerTimes::PrayerTimes(const Coordinates& coordinates_, const common::CivilDate& date_, const CalculationParameters& parameters)
    : coordinates(coordinates_), date(date_), calculationParameters(parameters) {
    const CalculationParameters& p = calculationParameters;
    SolarTime solarTime(date, coordinates);
    JsDate dhuhrTime = TimeComponents(solarTime.transit).utcDate(date);
    JsDate sunriseTime = TimeComponents(solarTime.sunrise).utcDate(date);
    JsDate sunsetTime = TimeComponents(solarTime.sunset).utcDate(date);
    const common::CivilDate tomorrow = common::addDays(date, 1);
    SolarTime tomorrowSolarTime(tomorrow, coordinates);
    const PolarCircleResolution polarCircleResolver = p.polarCircleResolution;

    if ((!sunriseTime.valid() || !sunsetTime.valid() || js::isNaN(tomorrowSolarTime.sunrise)) &&
        polarCircleResolver != PolarCircleResolution::Unresolved) {
        const Resolved resolved = polarCircleResolvedValues(polarCircleResolver, date, coordinates);
        solarTime = resolved.solarTime;
        tomorrowSolarTime = resolved.tomorrowSolarTime;
        dhuhrTime = TimeComponents(solarTime.transit).utcDate(date);
        sunriseTime = TimeComponents(solarTime.sunrise).utcDate(date);
        sunsetTime = TimeComponents(solarTime.sunset).utcDate(date);
    }

    const JsDate asrTime = TimeComponents(solarTime.afternoon(shadowLength(p.madhab))).utcDate(date);
    const JsDate tomorrowSunrise = TimeComponents(tomorrowSolarTime.sunrise).utcDate(tomorrow);
    const double night = (tomorrowSunrise.t - sunsetTime.t) / 1000;
    double nightFraction;

    JsDate fajrTime = TimeComponents(solarTime.hourAngle(-1 * p.fajrAngle, false)).utcDate(date);
    // special case for moonsighting committee above latitude 55
    if (p.method == "MoonsightingCommittee" && coordinates.latitude >= 55) {
        nightFraction = night / 7;
        fajrTime = dateByAddingSeconds(sunriseTime, -nightFraction);
    }

    JsDate safeFajr{js::kNaN};
    if (p.method == "MoonsightingCommittee") {
        safeFajr = seasonAdjustedMorningTwilight(coordinates.latitude, adhan::dayOfYear(date), date.y, sunriseTime);
    } else {
        const double portion = p.nightPortions().fajr;
        nightFraction = portion * night;
        safeFajr = dateByAddingSeconds(sunriseTime, -nightFraction);
    }

    if (js::isNaN(fajrTime.t) || safeFajr > fajrTime) {
        fajrTime = safeFajr;
    }

    JsDate ishaTime{js::kNaN};
    if (p.ishaInterval > 0) {
        ishaTime = dateByAddingMinutes(sunsetTime, p.ishaInterval);
    } else {
        ishaTime = TimeComponents(solarTime.hourAngle(-1 * p.ishaAngle, true)).utcDate(date);
        // special case for moonsighting committee above latitude 55
        if (p.method == "MoonsightingCommittee" && coordinates.latitude >= 55) {
            nightFraction = night / 7;
            ishaTime = dateByAddingSeconds(sunsetTime, nightFraction);
        }

        JsDate safeIsha{js::kNaN};
        if (p.method == "MoonsightingCommittee") {
            safeIsha = seasonAdjustedEveningTwilight(coordinates.latitude, adhan::dayOfYear(date), date.y, sunsetTime, p.shafaq);
        } else {
            const double portion = p.nightPortions().isha;
            nightFraction = portion * night;
            safeIsha = dateByAddingSeconds(sunsetTime, nightFraction);
        }

        if (js::isNaN(ishaTime.t) || safeIsha < ishaTime) {
            ishaTime = safeIsha;
        }
    }

    JsDate maghribTime = sunsetTime;
    if (js::truthy(p.maghribAngle)) {
        const JsDate angleBasedMaghrib = TimeComponents(solarTime.hourAngle(-1 * p.maghribAngle, true)).utcDate(date);
        if (sunsetTime < angleBasedMaghrib && ishaTime > angleBasedMaghrib) {
            maghribTime = angleBasedMaghrib;
        }
    }

    const double fajrAdjustment = js::orZero(p.adjustments.fajr) + js::orZero(p.methodAdjustments.fajr);
    const double sunriseAdjustment = js::orZero(p.adjustments.sunrise) + js::orZero(p.methodAdjustments.sunrise);
    const double dhuhrAdjustment = js::orZero(p.adjustments.dhuhr) + js::orZero(p.methodAdjustments.dhuhr);
    const double asrAdjustment = js::orZero(p.adjustments.asr) + js::orZero(p.methodAdjustments.asr);
    const double maghribAdjustment = js::orZero(p.adjustments.maghrib) + js::orZero(p.methodAdjustments.maghrib);
    const double ishaAdjustment = js::orZero(p.adjustments.isha) + js::orZero(p.methodAdjustments.isha);

    fajr = roundedMinute(dateByAddingMinutes(fajrTime, fajrAdjustment), p.rounding);
    sunrise = roundedMinute(dateByAddingMinutes(sunriseTime, sunriseAdjustment), p.rounding);
    dhuhr = roundedMinute(dateByAddingMinutes(dhuhrTime, dhuhrAdjustment), p.rounding);
    asr = roundedMinute(dateByAddingMinutes(asrTime, asrAdjustment), p.rounding);
    sunset = roundedMinute(sunsetTime, p.rounding);
    maghrib = roundedMinute(dateByAddingMinutes(maghribTime, maghribAdjustment), p.rounding);
    isha = roundedMinute(dateByAddingMinutes(ishaTime, ishaAdjustment), p.rounding);
}

JsDate PrayerTimes::timeForPrayer(Prayer prayer) const {
    switch (prayer) {
    case Prayer::Fajr:
        return fajr;
    case Prayer::Sunrise:
        return sunrise;
    case Prayer::Dhuhr:
        return dhuhr;
    case Prayer::Asr:
        return asr;
    case Prayer::Maghrib:
        return maghrib;
    case Prayer::Isha:
        return isha;
    case Prayer::None:
        break;
    }
    return JsDate{js::kNaN};  // adhan returns null
}

Prayer PrayerTimes::currentPrayer(double date) const {
    if (date >= isha.t) return Prayer::Isha;
    if (date >= maghrib.t) return Prayer::Maghrib;
    if (date >= asr.t) return Prayer::Asr;
    if (date >= dhuhr.t) return Prayer::Dhuhr;
    if (date >= sunrise.t) return Prayer::Sunrise;
    if (date >= fajr.t) return Prayer::Fajr;
    return Prayer::None;
}

Prayer PrayerTimes::nextPrayer(double date) const {
    if (date >= isha.t) return Prayer::None;
    if (date >= maghrib.t) return Prayer::Isha;
    if (date >= asr.t) return Prayer::Maghrib;
    if (date >= dhuhr.t) return Prayer::Asr;
    if (date >= sunrise.t) return Prayer::Dhuhr;
    if (date >= fajr.t) return Prayer::Sunrise;
    return Prayer::Fajr;
}

}  // namespace mithnah::prayer::adhan
