// The settings module's one shared object: the backends and services the screens need (backends.h). registerFeature_settings() creates
// it as a child of the main window (objectName "settingsHub"); the Phase 7 wiring finds it with
//     window.findChild<mithnah::settings::SettingsHub*>()
// and installs the real update state, the time-proposal source and the connected-devices query. No global state.
#pragma once

#include <QObject>

#include <QPointer>

#include "settings/backends.h"

namespace mithnah::settings {

/// The name that removes a forgotten PIN, on a file or a folder in the root of a USB stick (rulings 76, 132, 634). The card shows it, the
/// integration looks for it.
inline constexpr char kPinResetName[] = "mithnah-reset-pin";

/// What the open forgotten-PIN card may say about the stick (UX-D10). The integration looks, on a worker, and only while the card is open.
enum class PinStick {
    None,     ///< no stick, or its question is on its way, on the screen or just coming: the card says what to do when no question shows
    NoName,   ///< a stick is in and the name is not in its root
    Found,    ///< the name is there and its question has been answered: it comes again when the stick is put in again
};

class SettingsHub : public QObject {
    Q_OBJECT
public:
    explicit SettingsHub(QObject* parent = nullptr);

    SettingsServices services;

    /// Never null: the null object until a real backend is installed. The hub does not own an installed backend (a destroyed one falls back to the null object).
    UpdateBackend* update() const { return update_ ? update_.data() : &nullUpdate_; }
    TimeProposalBackend* timeProposals() const { return time_ ? time_.data() : &nullTime_; }
    void setUpdateBackend(UpdateBackend* backend);
    void setTimeProposalBackend(TimeProposalBackend* backend);
    PinStick pinStick() const { return pinStick_; }
    void setPinStick(PinStick state);

signals:
    void updateBackendChanged();
    void timeProposalBackendChanged();
    void pinStickChanged();

private:
    mutable NullUpdateBackend nullUpdate_;
    mutable NullTimeProposalBackend nullTime_;
    QPointer<UpdateBackend> update_;
    QPointer<TimeProposalBackend> time_;
    PinStick pinStick_ = PinStick::None;
};

}  // namespace mithnah::settings
