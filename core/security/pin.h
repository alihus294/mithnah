// The settings PIN (DIRECTOR-VERDICT "Settings PIN"): 4-8 ASCII digits, stored only as PBKDF2-HMAC-SHA256(pin, 16-byte random salt)
// with the iteration count stored next to it, so the count can be raised later without invalidating old hashes. The persistence,
// the attempt limiter and the "change/clear need the current PIN" rule live in SecretsStore (secrets_store.h); this file is pure.
#pragma once

#include <QByteArray>
#include <QString>

#include "common/result.h"
#include "security/random_source.h"

namespace mithnah::security {

inline constexpr int kPinMinDigits = 4;
inline constexpr int kPinMaxDigits = 8;
/// Iterations for a newly set PIN (work order 3B). Raising it later is safe: each stored hash carries its own count.
inline constexpr int kPinIterations = 120000;
/// Bounds a stored count must lie in. The upper bound keeps a tampered secrets.json from hanging the main thread (verification
/// is synchronous); about 17x the default.
inline constexpr int kPinMinIterations = 1;
inline constexpr int kPinMaxIterations = 2000000;
inline constexpr int kPinSaltBytes = 16;
inline constexpr int kPinHashBytes = 32;

struct PinHash {
    int iterations = 0;
    QByteArray salt;  ///< kPinSaltBytes random bytes
    QByteArray hash;  ///< kPinHashBytes = PBKDF2-HMAC-SHA256(UTF-8 digits, salt, iterations, 32)
};

/// 4-8 characters, each ASCII '0'-'9'. Arabic-Indic and other Unicode digits are refused (QChar::isDigit would accept them): the
/// wall keypad (Phase 4) sends ASCII digits, so one PIN has exactly one byte form.
bool isValidPinFormat(const QString& pin);

/// A fresh hash with a new random salt. Error kErrPinFormat for a bad PIN, kErrInternal for an iteration count out of bounds.
common::Result<PinHash> makePinHash(const QString& pin, RandomSource& random, int iterations = kPinIterations);
/// The same with a given salt (kPinSaltBytes, else kErrInternal). Touches nothing but its arguments: the worker half of a PIN change
/// (SecretsStore::beginSetPin, phase 7 ruling 108) runs it on copies.
common::Result<PinHash> makePinHash(const QString& pin, const QByteArray& salt, int iterations);

/// True only when `pin` has a valid format and its PBKDF2 equals `stored.hash` (constant-time compare). A malformed stored
/// record (bounds above) is never a match: fail closed. Touches nothing but its arguments: a worker thread may run it on copies
/// (SecretsStore::beginPinCheck).
bool pinMatches(const QString& pin, const PinHash& stored);

/// True when every field of a stored record is inside the bounds above.
bool isWellFormed(const PinHash& stored);

// --- error codes of this module (stable "area.reason" strings; 3D's catalogue covers them) -----------------------------------
inline constexpr const char kErrPinFormat[] = "security.pin_format";        ///< the new PIN is not 4-8 ASCII digits
inline constexpr const char kErrPinWrong[] = "security.pin_wrong";          ///< wrong PIN (one failed attempt was counted)
inline constexpr const char kErrPinLocked[] = "security.pin_locked";        ///< too many wrong PINs; retry after the wait
inline constexpr const char kErrPinCheckStale[] = "security.pin_check_stale";  ///< the PIN state changed during the check: enter it again
inline constexpr const char kErrPinCheckBusy[] = "security.pin_check_busy";    ///< another PIN check is still running
inline constexpr const char kErrPinNotSet[] = "security.pin_not_set";       ///< clearing a PIN that is not set
inline constexpr const char kErrUnavailable[] = "security.unavailable";     ///< secrets.json unreadable/corrupt: denied (fail closed)
inline constexpr const char kErrReadOnly[] = "security.read_only";          ///< secrets.json written by a newer version: denied
inline constexpr const char kErrStorage[] = "security.storage";             ///< the change could not be saved; nothing changed
inline constexpr const char kErrInternal[] = "security.internal";           ///< programming error (bad parameter)
inline constexpr const char kErrDeviceLimit[] = "security.device_limit";    ///< no longer returned (phase 7: the oldest is evicted); 7010 stays taken
inline constexpr const char kErrDeviceName[] = "security.device_name";      ///< device name is not valid wall text of 1-40 chars
inline constexpr const char kErrDeviceUnknown[] = "security.device_unknown";  ///< no device with that id
inline constexpr const char kErrAuthFailed[] = "security.auth_failed";      ///< token matches no live device (or is malformed)

}  // namespace mithnah::security
