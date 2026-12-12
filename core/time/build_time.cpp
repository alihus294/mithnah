#include "time/build_time.h"

#include "build_time_config.h"   // generated: core/time/CMakeLists.txt

namespace mithnah::time {

common::UtcMs buildTimeFloor() { return common::UtcMs{MITHNAH_BUILD_TIME_S * common::kMsPerSecond}; }

}  // namespace mithnah::time
