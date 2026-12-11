#include "prayer/solar_time.h"

#include "prayer/detail/js_math.h"

namespace mithnah::prayer::adhan {

namespace {
double julianDayOf(const common::CivilDate& date) {
    return astronomical::julianDay(date.y, date.m, date.d, 0);
}
}  // namespace

SolarTime::SolarTime(const common::CivilDate& date, const Coordinates& coordinates)
    : observer(coordinates),
      solar(julianDayOf(date)),
      prevSolar(julianDayOf(date) - 1),
      nextSolar(julianDayOf(date) + 1) {
    const double m0 = astronomical::approximateTransit(coordinates.longitude, solar.apparentSiderealTime, solar.rightAscension);
    const double solarAltitude = -50.0 / 60.0;
    approxTransit = m0;
    transit = astronomical::correctedTransit(m0, coordinates.longitude, solar.apparentSiderealTime, solar.rightAscension,
                                             prevSolar.rightAscension, nextSolar.rightAscension);
    sunrise = astronomical::correctedHourAngle(m0, solarAltitude, coordinates.latitude, coordinates.longitude, false,
                                               solar.apparentSiderealTime, solar.rightAscension, prevSolar.rightAscension,
                                               nextSolar.rightAscension, solar.declination, prevSolar.declination,
                                               nextSolar.declination);
    sunset = astronomical::correctedHourAngle(m0, solarAltitude, coordinates.latitude, coordinates.longitude, true,
                                              solar.apparentSiderealTime, solar.rightAscension, prevSolar.rightAscension,
                                              nextSolar.rightAscension, solar.declination, prevSolar.declination,
                                              nextSolar.declination);
}

double SolarTime::hourAngle(double angle, bool afterTransit) const {
    return astronomical::correctedHourAngle(approxTransit, angle, observer.latitude, observer.longitude, afterTransit,
                                            solar.apparentSiderealTime, solar.rightAscension, prevSolar.rightAscension,
                                            nextSolar.rightAscension, solar.declination, prevSolar.declination,
                                            nextSolar.declination);
}

double SolarTime::afternoon(double shadowLength) const {
    // adhan leaves the source of this shadow-angle formula unstated; reproduced as is.
    const double tangent = js::abs(observer.latitude - solar.declination);
    const double inverse = shadowLength + js::tan(degreesToRadians(tangent));
    const double angle = radiansToDegrees(js::atan(1.0 / inverse));
    return hourAngle(angle, true);
}

}  // namespace mithnah::prayer::adhan
