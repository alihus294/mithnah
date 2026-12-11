// Port of adhan-js 4.4.3 lib/cjs/SolarTime.js. Times are fractional hours of the UTC day of the input civil date (may be < 0, >= 24
// or NaN, exactly like adhan).
#pragma once

#include "common/civil_date.h"
#include "prayer/astronomical.h"

namespace mithnah::prayer::adhan {

struct Coordinates {
    double latitude = 0;
    double longitude = 0;
};

class SolarTime {
public:
    /// `date` is the civil date adhan reads through getFullYear/getMonth/getDate (see tests/golden/NOTES.md).
    SolarTime(const common::CivilDate& date, const Coordinates& coordinates);

    double hourAngle(double angle, bool afterTransit) const;
    double afternoon(double shadowLength) const;

    Coordinates observer;
    SolarCoordinates solar;
    SolarCoordinates prevSolar;
    SolarCoordinates nextSolar;
    double approxTransit;
    double transit;
    double sunrise;
    double sunset;
};

}  // namespace mithnah::prayer::adhan
