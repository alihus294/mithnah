// The settings module's one shared object: the backends and services the screens need (backends.h). registerFeature_settings() creates
// it as a child of the main window (objectName "settingsHub"); the Phase 7 wiring finds it with
//     window.findChild<mithnah::settings::SettingsHub*>()
// and installs the real update state, the time-proposal source and the connected-devices query. No global state.
#pragma once

#include <QObject>

#include <QPointer>

#include "settings/backends.h"

namespace mithnah::settings {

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

signals:
    void updateBackendChanged();
    void timeProposalBackendChanged();

private:
    mutable NullUpdateBackend nullUpdate_;
    mutable NullTimeProposalBackend nullTime_;
    QPointer<UpdateBackend> update_;
    QPointer<TimeProposalBackend> time_;
};

}  // namespace mithnah::settings
