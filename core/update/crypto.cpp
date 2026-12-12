#include "update/crypto.h"

#include <QCryptographicHash>

#include "update/update_errors.h"
#include "update_trusted_keys_config.h"

#include "monocypher-ed25519.h"

namespace mithnah::update {

TrustedKeys productionTrustedKeys() {
    TrustedKeys out;
    for (const char* hex : {MITHNAH_UPDATE_PUBKEY_A_HEX, MITHNAH_UPDATE_PUBKEY_B_HEX}) {
        const QByteArray h(hex);
        if (h.isEmpty()) continue;
        auto key = publicKeyFromHex(h);
        if (key.ok()) out.keys.push_back(key.value());
    }
    return out;
}

common::Result<PublicKey> publicKeyFromHex(const QByteArray& hex) {
    if (hex.size() != 64) return common::Error{errors::kBadSignature, "public key must be 64 hex characters"};
    for (const char c : hex) {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (!ok) return common::Error{errors::kBadSignature, "public key is not hex"};
    }
    const QByteArray raw = QByteArray::fromHex(hex);
    PublicKey key{};
    bool allZero = true;
    for (int i = 0; i < 32; ++i) {
        key[static_cast<size_t>(i)] = static_cast<std::uint8_t>(raw.at(i));
        if (raw.at(i) != 0) allZero = false;
    }
    if (allZero) return common::Error{errors::kBadSignature, "all-zero public key"};
    return key;
}

common::Result<int> verifySignature(const QByteArray& message, const QByteArray& signature, const TrustedKeys& trusted) {
    if (trusted.empty()) return common::Error{errors::kNoTrustedKey, "this build trusts no update key"};
    if (signature.size() != 64) return common::Error{errors::kBadSignature, "signature is not 64 bytes"};
    const auto* sig = reinterpret_cast<const std::uint8_t*>(signature.constData());
    const auto* msg = reinterpret_cast<const std::uint8_t*>(message.constData());
    for (size_t i = 0; i < trusted.keys.size(); ++i) {
        if (crypto_ed25519_check(sig, trusted.keys[i].data(), msg, static_cast<size_t>(message.size())) == 0) {
            return static_cast<int>(i);
        }
    }
    return common::Error{errors::kBadSignature, "signature does not verify with any trusted key"};
}

QByteArray sha512(const QByteArray& data) { return QCryptographicHash::hash(data, QCryptographicHash::Sha512); }

bool equalDigests(const QByteArray& a, const QByteArray& b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (int i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a.at(i) ^ b.at(i));
    return diff == 0;
}

}  // namespace mithnah::update
