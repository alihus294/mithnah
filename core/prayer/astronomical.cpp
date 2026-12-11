#include "prayer/astronomical.h"


#include "prayer/detail/js_math.h"

namespace mithnah::prayer::adhan {

// ---- MathUtils.js -----------------------------------------------------------------------------------------------------------

double degreesToRadians(double degrees) { return degrees * js::kPi / 180.0; }

double radiansToDegrees(double radians) { return radians * 180.0 / js::kPi; }

double normalizeToScale(double num, double max) { return num - max * js::floor(num / max); }

double unwindAngle(double angle) { return normalizeToScale(angle, 360.0); }

double quadrantShiftAngle(double angle) {
    if (angle >= -180 && angle <= 180) {
        return angle;
    }
    return angle - 360 * js::round(angle / 360);
}

// ---- Astronomical.js --------------------------------------------------------------------------------------------------------
namespace astronomical {

/* The geometric mean longitude of the sun in degrees. */
double meanSolarLongitude(double julianCentury) {
    const double T = julianCentury;
    /* Equation from Astronomical Algorithms page 163 */
    const double term1 = 280.4664567;
    const double term2 = 36000.76983 * T;
    const double term3 = 0.0003032 * js::pow(T, 2);
    const double L0 = term1 + term2 + term3;
    return unwindAngle(L0);
}

/* The geometric mean longitude of the moon in degrees. */
double meanLunarLongitude(double julianCentury) {
    const double T = julianCentury;
    /* Equation from Astronomical Algorithms page 144 */
    const double term1 = 218.3165;
    const double term2 = 481267.8813 * T;
    const double Lp = term1 + term2;
    return unwindAngle(Lp);
}

double ascendingLunarNodeLongitude(double julianCentury) {
    const double T = julianCentury;
    /* Equation from Astronomical Algorithms page 144 */
    const double term1 = 125.04452;
    const double term2 = 1934.136261 * T;
    const double term3 = 0.0020708 * js::pow(T, 2);
    const double term4 = js::pow(T, 3) / 450000;
    const double Omega = term1 - term2 + term3 + term4;
    return unwindAngle(Omega);
}

/* The mean anomaly of the sun. */
double meanSolarAnomaly(double julianCentury) {
    const double T = julianCentury;
    /* Equation from Astronomical Algorithms page 163 */
    const double term1 = 357.52911;
    const double term2 = 35999.05029 * T;
    const double term3 = 0.0001537 * js::pow(T, 2);
    const double M = term1 + term2 - term3;
    return unwindAngle(M);
}

/* The Sun's equation of the center in degrees. */
double solarEquationOfTheCenter(double julianCentury, double meanAnomaly) {
    const double T = julianCentury;
    /* Equation from Astronomical Algorithms page 164 */
    const double Mrad = degreesToRadians(meanAnomaly);
    const double term1 = (1.914602 - 0.004817 * T - 0.000014 * js::pow(T, 2)) * js::sin(Mrad);
    const double term2 = (0.019993 - 0.000101 * T) * js::sin(2 * Mrad);
    const double term3 = 0.000289 * js::sin(3 * Mrad);
    return term1 + term2 + term3;
}

/* The apparent longitude of the Sun, referred to the true equinox of the date. */
double apparentSolarLongitude(double julianCentury, double meanLongitude) {
    const double T = julianCentury;
    const double L0 = meanLongitude;
    /* Equation from Astronomical Algorithms page 164 */
    const double longitude = L0 + solarEquationOfTheCenter(T, meanSolarAnomaly(T));
    const double Omega = 125.04 - 1934.136 * T;
    const double Lambda = longitude - 0.00569 - 0.00478 * js::sin(degreesToRadians(Omega));
    return unwindAngle(Lambda);
}

/* The mean obliquity of the ecliptic, formula adopted by the International Astronomical Union. Represented in degrees. */
double meanObliquityOfTheEcliptic(double julianCentury) {
    const double T = julianCentury;
    /* Equation from Astronomical Algorithms page 147 */
    const double term1 = 23.439291;
    const double term2 = 0.013004167 * T;
    const double term3 = 0.0000001639 * js::pow(T, 2);
    const double term4 = 0.0000005036 * js::pow(T, 3);
    return term1 - term2 - term3 + term4;
}

/* The mean obliquity of the ecliptic, corrected for calculating the apparent position of the sun, in degrees. */
double apparentObliquityOfTheEcliptic(double julianCentury, double meanObliquityOfTheEcliptic) {
    const double T = julianCentury;
    const double Epsilon0 = meanObliquityOfTheEcliptic;
    /* Equation from Astronomical Algorithms page 165 */
    const double O = 125.04 - 1934.136 * T;
    return Epsilon0 + 0.00256 * js::cos(degreesToRadians(O));
}

/* Mean sidereal time, the hour angle of the vernal equinox, in degrees. */
double meanSiderealTime(double julianCentury) {
    const double T = julianCentury;
    /* Equation from Astronomical Algorithms page 165 */
    const double JD = T * 36525 + 2451545.0;
    const double term1 = 280.46061837;
    const double term2 = 360.98564736629 * (JD - 2451545);
    const double term3 = 0.000387933 * js::pow(T, 2);
    const double term4 = js::pow(T, 3) / 38710000;
    const double Theta = term1 + term2 + term3 - term4;
    return unwindAngle(Theta);
}

double nutationInLongitude(double /*julianCentury*/, double solarLongitude, double lunarLongitude, double ascendingNode) {
    const double L0 = solarLongitude;
    const double Lp = lunarLongitude;
    const double Omega = ascendingNode;
    /* Equation from Astronomical Algorithms page 144 */
    const double term1 = -17.2 / 3600 * js::sin(degreesToRadians(Omega));
    const double term2 = 1.32 / 3600 * js::sin(2 * degreesToRadians(L0));
    const double term3 = 0.23 / 3600 * js::sin(2 * degreesToRadians(Lp));
    const double term4 = 0.21 / 3600 * js::sin(2 * degreesToRadians(Omega));
    return term1 - term2 - term3 + term4;
}

double nutationInObliquity(double /*julianCentury*/, double solarLongitude, double lunarLongitude, double ascendingNode) {
    const double L0 = solarLongitude;
    const double Lp = lunarLongitude;
    const double Omega = ascendingNode;
    /* Equation from Astronomical Algorithms page 144 */
    const double term1 = 9.2 / 3600 * js::cos(degreesToRadians(Omega));
    const double term2 = 0.57 / 3600 * js::cos(2 * degreesToRadians(L0));
    const double term3 = 0.1 / 3600 * js::cos(2 * degreesToRadians(Lp));
    const double term4 = 0.09 / 3600 * js::cos(2 * degreesToRadians(Omega));
    return term1 + term2 + term3 - term4;
}

double altitudeOfCelestialBody(double observerLatitude, double declination, double localHourAngle) {
    const double Phi = observerLatitude;
    const double delta = declination;
    const double H = localHourAngle;
    /* Equation from Astronomical Algorithms page 93 */
    const double term1 = js::sin(degreesToRadians(Phi)) * js::sin(degreesToRadians(delta));
    const double term2 = js::cos(degreesToRadians(Phi)) * js::cos(degreesToRadians(delta)) * js::cos(degreesToRadians(H));
    return radiansToDegrees(js::asin(term1 + term2));
}

double approximateTransit(double longitude, double siderealTime, double rightAscension) {
    const double L = longitude;
    const double Theta0 = siderealTime;
    const double a2 = rightAscension;
    /* Equation from page Astronomical Algorithms 102 */
    const double Lw = L * -1;
    return normalizeToScale((a2 + Lw - Theta0) / 360, 1);
}

/* The time at which the sun is at its highest point in the sky (in universal time) */
double correctedTransit(double approximateTransit, double longitude, double siderealTime, double rightAscension,
                        double previousRightAscension, double nextRightAscension) {
    const double m0 = approximateTransit;
    const double L = longitude;
    const double Theta0 = siderealTime;
    const double a2 = rightAscension;
    const double a1 = previousRightAscension;
    const double a3 = nextRightAscension;
    /* Equation from page Astronomical Algorithms 102 */
    const double Lw = L * -1;
    const double Theta = unwindAngle(Theta0 + 360.985647 * m0);
    const double a = unwindAngle(interpolateAngles(a2, a1, a3, m0));
    const double H = quadrantShiftAngle(Theta - Lw - a);
    const double dm = H / -360;
    return (m0 + dm) * 24;
}

double correctedHourAngle(double approximateTransit, double angle, double latitude, double longitude, bool afterTransit,
                          double siderealTime, double rightAscension, double previousRightAscension, double nextRightAscension,
                          double declination, double previousDeclination, double nextDeclination) {
    const double m0 = approximateTransit;
    const double h0 = angle;
    const double Theta0 = siderealTime;
    const double a2 = rightAscension;
    const double a1 = previousRightAscension;
    const double a3 = nextRightAscension;
    const double d2 = declination;
    const double d1 = previousDeclination;
    const double d3 = nextDeclination;
    /* Equation from page Astronomical Algorithms 102 */
    const double Lw = longitude * -1;
    const double term1 = js::sin(degreesToRadians(h0)) - js::sin(degreesToRadians(latitude)) * js::sin(degreesToRadians(d2));
    const double term2 = js::cos(degreesToRadians(latitude)) * js::cos(degreesToRadians(d2));
    const double H0 = radiansToDegrees(js::acos(term1 / term2));
    const double m = afterTransit ? m0 + H0 / 360 : m0 - H0 / 360;
    const double Theta = unwindAngle(Theta0 + 360.985647 * m);
    const double a = unwindAngle(interpolateAngles(a2, a1, a3, m));
    const double delta = interpolate(d2, d1, d3, m);
    const double H = Theta - Lw - a;
    const double h = altitudeOfCelestialBody(latitude, delta, H);
    const double term3 = h - h0;
    const double term4 = 360 * js::cos(degreesToRadians(delta)) * js::cos(degreesToRadians(latitude)) * js::sin(degreesToRadians(H));
    const double dm = term3 / term4;
    return (m + dm) * 24;
}

/* Interpolation of a value given equidistant previous and next values and a factor equal to the fraction of the interpolated
   point's time over the time between values. */
double interpolate(double y2, double y1, double y3, double n) {
    /* Equation from Astronomical Algorithms page 24 */
    const double a = y2 - y1;
    const double b = y3 - y2;
    const double c = b - a;
    return y2 + n / 2 * (a + b + n * c);
}

/* Interpolation of three angles, accounting for angle unwinding. */
double interpolateAngles(double y2, double y1, double y3, double n) {
    /* Equation from Astronomical Algorithms page 24 */
    const double a = unwindAngle(y2 - y1);
    const double b = unwindAngle(y3 - y2);
    const double c = b - a;
    return y2 + n / 2 * (a + b + n * c);
}

/* The Julian Day for the given Gregorian date components. */
double julianDay(double year, double month, double day, double hours) {
    /* Equation from Astronomical Algorithms page 60 */
    const double Y = js::trunc(month > 2 ? year : year - 1);
    const double M = js::trunc(month > 2 ? month : month + 12);
    const double D = day + hours / 24;
    const double A = js::trunc(Y / 100);
    const double B = js::trunc(2 - A + js::trunc(A / 4));
    const double i0 = js::trunc(365.25 * (Y + 4716));
    const double i1 = js::trunc(30.6001 * (M + 1));
    return i0 + i1 + D + B - 1524.5;
}

/* Julian century from the epoch. */
double julianCentury(double julianDay) {
    /* Equation from Astronomical Algorithms page 163 */
    return (julianDay - 2451545.0) / 36525;
}

/* Whether or not a year is a leap year (has 366 days). */
bool isLeapYear(double year) {
    if (js::jsRemainder(year, 4) != 0) {
        return false;
    }
    if (js::jsRemainder(year, 100) == 0 && js::jsRemainder(year, 400) != 0) {
        return false;
    }
    return true;
}

double daysSinceSolstice(double dayOfYear, double year, double latitude) {
    double daysSinceSolstice = 0;
    const double northernOffset = 10;
    const double southernOffset = isLeapYear(year) ? 173 : 172;
    const double daysInYear = isLeapYear(year) ? 366 : 365;
    if (latitude >= 0) {
        daysSinceSolstice = dayOfYear + northernOffset;
        if (daysSinceSolstice >= daysInYear) {
            daysSinceSolstice = daysSinceSolstice - daysInYear;
        }
    } else {
        daysSinceSolstice = dayOfYear - southernOffset;
        if (daysSinceSolstice < 0) {
            daysSinceSolstice = daysSinceSolstice + daysInYear;
        }
    }
    return daysSinceSolstice;
}

}  // namespace astronomical

// ---- SolarCoordinates.js ----------------------------------------------------------------------------------------------------

SolarCoordinates::SolarCoordinates(double julianDay) {
    const double T = astronomical::julianCentury(julianDay);
    const double L0 = astronomical::meanSolarLongitude(T);
    const double Lp = astronomical::meanLunarLongitude(T);
    const double Omega = astronomical::ascendingLunarNodeLongitude(T);
    const double Lambda = degreesToRadians(astronomical::apparentSolarLongitude(T, L0));
    const double Theta0 = astronomical::meanSiderealTime(T);
    const double dPsi = astronomical::nutationInLongitude(T, L0, Lp, Omega);
    const double dEpsilon = astronomical::nutationInObliquity(T, L0, Lp, Omega);
    const double Epsilon0 = astronomical::meanObliquityOfTheEcliptic(T);
    const double EpsilonApparent = degreesToRadians(astronomical::apparentObliquityOfTheEcliptic(T, Epsilon0));

    /* declination: The declination of the sun, the angle between the rays of the Sun and the plane of the Earth's equator, in
       degrees. Equation from Astronomical Algorithms page 165 */
    declination = radiansToDegrees(js::asin(js::sin(EpsilonApparent) * js::sin(Lambda)));

    /* rightAscension: Right ascension of the Sun, the angular distance on the celestial equator from the vernal equinox to the hour
       circle, in degrees. Equation from Astronomical Algorithms page 165 */
    rightAscension = unwindAngle(radiansToDegrees(js::atan2(js::cos(EpsilonApparent) * js::sin(Lambda), js::cos(Lambda))));

    /* apparentSiderealTime: Apparent sidereal time, the hour angle of the vernal equinox, in degrees. Equation from Astronomical
       Algorithms page 88 */
    apparentSiderealTime = Theta0 + dPsi * 3600 * js::cos(degreesToRadians(Epsilon0 + dEpsilon)) / 3600;
}

}  // namespace mithnah::prayer::adhan
