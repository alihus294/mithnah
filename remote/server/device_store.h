// What the phone server may do with the paired devices, and nothing else (ruling 143). The app implements it over the secrets store
// (app/integration/device_store_adapter.h); the server never sees that store, so no PIN, no attempt counter and no reset is reachable
// from here at compile time. tools/ci/hygiene.sh fails when anything under remote/ includes secrets_store.h or names a PIN operation.
#pragma once

#include <QObject>
#include <QSet>
#include <QString>
#include <QVector>

#include <cstdint>
#include <optional>

#include "common/result.h"
#include "security/device_tokens.h"

namespace mithnah::remote {

/// The error code of resumeDevice() for a token that matches no live device (the store's own code, passed through unchanged).
inline constexpr char kErrUnknownDeviceToken[] = "security.auth_failed";

/// A new pairing: the record's public info and the ONE copy of the token (sent in auth.paired, then dropped).
struct NewDevice {
    security::DeviceInfo info;
    QString token;
    std::optional<security::DeviceInfo> evicted;   ///< the device that had to go because the list was full
};

class DeviceStore : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    ~DeviceStore() override = default;

    virtual common::Result<NewDevice> addDevice(const QString& name, const QSet<QString>& inUse) = 0;
    virtual common::Result<std::optional<security::DeviceInfo>> evictionCandidate(const QSet<QString>& inUse) = 0;
    virtual common::Result<security::DeviceInfo> resumeDevice(const QString& token) = 0;
    virtual QVector<security::DeviceInfo> devices() = 0;
    virtual common::Status revokeDevice(const QString& deviceId) = 0;
    /// ms until the store reads a locked or unreadable file again (0: due, -1: nothing pending).
    virtual std::int64_t retryDueInMs() const = 0;

signals:
    void deviceRemoved(const QString& deviceId);
};

}  // namespace mithnah::remote
