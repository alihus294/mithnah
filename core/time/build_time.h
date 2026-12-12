// When this binary's source was committed: the earliest instant a working PC clock can show (TimeSource's `buildTime`). A clock before it
// means a dead CMOS battery. Generated at configure time (core/time/CMakeLists.txt says from what); it is a floor, so an older value is
// harmless and a missing git never fails the build.
#pragma once

#include "common/civil_date.h"

namespace mithnah::time {

common::UtcMs buildTimeFloor();

}  // namespace mithnah::time
