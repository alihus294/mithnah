// Paired phones (DIRECTOR-VERDICT "Pairing"; remote/protocol/README.md section 2 and S5). A device token is 256 bits from the
// CSPRNG, sent to the phone once as 43 characters of unpadded base64url. secrets.json keeps only SHA-256 of the 32 DECODED token
// bytes (not of the text), a random device id ("d_" + 16 hex, never derived from the token), the name, and two instants.
//
// Limits (phase 7, decision 6; remote/protocol/README.md 3.2): at most kMaxDevices records and no expiry by time, because the clock of a
// wall with a dead CMOS battery jumps by years. Pairing one more evicts the least recently used device. "Recently used" is the ORDER of
// the records (least recent first), never a comparison of instants; createdAt and lastSeen are for showing only.
//
// Pure logic over a QVector<DeviceRecord>; SecretsStore persists it.
#pragma once

#include <QByteArray>
#include <QSet>
#include <QString>
#include <QVector>

#include <cstdint>
#include <optional>

#include "common/result.h"
#include "security/random_source.h"

namespace mithnah::security {

inline constexpr int kMaxDevices = 8;
/// lastSeen is written to disk only when it moved by at least this much (a day is precise enough for a list; no disk write on every
/// phone reconnect). The in-memory value is always exact.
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

/// Index of the record that has to go when one more device is paired: nullopt while there is room, else the least recently used (the
/// first) one that is not in `inUse` (ids with an open connection), or the first of all when every device is connected.
std::optional<int> deviceToEvict(const QVector<DeviceRecord>& devices, const QSet<QString>& inUse);

/// Index of the record whose hash equals SHA-256(decoded token), or nullopt. Compares against EVERY record with a constant-time
/// compare and no early exit, so the time does not reveal which record (or how much of a hash) matched.
std::optional<int> findDeviceByToken(const QVector<DeviceRecord>& devices, const QString& token);

DeviceInfo publicInfo(const DeviceRecord& record);

}  // namespace mithnah::security
