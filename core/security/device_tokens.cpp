#include "security/device_tokens.h"

#include <QCryptographicHash>

#include "common/wall_text.h"
#include "security/pbkdf2.h"

namespace mithnah::security {

bool operator==(const DeviceInfo& a, const DeviceInfo& b) {
    return a.id == b.id && a.name == b.name && a.createdAtUtcMs == b.createdAtUtcMs && a.lastSeenUtcMs == b.lastSeenUtcMs;
}

QString encodeDeviceToken(const QByteArray& raw) {
    return QString::fromLatin1(raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

std::optional<QByteArray> decodeDeviceToken(const QString& token) {
    if (token.size() != kDeviceTokenChars) return std::nullopt;
    for (const QChar c : token) {
        const char16_t u = c.unicode();
        const bool ok = (u >= u'A' && u <= u'Z') || (u >= u'a' && u <= u'z') || (u >= u'0' && u <= u'9') || u == u'-' || u == u'_';
        if (!ok) return std::nullopt;
    }
    const QByteArray raw = QByteArray::fromBase64(token.toLatin1(), QByteArray::Base64UrlEncoding);
    if (raw.size() != kDeviceTokenBytes || encodeDeviceToken(raw) != token) return std::nullopt;
    return raw;
}

QByteArray deviceTokenHash(const QByteArray& raw) { return QCryptographicHash::hash(raw, QCryptographicHash::Sha256); }

bool isValidDeviceId(const QString& id) {
    if (id.size() != 18 || !id.startsWith(QStringLiteral("d_"))) return false;
    for (int i = 2; i < id.size(); ++i) {
        const char16_t u = id.at(i).unicode();
        if (!((u >= u'0' && u <= u'9') || (u >= u'a' && u <= u'f'))) return false;
    }
    return true;
}

bool isValidDeviceName(const QString& name) {
    if (!common::isWallText(name)) return false;
    return name.toUcs4().size() <= kDeviceNameMaxChars;
}

QVector<QString> pruneExpiredDevices(QVector<DeviceRecord>& devices, std::int64_t nowUtcMs) {
    QVector<QString> removed;
    QVector<DeviceRecord> kept;
    for (const DeviceRecord& d : devices) {
        if (nowUtcMs - d.lastSeenUtcMs >= kDeviceIdleExpiryMs) {
            removed.append(d.id);
        } else {
            kept.append(d);
        }
    }
    devices = kept;
    return removed;
}

std::optional<int> findDeviceByToken(const QVector<DeviceRecord>& devices, const QString& token) {
    const std::optional<QByteArray> raw = decodeDeviceToken(token);
    // A malformed token is still compared (against a hash no record has) so the time is the same as for a wrong token.
    const QByteArray probe = deviceTokenHash(raw ? *raw : QByteArray(kDeviceTokenBytes, '\0'));
    int found = -1;
    for (int i = 0; i < devices.size(); ++i) {
        const bool match = constantTimeEquals(devices.at(i).tokenSha256, probe);
        found = match ? i : found;  // no early exit
    }
    if (!raw || found < 0) return std::nullopt;
    return found;
}

DeviceInfo publicInfo(const DeviceRecord& record) {
    return DeviceInfo{record.id, record.name, record.createdAtUtcMs, record.lastSeenUtcMs};
}

}  // namespace mithnah::security
