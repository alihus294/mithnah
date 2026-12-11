#include "prayer/qibla.h"

#include "prayer/astronomical.h"
#include "prayer/detail/js_math.h"

namespace mithnah::prayer {

double qiblaDirection(double latitude, double longitude) {
    using adhan::degreesToRadians;
    const double makkahLatitude = 21.4225241;
    const double makkahLongitude = 39.8261818;
    // Equation from "Spherical Trigonometry For the use of colleges and schools" page 50
    const double term1 = js::sin(degreesToRadians(makkahLongitude) - degreesToRadians(longitude));
    const double term2 = js::cos(degreesToRadians(latitude)) * js::tan(degreesToRadians(makkahLatitude));
    const double term3 = js::sin(degreesToRadians(latitude)) * js::cos(degreesToRadians(makkahLongitude) - degreesToRadians(longitude));
    const double angle = js::atan2(term1, term2 - term3);
    return adhan::unwindAngle(adhan::radiansToDegrees(angle));
}

}  // namespace mithnah::prayer
