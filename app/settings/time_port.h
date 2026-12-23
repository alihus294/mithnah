// What the time tab asks of the application's clock, and nothing more: one reading, and the two answers the operator can give at the wall.
// The tab takes EVERY time it shows from one read() of this port (core/time/README.md: it works nothing out itself), so the real TimeSource
// is wrapped here, and a test puts a fake in its place for what the real source does not give yet (TimeQuestion::ZoneChanged and
// TimeReading::wallBeforeChange).
#pragma once

#include "common/result.h"
#include "time/time_source.h"

namespace mithnah::settings {

class TimePort {
public:
    virtual ~TimePort() = default;
    virtual time::TimeReading read() = 0;
    /// «The time shown is right» (TimeSource::acknowledgeClock()).
    virtual common::Status acknowledgeClock() = 0;
    /// «Windows' time is right» (TimeSource::useWindowsTime()).
    virtual common::Status useWindowsTime() = 0;
    /// The operator is shown how to set Windows' clock (TimeSource::expectManualSet()). A port without a real clock has nothing to expect.
    virtual void expectManualSet() {}
};

/// The production port: the wall's one TimeSource.
class TimeSourcePort final : public TimePort {
public:
    explicit TimeSourcePort(time::TimeSource& source) : source_(&source) {}
    const time::TimeSource* source() const { return source_; }
    time::TimeReading read() override { return source_->read(); }
    common::Status acknowledgeClock() override { return source_->acknowledgeClock(); }
    common::Status useWindowsTime() override { return source_->useWindowsTime(); }
    void expectManualSet() override { source_->expectManualSet(); }

private:
    time::TimeSource* source_;
};

}  // namespace mithnah::settings
