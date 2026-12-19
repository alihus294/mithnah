// The testhost's stand-in for the wall app: every core object the server works on, real (AppState, ConfigStore, SecretsStore, TimeSource,
// LibraryIndex), over a data folder, plus a fake dashboard (fixed prayer times) and a clock the tests can move. Test code: never shipped.
#pragma once

#include <QElapsedTimer>
#include <QString>

#include <memory>
#include <optional>

#include "appstate/app_state.h"
#include "common/clock.h"
#include "config/config_store.h"
#include "content/library_index.h"
#include "content/pack_reader.h"
#include "remote/server/remote_server.h"
#include "integration/device_store_adapter.h"   // the testhost plays the app, which owns the secrets store
#include "storage/atomic_file.h"
#include "tests/unit/slideshow/fake_paginator.h"
#include "time/time_source.h"
#include "time/zone.h"

namespace mithnah::testhost {

/// The real clock plus what clock.advance added; the OS offset is the mosque zone's, so TZ of the machine does not matter.
class ShiftedClock final : public common::Clock {
public:
    explicit ShiftedClock(const time::Zone& zone) : zone_(zone) {}
    common::ClockReading read() const override;
    void advance(qint64 ms) { shiftMs_ += ms; }

private:
    const time::Zone& zone_;
    qint64 shiftMs_ = 0;
};

struct WallOptions {
    QString dataDir;
    QString packPath;        ///< empty: a small built-in library
    QString contentDir;
    remote::RemoteOptions remote;
    storage::FileOps* fileOps = nullptr;  ///< what the stores write through; null: the real one (a test can put a lock in between)
    const remote::CityDirectory* cities = nullptr;  ///< what the server searches; null: the real cities.json, always ready. Must outlive the wall.
};

class FakeWall final : public remote::WallBridge {
public:
    static std::unique_ptr<FakeWall> create(const WallOptions& options, QString& error);
    ~FakeWall() override;

    QJsonObject dashboard() const override;
    std::optional<remote::HijriMonth> currentHijriMonth() const override;
    bool acceptsRemoteChanges() const override { return accepting_; }
    bool restarting() const override { return restarting_; }
    void setRestarting(bool on) { restarting_ = on; }

    void setAccepting(bool on) { accepting_ = on; }
    void setClockWarning(const QString& w) { clockWarning_ = w; }
    /// Moves the wall clock and the monotonic clock together and runs what became due.
    void advance(qint64 ms);

    remote::RemoteServer& server() { return *server_; }
    appstate::AppState& state() { return *state_; }
    security::SecretsStore& secrets() { return *secrets_; }
    config::ConfigStore& config() { return *config_; }
    content::LibraryIndex& library() { return library_; }
    time::TimeSource& timeSource() { return *time_; }
    time::MemoryTimeStore& timeStore() { return timeStore_; }   ///< a test puts the wall's time in Doubt through it (last seen in the future)

private:
    explicit FakeWall(time::Zone zone) : zone_(std::move(zone)), clock_(zone_) {}

    time::Zone zone_;
    ShiftedClock clock_;
    QElapsedTimer steady_;
    qint64 steadyShiftMs_ = 0;
    bool accepting_ = true;
    bool restarting_ = false;
    QString clockWarning_ = QStringLiteral("none");
    time::MemoryTimeStore timeStore_;
    slideshowtest::LinePaginator paginator_{2};
    std::optional<content::PackReader> pack_;
    content::LibraryIndex library_;
    const remote::CityDirectory* cities_ = nullptr;
    std::unique_ptr<storage::DurableFiles> files_;
    std::unique_ptr<config::ConfigStore> config_;
    std::unique_ptr<security::SecretsStore> secrets_;
    std::unique_ptr<integration::DeviceStoreAdapter> devices_;   // the app's own adapter (ruling 143): the server sees only this
    std::unique_ptr<time::TimeSource> time_;
    std::unique_ptr<appstate::AppState> state_;
    std::unique_ptr<remote::RemoteServer> server_;
};

}  // namespace mithnah::testhost
