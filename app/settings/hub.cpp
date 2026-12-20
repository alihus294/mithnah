#include "settings/hub.h"

#include <QPointer>

namespace mithnah::settings {

SettingsHub::SettingsHub(QObject* parent) : QObject(parent), update_(nullptr), time_(nullptr) {
    setObjectName(QStringLiteral("settingsHub"));
}

void SettingsHub::setUpdateBackend(UpdateBackend* backend) {
    update_ = backend;
    emit updateBackendChanged();
}

void SettingsHub::setTimeProposalBackend(TimeProposalBackend* backend) {
    time_ = backend;
    emit timeProposalBackendChanged();
}

void SettingsHub::setPinStick(PinStick state) {
    if (state == pinStick_) return;
    pinStick_ = state;
    emit pinStickChanged();
}

}  // namespace mithnah::settings
