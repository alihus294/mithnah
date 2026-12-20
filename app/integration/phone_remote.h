// The phone remote inside the installed app (7-INT commit 2): owns the RemoteServer, gives it the wall's own objects and gives the screens
// their backends.
//   server -> app   AppState, SecretsStore, ConfigStore, the library index, the shared TimeSource; the rest through WallBridge (below)
//   app -> screens  pairing::PairingBackend (pairing screen), settings::TimeProposalBackend (time panel), connectedDevices (settings),
//                   place_confirm::ConfirmOverlay for coordinates a phone sent (phase 7 rulings 193, 200-202: «قرب: …» and today's five
//                   times, focus on «لا»; the server keeps the 60 s expiry and the per-device quiet period, this only shows and answers)
//
// What a phone can reach is remote/server's dispatch table and nothing else. This class adds no path: there is no function here that takes
// anything from a phone except through RemoteDeps, and RemoteDeps has the PIN store only because the paired devices live in the same file
// (the server calls its device functions; test_int_remote proves over a socket that no message changes the PIN, the exit code or a reset).
//
// start() runs after the first paint and after the library is loaded, on the main thread. No network: the server listens on this PC only, the
// pairing screen says so, and nothing else is shown or logged; it looks for an address again every 8 s. No free port: the same, with one
// line in the log.
// Must be gone before the stores are: RuntimeOptions::onShutdown.
#pragma once

#include <QObject>
#include <QPointer>

#include <functional>
#include <memory>

#include "integration/city_table.h"
#include "integration/device_store_adapter.h"
#include "integration/phone_dashboard.h"
#include "pairing/backend.h"
#include "place_confirm/confirm_overlay.h"
#include "remote/server/remote_server.h"
#include "settings/backends.h"
#include "shell/feature_host.h"
#include "wall/wall_controller.h"

namespace mithnah::integration {

class PhonePairing final : public pairing::PairingBackend {
    Q_OBJECT
public:
    explicit PhonePairing(remote::RemoteServer& server, QObject* parent);
    pairing::PairingState state() const override;
    common::Status open() override;
    void close() override;
    void openHotspotSettings() override;

private:
    QPointer<remote::RemoteServer> server_;
    QString lastPaired_;
};

class PhoneTime final : public settings::TimeProposalBackend {
    Q_OBJECT
public:
    PhoneTime(remote::RemoteServer& server, time::TimeSource& time, std::function<void()> onApplied, QObject* parent);
    std::optional<settings::TimeProposalInfo> current() const override;
    /// When it returns ok, the correction is on disk (time.json) and on the wall.
    common::Status confirm(std::uint64_t id) override;
    void decline(std::uint64_t id) override;

private:
    QPointer<remote::RemoteServer> server_;
    time::TimeSource& time_;
    std::function<void()> onApplied_;
};

class PhoneRemote final : public QObject, private remote::WallBridge {
    Q_OBJECT
public:
    struct Deps {
        shell::FeatureHost* host = nullptr;
        wall::WallController* controller = nullptr;
        const content::LibraryIndex* library = nullptr;
        time::TimeSource* time = nullptr;
        QString contentDir;
        /// True while an update is armed or the app is exiting (ruling 142); empty: never.
        std::function<bool()> restarting;
    };
    PhoneRemote(const Deps& deps, remote::RemoteOptions options, QObject* parent = nullptr);
    ~PhoneRemote() override;

    void start();
    /// Says goodbye to the phones and stops listening; the screens fall back to "stopped". Safe to call twice.
    void stop();

    remote::RemoteServer& server() { return *server_; }
    /// Ruling 142: an update is armed or the app is exiting (the server then refuses every change with reason "restarting").
    bool restarting() const override;
    const CityTable& cities() const { return cities_; }

private:
    QJsonObject dashboard() const override;
    std::optional<remote::HijriMonth> currentHijriMonth() const override;
    bool acceptsRemoteChanges() const override;
    /// False when the wall is already gone.
    bool inputs(DashboardInputs* in) const;
    void tellAboutEviction(const QString& deviceName);
    /// Opens, replaces or closes the confirmation of the location a phone sent, after the server's locationProposal().
    void showLocationProposal();

    Deps d_;
    QPointer<wall::WallController> controller_;
    CityTable cities_;
    DeviceStoreAdapter devices_;   // before server_: the server holds a reference
    std::unique_ptr<remote::RemoteServer> server_;
    PhonePairing* pairing_ = nullptr;
    PhoneTime* time_ = nullptr;
    QPointer<place_confirm::ConfirmOverlay> confirm_;
    quint64 confirmId_ = 0;   ///< the proposal on screen
};

/// The OS clock as the wall shows it: the shared time source with its confirmed correction, as a Clock for code that takes one.
class WallClock final : public common::Clock {
public:
    /// `source` may give null (no zone rules): the plain clock then.
    WallClock(const common::Clock& os, std::function<time::TimeSource*()> source) : os_(os), source_(std::move(source)) {}
    common::ClockReading read() const override;
    std::int64_t monotonicMs() const override { return os_.monotonicMs(); }

private:
    const common::Clock& os_;
    std::function<time::TimeSource*()> source_;
};

}  // namespace mithnah::integration
