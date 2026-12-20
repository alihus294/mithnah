#include "shell/wall_clock.h"

namespace mithnah::shell {

common::ClockReading WallClock::read() const {
    time::TimeSource* source = source_();
    if (!source) return osClock_.read();
    const time::TimeReading r = source->read();
    common::ClockReading out;
    out.utc = r.utc;
    out.wall = r.wall;
    out.osOffsetSeconds = r.zoneOffsetSeconds;
    return out;
}

}  // namespace mithnah::shell
