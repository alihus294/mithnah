// What the time tab asks of the application's clock, and nothing more: one reading, and the two answers the operator can give at the wall.
// The tab takes EVERY time it shows from one read() of this port (core/time/README.md: it works nothing out itself), so the real TimeSource
// is wrapped here, and a test puts a fake in its place for what the real source does not give yet (TimeQuestion::ZoneChanged and
// TimeReading::wallBeforeChange).
#pragma once

#include "common/result.h"
#include "time/time_source.h"

#include <cstdint>
#include <optional>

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
    /// The date and time typed at the wall (TimeSource::beginWallEntry() and the three after it). A port without a real clock takes none and saves none.
    virtual time::WallEntryAnswer beginWallEntry(const common::CivilDateTime&) { return time::WallEntryAnswer{time::WallRefusal::Invalid, time::WallEntry{}}; }
    virtual std::optional<time::WallEntry> wallEntry() { return std::nullopt; }
    virtual common::Status setTimeAtWall(std::uint64_t) { return common::Status::failure("time.no_pending_proposal", "this clock takes no typed time"); }
    virtual void cancelWallEntry() {}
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
    time::WallEntryAnswer beginWallEntry(const common::CivilDateTime& wall) override { return source_->beginWallEntry(wall); }
    std::optional<time::WallEntry> wallEntry() override { return source_->wallEntry(); }
    common::Status setTimeAtWall(std::uint64_t id) override { return source_->setTimeAtWall(id); }
    void cancelWallEntry() override { source_->cancelWallEntry(); }

private:
    time::TimeSource* source_;
};

}  // namespace mithnah::settings
