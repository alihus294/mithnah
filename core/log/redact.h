// Redaction of secrets from text that is about to be written to a log or a diagnostics bundle (DIRECTOR-VERDICT: "no secret in
// config/export/logs"; remote/protocol/README.md 3.1: a token is never in a log line).
//
// What is removed (each match becomes a "[redacted...]" marker; everything else is kept byte for byte):
//   1. The value after "#p=" (the QR pair token travels in the URL fragment), up to the next delimiter, even when malformed.
//   2. The value of a sensitive KEY, in key=value, key: value and JSON "key":"value" / "key":1234 forms. Sensitive keys are those
//      whose name (case, "_" and "-" ignored) ends in pin, pincode, passcode, password, secret, token, salt, paircode, pairingcode,
//      apikey, authorization, bearer, or in pinhash / tokenhash / passwordhash / secrethash ("bytes", "port", "year" are not).
//      Also (phase 4-6 ruling 8) a key ending in hash / sha256 / digest whose value is base64 (standard or url-safe, 16+ chars):
//      secrets.json's "hash" and "tokenSha256" are standard base64, which rule 4 cannot see whole.
//      One wrapper around a quoted value is seen through: key=QByteArray("x"), "key":["x"].
//   3. A value after a bare word that names a code: "pin 1234", "PIN: 1234", "pair code 123456", "رمز 1234", "الرمز: 1234" (4-8
//      digits, Latin / Arabic-Indic / Persian digits).
//      Also (phase 7) a word ending in salt, hash, sha256, digest, token or secret, then blanks, quotes, brackets, "->" or a wrapper,
//      then 16 or more base64 characters that end in '=' or mix upper case, lower case and digits: `salt "x"`, `token hash x`.
//   4. Shapes of known secrets wherever they stand: 32 or more hex digits (SHA-256 token hashes, PBKDF2 hashes and salts, 256-bit
//      hex tokens) and base64url runs of 40 or more characters (43-char pair and device tokens) that mix at least two of upper case /
//      lower case / digits; and standard base64 of exactly 16 or 32 bytes with its padding (22 characters "==", 43 characters "=").
// Redaction is idempotent: redact(redact(x)) == redact(x).
#pragma once

#include <QByteArray>
#include <QString>

namespace mithnah::log {

QString redact(const QString& text);
/// UTF-8 in, UTF-8 out (invalid sequences are replaced by U+FFFD first, never passed through).
QByteArray redactUtf8(const QByteArray& text);

/// True when a key name (as it appears in a log line or a JSON file) is one whose value must never be written.
bool isSensitiveKey(const QString& key);

}  // namespace mithnah::log
