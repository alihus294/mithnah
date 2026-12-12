#include "remote/server/address_watch.h"

#include <QNetworkInterface>

#include <algorithm>

namespace mithnah::remote {

namespace {

/// 0, 1, 2 for the three private ranges, -1 otherwise.
int rangeOf(const QHostAddress& a) {
    if (a.protocol() != QAbstractSocket::IPv4Protocol) return -1;
    const quint32 v = a.toIPv4Address();
    if ((v >> 16) == 0xC0A8) return 0;
    if ((v >> 24) == 10) return 1;
    if ((v >> 20) == 0xAC1) return 2;
    return -1;
}

}  // namespace

bool isPrivateIpv4(const QHostAddress& address) { return rangeOf(address) >= 0; }

QVector<QHostAddress> rankPrivateAddresses(QVector<QHostAddress> addresses) {
    addresses.erase(std::remove_if(addresses.begin(), addresses.end(), [](const QHostAddress& a) { return !isPrivateIpv4(a); }), addresses.end());
    std::sort(addresses.begin(), addresses.end(), [](const QHostAddress& a, const QHostAddress& b) {
        const int ra = rangeOf(a), rb = rangeOf(b);
        return ra != rb ? ra < rb : a.toIPv4Address() < b.toIPv4Address();
    });
    addresses.erase(std::unique(addresses.begin(), addresses.end()), addresses.end());
    return addresses;
}

QVector<QHostAddress> localPrivateAddresses() {
    QVector<QHostAddress> found;
    const QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface& i : interfaces) {
        const QNetworkInterface::InterfaceFlags flags = i.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp) || !flags.testFlag(QNetworkInterface::IsRunning) || flags.testFlag(QNetworkInterface::IsLoopBack)) continue;
        const QList<QNetworkAddressEntry> entries = i.addressEntries();
        for (const QNetworkAddressEntry& e : entries) found.append(e.ip());
    }
    return rankPrivateAddresses(found);
}

}  // namespace mithnah::remote
