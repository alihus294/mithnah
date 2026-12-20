// Injectable clock. Everything that needs "now" takes a `const Clock&`; production passes systemClock(), tests pass FakeClock. No
// other code reads the OS clock (CI greps for QDateTime::current*/time()/GetSystemTime outside core/common).
// One read returns UTC, the OS wall-clock fields and the OS offset from the SAME instant, so they can never disagree because a second
// boundary fell between two calls. Pure C++17 interface; the system implementation (clock.cpp) uses QtCore only.
// Time model: docs/rebuild/spec/DIRECTOR-VERDICT.md "Time model" (the OS wall clock is what the caretaker sees; UTC is derived from it
// with the bundled zone rules in core/time; the OS offset is only compared with those rules, never trusted over them).
#pragma once

#include <cstdint>

#include "civil_date.h"

namespace mithnah::common {

/// What the OS clock says at one instant.
struct ClockReading {
    UtcMs utc;                  ///< the OS clock's UTC instant
    CivilDateTime wall;         ///< the local date and time the OS shows (what is on the Windows taskbar)
    int osOffsetSeconds = 0;    ///< OS local time minus UTC at that instant, DST included (Baghdad +10800, New York in July -14400)
};

class Clock {
public:
    virtual ~Clock() = default;
    virtual ClockReading read() const = 0;
    /// Milliseconds that only ever go forward, at the rate of real time, whoever sets the OS clock meanwhile. For lengths of time (a question that
    /// waits 60 s), never for a date: the zero is arbitrary and differs between runs. The default is the real one, shared by the whole process; a
    /// clock that tests move overrides it.
    virtual std::int64_t monotonicMs() const;

    UtcMs nowUtc() const { return read().utc; }
    CivilDateTime osWallFields() const { return read().wall; }
    int osOffsetSeconds() const { return read().osOffsetSeconds; }
};

/// The real OS clock. Stateless; the returned reference is valid for the whole process.
const Clock& systemClock();

/// A clock tests drive by hand. The wall fields are always utc + offset (set an offset the zone rules disagree with to test the
/// "Windows offset disagrees with the bundled rules" path; set an old utc to test the dead-CMOS path). advanceMs() is time passing: both
/// clocks move. setUtc() is somebody setting the PC's clock: the monotonic one does not notice. It never goes back.
class FakeClock final : public Clock {
public:
    explicit FakeClock(UtcMs utc = UtcMs{0}, int osOffsetSeconds = 0) : utc_(utc), offsetSeconds_(osOffsetSeconds) {}

    ClockReading read() const override {
        ClockReading r;
        r.utc = utc_;
        r.osOffsetSeconds = offsetSeconds_;
        r.wall = utcFieldsFromUtcMs(plusMs(utc_, static_cast<std::int64_t>(offsetSeconds_) * kMsPerSecond));
        return r;
    }

    void setUtc(UtcMs utc) { utc_ = utc; }
    void setOsOffsetSeconds(int seconds) { offsetSeconds_ = seconds; }
    void advanceMs(std::int64_t deltaMs) {
        utc_ = plusMs(utc_, deltaMs);
        if (deltaMs > 0) monotonicMs_ += deltaMs;
    }
    std::int64_t monotonicMs() const override { return monotonicMs_; }

private:
    std::int64_t monotonicMs_ = 0;
    UtcMs utc_;
    int offsetSeconds_;
};

}  // namespace mithnah::common
