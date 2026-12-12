// The pairing screen (a person at the wall opens it; README 1D / 3.1): behind the settings PIN when one is set (same gate object as the
// settings screen: fail closed, probe counts nothing), then it asks the backend to open pairing and shows
//   - the QR code of the pairing URL (token in the fragment), dark on white;
//   - the address to type and the six-digit code, grouped, in Arabic-Indic digits;
//   - when there is no local network: Windows mobile-hotspot guidance and a button to its settings page;
//   - when the server is stopped: a plain message.
// Nothing here runs a timer: the backend rotates the secrets and says so with changed(); the screen repaints and closes itself when the
// backend closed pairing (10 minutes). Closing the screen closes pairing (the secrets are forgotten at once).
#pragma once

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

    bool isLocked() const { return !open_; }
    const settings::GateStatus& gateStatus() const { return gateStatus_; }
    settings::PinEntryPanel* gatePanel() { return panel_; }
    void submitGatePin(const QString& pin);

    PairingState state() const { return hub_->backend()->state(); }
    const QString& error() const { return error_; }
    /// The QR of the current pairing URL (nullopt when there is none).
    const std::optional<QrCode>& qr();
    /// "٤٨٢ ٩٣٧": the code as shown.
    static QString groupedCode(const QString& asciiCode);
    /// Hotspot button / Enter.
    void openHotspotSettings();

    const shell::KeyMap* keyMap() const override { return open_ ? &keys_ : nullptr; }
    bool handleKey(QKeyEvent* event) override;
    bool onAction(const QString& action) override;
    QString exclusiveGroup() const override { return QStringLiteral("panel"); }
    void aboutToClose() override;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void resizeEvent(QResizeEvent*) override;

private:
    void applyGate(const settings::GateStatus& s);
    void openPairing();
    void onBackendChanged();
    void watchBackend();

    shell::FeatureHost& host_;
    PairingHub* hub_;
    settings::PinGate gate_;
    settings::PinEntryPanel* panel_;
    settings::GateStatus gateStatus_;
    bool open_ = false;
    bool opened_ = false;      ///< we asked the backend to open pairing and have not closed it
    bool sawOpen_ = false;     ///< the backend reported open at least once
    QString error_;
    QString qrUrl_;
    std::optional<QrCode> qr_;
    shell::KeyMap keys_;
    QMetaObject::Connection backendConn_;
};

}  // namespace mithnah::pairing
