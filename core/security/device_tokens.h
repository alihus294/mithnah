// Paired phones (DIRECTOR-VERDICT "Pairing"; remote/protocol/README.md section 2 and S5). A device token is 256 bits from the
// CSPRNG, sent to the phone once as 43 characters of unpadded base64url. secrets.json keeps only SHA-256 of the 32 DECODED token
// bytes (not of the text), a random device id ("d_" + 16 hex, never derived from the token), the name, and two instants.
//
// Limits (work order 3B): at most kMaxDevices records; a record unused for kDeviceIdleExpiryMs is removed (sliding expiry: every
// successful resume moves lastSeen forward). NOTE: remote/protocol/README.md still has the provisional [P] numbers 16 devices and
// 180 days; this module follows the work order and the director has been told about the difference.
//
// Pure logic over a QVector<DeviceRecord>; SecretsStore persists it.
#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

#include <cstdint>
#include <optional>

#include "common/result.h"
#include "security/random_source.h"

namespace mithnah::security {

inline constexpr int kMaxDevices = 8;
inline constexpr std::int64_t kDeviceIdleExpiryMs = 90LL * 24 * 60 * 60 * 1000;
/// lastSeen is written to disk only when it moved by at least this much (sliding expiry needs day precision, not a disk write on
/// every phone reconnect). The in-memory value is always exact.
inline constexpr std::int64_t kDeviceLastSeenPersistMs = 24LL * 60 * 60 * 1000;
inline constexpr int kDeviceTokenBytes = 32;
inline constexpr int kDeviceTokenChars = 43;
inline constexpr int kDeviceNameMaxChars = 40;  ///< code points, as $defs/DeviceName in the protocol schema

struct DeviceRecord {
    QString id;             ///< "d_" + 16 lower-case hex, random
    QString name;           ///< wall text, 1-40 code points
    QByteArray tokenSha256; ///< SHA-256 of the 32 raw token bytes
    std::int64_t createdAtUtcMs = 0;
    std::int64_t lastSeenUtcMs = 0;
};

/// What leaves the secrets store about a device: everything except the token hash.
struct DeviceInfo {
    QString id;
    QString name;
    std::int64_t createdAtUtcMs = 0;
    std::int64_t lastSeenUtcMs = 0;
};

bool operator==(const DeviceInfo& a, const DeviceInfo& b);

/// 43-char unpadded base64url of 32 bytes.
QString encodeDeviceToken(const QByteArray& raw);
/// Strict inverse of encodeDeviceToken: exactly 43 chars of [A-Za-z0-9_-] whose unused low bits are zero (one text per token).
std::optional<QByteArray> decodeDeviceToken(const QString& token);
/// SHA-256 of the 32 decoded token bytes.
QByteArray deviceTokenHash(const QByteArray& raw);

bool isValidDeviceId(const QString& id);
bool isValidDeviceName(const QString& name);

/// Removes records unused for kDeviceIdleExpiryMs; returns their ids. lastSeen in the future (clock rollback) is not expired.
QVector<QString> pruneExpiredDevices(QVector<DeviceRecord>& devices, std::int64_t nowUtcMs);

/// Index of the record whose hash equals SHA-256(decoded token), or nullopt. Compares against EVERY record with a constant-time
/// compare and no early exit, so the time does not reveal which record (or how much of a hash) matched.
std::optional<int> findDeviceByToken(const QVector<DeviceRecord>& devices, const QString& token);

DeviceInfo publicInfo(const DeviceRecord& record);

}  // namespace mithnah::security
