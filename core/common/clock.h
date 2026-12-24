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
    /// Milliseconds since Windows started, counting the time the PC slept or hibernated (GetTickCount64; CLOCK_BOOTTIME on Linux). Evidence that a
    /// sleep happened between two readings, when it ran ahead of monotonicMs(), never a time to anchor to (M-J plan 2.2). Taken from UTC it is also
    /// evidence that the OS clock was set between two runs of the app: it raises a question and decides no time (TimeSource::setWhileClosed()). The
    /// default is monotonicMs(): a clock that tests move and that does not say otherwise never slept.
    virtual std::int64_t sinceBootMs() const { return monotonicMs(); }
    /// Whether two readings of this clock may be compared to find a set clock (M-J plan 2.2). False for a clock that is not real time: the
    /// acceptance build's accelerated clock, whose UTC runs faster than monotonicMs() by design. Only the new judgement of a set clock asks it;
    /// what ruling 613 does when Windows is set is unchanged.
    virtual bool judgesJumps() const { return true; }

    UtcMs nowUtc() const { return read().utc; }
    CivilDateTime osWallFields() const { return read().wall; }
    int osOffsetSeconds() const { return read().osOffsetSeconds; }
};

/// The real OS clock. Stateless; the returned reference is valid for the whole process.
const Clock& systemClock();

/// A clock tests drive by hand. The wall fields are always utc + offset (set an offset the zone rules disagree with to test the
/// "Windows offset disagrees with the bundled rules" path; set an old utc to test the dead-CMOS path). advanceMs() is time passing: all three
/// clocks move. setUtc() is somebody setting the PC's clock: the monotonic one does not notice. It never goes back. sleepMs() is the PC asleep:
/// UTC moves, and the monotonic and since-boot clocks only when told (nobody has measured what each does in every sleep on every PC).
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
        if (deltaMs > 0) {
            monotonicMs_ += deltaMs;
            sinceBootMs_ += deltaMs;
        }
    }
    /// The PC sleeps `ms` (> 0): its UTC goes on; the monotonic clock and the clock since boot go on only if `monotonicCounts` / `bootCounts`.
    void sleepMs(std::int64_t ms, bool monotonicCounts, bool bootCounts) {
        if (ms <= 0) return;
        utc_ = plusMs(utc_, ms);
        if (monotonicCounts) monotonicMs_ += ms;
        if (bootCounts) sinceBootMs_ += ms;
    }
    /// A clock that is not real time (the acceptance build's accelerated one, or a test about the app and not about a set clock).
    void setJudgesJumps(bool judges) { judgesJumps_ = judges; }
    std::int64_t monotonicMs() const override { return monotonicMs_; }
    std::int64_t sinceBootMs() const override { return sinceBootMs_; }
    bool judgesJumps() const override { return judgesJumps_; }

private:
    std::int64_t monotonicMs_ = 0;
    std::int64_t sinceBootMs_ = 0;
    bool judgesJumps_ = true;
    UtcMs utc_;
    int offsetSeconds_;
};

}  // namespace mithnah::common
