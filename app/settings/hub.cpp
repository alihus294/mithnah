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

}  // namespace mithnah::settings
