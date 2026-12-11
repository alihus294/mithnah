// PBKDF2-HMAC-SHA256 (RFC 8018 section 5.2) built on QtCore's QMessageAuthenticationCode, plus the constant-time byte compare every
// secret comparison in this module uses. Pure functions, no state, no I/O.
#pragma once

#include <QByteArray>

namespace mithnah::security {

/// PBKDF2 with HMAC-SHA256 as the PRF. Returns `keyLength` bytes, or an empty array when `iterations` < 1 or `keyLength` < 1
/// (the caller bounds both; see kPinMaxIterations in pin.h). Checked against RFC 7914 section 11 and Python's hashlib.
QByteArray pbkdf2HmacSha256(const QByteArray& password, const QByteArray& salt, int iterations, int keyLength);

/// True when `a` and `b` are equal. Takes the same time for every pair of equal-length inputs, whatever bytes differ (no early
/// exit); a length difference returns false at once (lengths are public: 32-byte hashes everywhere). QByteArray::operator== is not
/// constant-time, so it is never used on secrets.
bool constantTimeEquals(const QByteArray& a, const QByteArray& b);

}  // namespace mithnah::security
