// Ed25519 signature check (RFC 8032, SHA-512; vendored Monocypher's optional crypto_ed25519_check) and SHA-512 helpers.
// Trusted keys are always passed in: the library never trusts a key by itself. productionTrustedKeys() holds what the build was
// configured with (core/update/CMakeLists.txt); empty unless the owner's public key was given (ruling 14).
#pragma once

#include <QByteArray>

#include <array>
#include <cstdint>
#include <vector>

#include "common/result.h"

namespace mithnah::update {

using PublicKey = std::array<std::uint8_t, 32>;

/// At most two slots (current key + rotation key, DIRECTOR-VERDICT "Updates").
struct TrustedKeys {
    std::vector<PublicKey> keys;
    bool empty() const { return keys.empty(); }
};

/// Keys compiled in from MITHNAH_UPDATE_PUBKEY_A/_B; empty when none was configured (every package is then rejected).
TrustedKeys productionTrustedKeys();

/// 64 hex characters -> key. Refuses anything else and the all-zero key.
common::Result<PublicKey> publicKeyFromHex(const QByteArray& hex);

/// Ok with the index of the key that verified, errors::kNoTrustedKey when `trusted` is empty, errors::kBadSignature otherwise
/// (also when `signature` is not exactly 64 bytes).
common::Result<int> verifySignature(const QByteArray& message, const QByteArray& signature, const TrustedKeys& trusted);

/// Raw 64-byte SHA-512.
QByteArray sha512(const QByteArray& data);
/// Constant-time compare of two equally long byte strings (false on length mismatch).
bool equalDigests(const QByteArray& a, const QByteArray& b);

}  // namespace mithnah::update
