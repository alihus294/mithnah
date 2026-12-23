#include "pairing/backend.h"

namespace mithnah::pairing {

bool hotspotCanWork(bool windows10OrLater, const QVector<Adapter>& adapters) {
    bool wifi = false, connection = false;
    for (const Adapter& a : adapters) {
        wifi = wifi || a.wifi;
        connection = connection || (a.up && a.routableIpv4);
    }
    return windows10OrLater && wifi && connection;
}

PairingHub::PairingHub(QObject* parent) : QObject(parent) { setObjectName(QStringLiteral("pairingHub")); }

void PairingHub::setFirewallStatus(FirewallStatus status) {
    if (firewall_ == status) return;
    firewall_ = status;
    emit firewallChanged();
}

void PairingHub::requestFirewallRule() {
    if (firewall_ != FirewallStatus::Missing) return;   // one request at a time, and only where the screen offers it
    setFirewallStatus(FirewallStatus::Asking);
    emit firewallRuleRequested();
}

void PairingHub::setBackend(PairingBackend* backend) {
    backend_ = backend;
    emit backendChanged();
}

}  // namespace mithnah::pairing
