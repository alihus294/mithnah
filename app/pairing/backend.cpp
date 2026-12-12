#include "pairing/backend.h"

namespace mithnah::pairing {

PairingHub::PairingHub(QObject* parent) : QObject(parent) { setObjectName(QStringLiteral("pairingHub")); }

void PairingHub::setFirewallStatus(FirewallStatus status) {
    if (firewall_ == status) return;
    firewall_ = status;
    emit firewallChanged();
}

void PairingHub::setBackend(PairingBackend* backend) {
    backend_ = backend;
    emit backendChanged();
}

}  // namespace mithnah::pairing
