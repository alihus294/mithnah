// What the pairing screen needs from the phone remote (5A, remote/server: RemoteServer::openPairing/closePairing/pairing()/pairingUrl()/
// urls(), PairingView), as a small interface of our own: this module must not link the server (the server is another work order and the exe
// wires them in Phase 7). Phase 7 implements PairingBackend over the real RemoteServer and installs it with PairingHub::setBackend().
//
// Secrets: `pairingUrl` carries the one-time token in its fragment ("...#p=<token>"); it and `code` are never logged, never written to
// disk, never put in a toast or an error message (the log has no hook here at all).
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVector>

#include "common/result.h"

namespace mithnah::pairing {

struct PairingState {
    /// What the network offers the phone: Lan (a private address was found), Hotspot (the Windows mobile hotspot range), Offline (no private
    /// address: the screen explains the hotspot), Stopped (the server is not running: it could not bind a port, or remote control is off).
    enum class Network { Stopped, Offline, Lan, Hotspot };
    Network network = Network::Stopped;
    bool open = false;              ///< pairing secrets exist right now
    QString pairingUrl;             ///< "http://192.168.1.20:3100/#p=<token>" (the QR); empty when not open or no address
    QStringList addresses;          ///< "http://192.168.1.20:3100" for people who type the address
    QString code;                   ///< six ASCII digits (shown grouped, in Arabic-Indic digits)
    int attemptsLeft = 0;
    qint64 codeBlockedForMs = 0;    ///< > 0: the code is locked after too many wrong tries; it rotates by itself
    QString lastPairedDevice;       ///< the name of the phone paired most recently since the screen opened (empty: none yet)
    bool hotspotPossible = false;   ///< Offline only: Windows can really make a mobile hotspot here (hotspotCanWork)
};

/// One network adapter, as far as the mobile-hotspot question needs it.
struct Adapter {
    bool wifi = false;          ///< known to be a Wi-Fi adapter
    bool up = false;            ///< up and connected
    bool routableIpv4 = false;  ///< has an IPv4 address that is neither loopback nor link-local
};

/// Windows' mobile hotspot exists from Windows 10, needs a Wi-Fi adapter, and shares a connection the PC already has. Anything not known counts
/// as no: the screen then speaks of the network only.
bool hotspotCanWork(bool windows10OrLater, const QVector<Adapter>& adapters);

class PairingBackend : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual PairingState state() const = 0;
    /// Opens (or reopens) pairing with fresh secrets. Fails when the server is stopped or the random source fails.
    virtual common::Status open() = 0;
    virtual void close() = 0;
    /// Windows: ms-settings:network-mobilehotspot. Elsewhere: nothing.
    virtual void openHotspotSettings() = 0;
signals:
    void changed();
};

/// The default until Phase 7 installs the real one: a stopped server.
class NullPairingBackend final : public PairingBackend {
    Q_OBJECT
public:
    using PairingBackend::PairingBackend;
    PairingState state() const override { return PairingState(); }
    common::Status open() override { return common::Status::failure("pairing.server_stopped", "no phone remote is installed"); }
    void close() override {}
    void openHotspotSettings() override {}
};

/// What the integration found out about the Windows firewall for this program (the check runs in the integration, never here).
/// Blocked: the phone probably cannot reach the page even though the address is right; the screen then says what to do.
/// Missing (ruling 120/131): the install record does not say the rule exists, so the phone server is NOT running: the screen shows no code and
/// no QR, explains it, and offers one button. Pressing it (or Enter) emits PairingHub::firewallRuleRequested() and the status becomes Asking
/// (waiting for Windows' consent prompt). The integration then answers with setFirewallStatus(): Ok (rule made: start the server first, then
/// say Ok; the screen opens pairing by itself) or Missing again (the operator declined: back to the explanation).
enum class FirewallStatus { Unknown, Allowed, Ok = Allowed, Blocked, Missing, Asking };

class PairingHub : public QObject {
    Q_OBJECT
public:
    explicit PairingHub(QObject* parent = nullptr);
    PairingBackend* backend() const { return backend_ ? backend_.data() : &null_; }
    void setBackend(PairingBackend* backend);
    /// The firewall result (Unknown until the integration sets it; the screen shows its hint only for Blocked).
    void setFirewallStatus(FirewallStatus status);
    FirewallStatus firewallStatus() const { return firewall_; }
    /// What the button of the Missing screen calls: emits firewallRuleRequested() and moves Missing -> Asking (nothing from any other status).
    void requestFirewallRule();
signals:
    /// The operator pressed the button: 7-INT runs the elevated rule step and answers with setFirewallStatus() (never from the UI thread's
    /// event loop being blocked: the signal is only a request).
    void firewallRuleRequested();
    void backendChanged();
    void firewallChanged();

private:
    mutable NullPairingBackend null_;
    QPointer<PairingBackend> backend_;
    FirewallStatus firewall_ = FirewallStatus::Unknown;
};

}  // namespace mithnah::pairing
