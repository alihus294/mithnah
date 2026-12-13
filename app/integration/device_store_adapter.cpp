#include "integration/device_store_adapter.h"


#include "security/pin.h"

namespace mithnah::integration {



DeviceStoreAdapter::DeviceStoreAdapter(security::SecretsStore& store, QObject* parent) : remote::DeviceStore(parent), store_(store) {
    connect(&store_, &security::SecretsStore::deviceRemoved, this, &remote::DeviceStore::deviceRemoved, Qt::DirectConnection);
}

common::Result<remote::NewDevice> DeviceStoreAdapter::addDevice(const QString& name, const QSet<QString>& inUse) {
    const common::Result<security::PairedDevice> r = store_.addDevice(name, inUse);
    if (!r.ok()) return r.error();
    return remote::NewDevice{r.value().info, r.value().token, r.value().evicted};
}

common::Result<std::optional<security::DeviceInfo>> DeviceStoreAdapter::evictionCandidate(const QSet<QString>& inUse) { return store_.evictionCandidate(inUse); }

common::Result<security::DeviceInfo> DeviceStoreAdapter::resumeDevice(const QString& token) { return store_.resumeDevice(token); }

QVector<security::DeviceInfo> DeviceStoreAdapter::devices() { return store_.devices(); }

common::Status DeviceStoreAdapter::revokeDevice(const QString& deviceId) { return store_.revokeDevice(deviceId); }

std::int64_t DeviceStoreAdapter::retryDueInMs() const { return store_.retryDueInMs(); }

}  // namespace mithnah::integration
