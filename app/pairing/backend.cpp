#include "pairing/backend.h"

namespace mithnah::pairing {

PairingHub::PairingHub(QObject* parent) : QObject(parent) { setObjectName(QStringLiteral("pairingHub")); }

void PairingHub::setBackend(PairingBackend* backend) {
    backend_ = backend;
    emit backendChanged();
}

}  // namespace mithnah::pairing
