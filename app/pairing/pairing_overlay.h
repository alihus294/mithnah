// The pairing screen (a person at the wall opens it; README 1D / 3.1): behind the settings PIN when one is set (same gate object as the
// settings screen: fail closed, probe counts nothing), then it asks the backend to open pairing and shows
//   - the QR code of the pairing URL (token in the fragment), dark on white;
//   - the address to type and the six-digit code, grouped, in Arabic-Indic digits;
//   - when there is no local network: Windows mobile-hotspot guidance and a button to its settings page;
//   - when the server is stopped: a plain message;
//   - when the firewall rule is missing (ruling 120/131): no code, an explanation and one button that asks the integration to make the rule.
// Nothing here runs a timer: the backend rotates the secrets and says so with changed(); the screen repaints and closes itself when the
// backend closed pairing (10 minutes). Closing the screen closes pairing (the secrets are forgotten at once).
#pragma once

#include <QPointer>
#include <QString>

#include <optional>

#include "pairing/backend.h"
#include "pairing/qr_code.h"
#include "settings/pin_entry_panel.h"
#include "settings/pin_gate.h"
#include "shell/feature_host.h"
#include "shell/overlay.h"

namespace mithnah::pairing {

inline constexpr int kPairingLevel = 97;  ///< above the tracker (96), below inline modals (100)

class PairingOverlay : public shell::Overlay {
    Q_OBJECT
public:
    PairingOverlay(shell::FeatureHost& host, PairingHub* hub, QWidget* parent);
    /// The keys of the screen, for the help screen while it is closed.
    static const shell::KeyMap& helpKeys();
    ~PairingOverlay() override;

    bool isLocked() const { return !open_; }
    const settings::GateStatus& gateStatus() const { return gateStatus_; }
    settings::PinEntryPanel* gatePanel() { return panel_; }
    void submitGatePin(const QString& pin);

    PairingState state() const { return hub_->backend()->state(); }
    const QString& error() const { return error_; }
    /// Where the last painted line of the code screen ended (the y below it), and the lowest it may end: for the fit test.
    int textBottom() const { return textBottom_; }
    int textLimit() const;
    /// The QR of the current pairing URL (nullopt when there is none).
    const std::optional<QrCode>& qr();
    /// "٤٨٢ ٩٣٧": the code as shown.
    /// Hotspot button / Enter.
    void openHotspotSettings();
    /// The paragraphs of the no-network screen, top to bottom; the hotspot's two only where it can work.
    QStringList offlineParagraphs() const;
    /// The no-network screen with its hotspot button.
    bool hotspotOffered() const;
    /// The button of the "Windows does not allow the phones yet" screen / Enter: asks the integration for the firewall rule (PairingHub).
    void requestFirewallRule();
    /// True while the firewall status says the phone server cannot be running (Missing, or Asking = waiting for Windows' consent).
    bool firewallStopsServer() const;

    const shell::KeyMap* keyMap() const override { return open_ ? &keys_ : nullptr; }
    bool handleKey(QKeyEvent* event) override;
    bool onAction(const QString& action) override;
    QString exclusiveGroup() const override { return QStringLiteral("panel"); }
    /// The gate is probed and pairing opened here, never in the constructor: an overlay the manager refuses (or one that is destroyed before
    /// it is shown) must leave no pairing open behind it with nothing on screen.
    void aboutToOpen() override;
    void aboutToClose() override;
    /// Ruling 146: never idle-closed while Windows' consent prompt for the firewall rule is open (status Asking): that answer is on its way.
    bool idleCloseBlocked() const override { return hub_ && hub_->firewallStatus() == FirewallStatus::Asking; }

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void resizeEvent(QResizeEvent*) override;

private:
    void applyGate(const settings::GateStatus& s);
    void openPairing();
    void onBackendChanged();
    void watchBackend();
    /// Closes the backend we opened (once), whichever way the screen goes away.
    void closeBackend();

    shell::FeatureHost& host_;
    QPointer<PairingHub> hub_;  ///< the hub is a child of the window and may be gone before this screen is
    settings::PinGate gate_;
    settings::PinEntryPanel* panel_;
    settings::GateStatus gateStatus_;
    bool open_ = false;
    bool opened_ = false;      ///< we asked the backend to open pairing and have not closed it
    QPointer<PairingBackend> openedOn_;  ///< the backend that opened (the hub may swap it meanwhile)
    bool sawOpen_ = false;     ///< the backend reported open at least once
    QString error_;
    int textBottom_ = 0;
    QString qrUrl_;
    std::optional<QrCode> qr_;
    shell::KeyMap keys_;
    QMetaObject::Connection backendConn_;
};

}  // namespace mithnah::pairing
