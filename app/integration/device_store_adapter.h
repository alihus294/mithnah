// The phone server's view of the secrets store (ruling 143): only the paired devices. remote/ sees remote::DeviceStore and never
// security::SecretsStore, so the PIN, its attempt counter and the reset cannot be reached from the server even by mistake.
#pragma once

#include "remote/server/device_store.h"
#include "security/secrets_store.h"

namespace mithnah::integration {

class DeviceStoreAdapter final : public remote::DeviceStore {
    Q_OBJECT
public:
    explicit DeviceStoreAdapter(security::SecretsStore& store, QObject* parent = nullptr);

    common::Result<remote::NewDevice> addDevice(const QString& name, const QSet<QString>& inUse) override;
    common::Result<std::optional<security::DeviceInfo>> evictionCandidate(const QSet<QString>& inUse) override;
    common::Result<security::DeviceInfo> resumeDevice(const QString& token) override;
    QVector<security::DeviceInfo> devices() override;
    common::Status revokeDevice(const QString& deviceId) override;
    std::int64_t retryDueInMs() const override;

private:
    security::SecretsStore& store_;
};

}  // namespace mithnah::integration
