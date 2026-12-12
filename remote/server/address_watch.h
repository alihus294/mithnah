// Which addresses the server listens on (README S10): loopback plus every private IPv4 address of an interface that is up. Public
// addresses, IPv6 and link-local (169.254/16) are never used.
#pragma once

#include <QHostAddress>
#include <QVector>

#include <functional>

namespace mithnah::remote {

/// 10/8, 172.16/12, 192.168/16.
bool isPrivateIpv4(const QHostAddress& address);

/// The private addresses of this PC now, best one for the QR first: 192.168/16, then 10/8, then 172.16/12 (mostly virtual switches);
/// within a range by address, so the order does not change from one poll to the next.
QVector<QHostAddress> localPrivateAddresses();
/// The ordering and filtering of localPrivateAddresses() on a given list.
QVector<QHostAddress> rankPrivateAddresses(QVector<QHostAddress> addresses);

/// Injected into the server; tests return what they like (non-private entries are dropped by the server).
using AddressProvider = std::function<QVector<QHostAddress>()>;

}  // namespace mithnah::remote
