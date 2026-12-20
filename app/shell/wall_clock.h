// The time the wall shows, as a Clock: the raw clock of this PC corrected by the application's one time source (its confirmed correction, the
// mosque's zone). FeatureHost::clock is this object. Everything a person reads as "now", and everything that is compared with a prayer time,
// takes it; what may not move when somebody confirms a time takes FeatureHost::osClock.
// UI thread only: the time source is. Monotonic time is passed through.
#pragma once

#include <functional>
#include <utility>

#include "common/clock.h"
#include "time/time_source.h"

namespace mithnah::shell {

class WallClock final : public common::Clock {
public:
    /// `source` may give null (not installed yet, or no zone rules): the PC's clock then, which is what the wall shows too.
    WallClock(const common::Clock& osClock, std::function<time::TimeSource*()> source) : osClock_(osClock), source_(std::move(source)) {}
    common::ClockReading read() const override;
    std::int64_t monotonicMs() const override { return osClock_.monotonicMs(); }

private:
    const common::Clock& osClock_;
    std::function<time::TimeSource*()> source_;
};

}  // namespace mithnah::shell
