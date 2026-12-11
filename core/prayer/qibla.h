// Port of adhan-js 4.4.3 lib/cjs/Qibla.js: initial great-circle bearing to the Kaaba, degrees clockwise from true north, 0..360.
#pragma once

namespace mithnah::prayer {

double qiblaDirection(double latitude, double longitude);

}  // namespace mithnah::prayer
