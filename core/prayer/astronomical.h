// Port of adhan-js 4.4.3 lib/cjs/Astronomical.js, MathUtils.js and SolarCoordinates.js (Jean Meeus, "Astronomical Algorithms").
// Line-faithful: every expression keeps the JavaScript operation order, because the results must equal adhan bit for bit.
#pragma once

namespace mithnah::prayer::adhan {

// ---- MathUtils.js -----------------------------------------------------------------------------------------------------------
double degreesToRadians(double degrees);
double radiansToDegrees(double radians);
double normalizeToScale(double num, double max);
double unwindAngle(double angle);
double quadrantShiftAngle(double angle);

// ---- Astronomical.js --------------------------------------------------------------------------------------------------------
namespace astronomical {
double meanSolarLongitude(double julianCentury);
double meanLunarLongitude(double julianCentury);
double ascendingLunarNodeLongitude(double julianCentury);
double meanSolarAnomaly(double julianCentury);
double solarEquationOfTheCenter(double julianCentury, double meanAnomaly);
double apparentSolarLongitude(double julianCentury, double meanLongitude);
double meanObliquityOfTheEcliptic(double julianCentury);
double apparentObliquityOfTheEcliptic(double julianCentury, double meanObliquityOfTheEcliptic);
double meanSiderealTime(double julianCentury);
double nutationInLongitude(double julianCentury, double solarLongitude, double lunarLongitude, double ascendingNode);
double nutationInObliquity(double julianCentury, double solarLongitude, double lunarLongitude, double ascendingNode);
double altitudeOfCelestialBody(double observerLatitude, double declination, double localHourAngle);
double approximateTransit(double longitude, double siderealTime, double rightAscension);
double correctedTransit(double approximateTransit, double longitude, double siderealTime, double rightAscension,
                        double previousRightAscension, double nextRightAscension);
/// `coordinates` of adhan are passed as latitude/longitude.
double correctedHourAngle(double approximateTransit, double angle, double latitude, double longitude, bool afterTransit,
                          double siderealTime, double rightAscension, double previousRightAscension, double nextRightAscension,
                          double declination, double previousDeclination, double nextDeclination);
double interpolate(double y2, double y1, double y3, double n);
double interpolateAngles(double y2, double y1, double y3, double n);
double julianDay(double year, double month, double day, double hours = 0.0);
double julianCentury(double julianDay);
bool isLeapYear(double year);
double daysSinceSolstice(double dayOfYear, double year, double latitude);
}  // namespace astronomical

// ---- SolarCoordinates.js ----------------------------------------------------------------------------------------------------
struct SolarCoordinates {
    explicit SolarCoordinates(double julianDay);
    double declination;
    double rightAscension;
    double apparentSiderealTime;
};

}  // namespace mithnah::prayer::adhan
