#include "remote/server/pairing.h"

#include "security/device_tokens.h"
#include "security/pbkdf2.h"

namespace mithnah::remote {

namespace {

/// Six digits, uniform: 32-bit draws at or above the largest multiple of 10^6 are drawn again.
QString drawCode(security::RandomSource& random) {
    constexpr quint32 kRange = 1000000;
    constexpr quint32 kLimit = (0xFFFFFFFFu / kRange) * kRange;
    for (int tries = 0; tries < 64; ++tries) {
        const QByteArray b = random.bytes(4);
        if (b.size() != 4) return QString();
        quint32 v = 0;
        for (const char c : b) v = (v << 8) | static_cast<unsigned char>(c);
        if (v < kLimit) return QStringLiteral("%1").arg(v % kRange, 6, 10, QLatin1Char('0'));
    }
    return QString();
}

}  // namespace

Pairing::Pairing(security::RandomSource& random, const RemoteLimits& limits)
    : random_(random), limits_(limits), wrongCodes_(limits.codeTripWindowMs, limits.codeTripFailures + 1) {}

bool Pairing::rotateCode(qint64 nowMs) {
    code_ = drawCode(random_);
    attemptsLeft_ = limits_.pairCodeAttempts;
    codeExpiresAt_ = nowMs + limits_.pairSecretMs;
    if (code_.isEmpty()) close();
    return open_;
}

bool Pairing::rotateBoth(qint64 nowMs) {
    const QByteArray raw = random_.bytes(security::kDeviceTokenBytes);
    if (raw.size() != security::kDeviceTokenBytes) {
        close();
        return false;
    }
    token_ = security::encodeDeviceToken(raw);  // the same text form as a device token: 43 characters of base64url
    tokenExpiresAt_ = nowMs + limits_.pairSecretMs;
    return rotateCode(nowMs);
}

bool Pairing::open(qint64 nowMs) {
    open_ = true;
    screenClosesAt_ = nowMs + limits_.pairScreenMs;
    return rotateBoth(nowMs);
}

void Pairing::close() {
    open_ = false;
    token_.clear();
    code_.clear();
    attemptsLeft_ = 0;
}

bool Pairing::tick(qint64 nowMs) {
    if (!open_) return false;
    if (nowMs >= screenClosesAt_) {
        close();
        return true;
    }
    if (nowMs >= tokenExpiresAt_) {
        rotateBoth(nowMs);
        return true;
    }
    if (nowMs >= codeExpiresAt_) {
        rotateCode(nowMs);
        return true;
    }
    return false;
}

qint64 Pairing::nextTickInMs(qint64 nowMs) const {
    if (!open_) return -1;
    return qMax<qint64>(0, qMin(screenClosesAt_, qMin(tokenExpiresAt_, codeExpiresAt_)) - nowMs);
}

PairingView Pairing::view(qint64 nowMs) const {
    PairingView v;
    v.open = open_;
    if (!open_) return v;
    v.token = token_;
    v.code = code_;
    v.attemptsLeft = attemptsLeft_;
    v.tokenExpiresInMs = qMax<qint64>(0, tokenExpiresAt_ - nowMs);
    v.codeExpiresInMs = qMax<qint64>(0, codeExpiresAt_ - nowMs);
    v.codeBlockedForMs = codeBlockedForMs(nowMs);
    return v;
}

bool Pairing::tokenMatches(const QString& token) const {
    return open_ && !token_.isEmpty() && security::constantTimeEquals(token.toUtf8(), token_.toUtf8());
}

Pairing::CodeResult Pairing::tryCode(const QString& code, qint64 nowMs) {
    if (open_ && !code_.isEmpty() && security::constantTimeEquals(code.toUtf8(), code_.toUtf8())) return CodeResult::Match;
    --attemptsLeft_;
    const bool tripped = wrongCodes_.add(nowMs) > limits_.codeTripFailures;
    if (tripped) codeBlockedUntil_ = nowMs + limits_.codeTripBlockMs;
    if (!tripped && attemptsLeft_ > 0) return CodeResult::Wrong;
    rotateCode(nowMs);
    return CodeResult::Locked;
}

void Pairing::consume(qint64 nowMs) {
    if (!open_) return;
    screenClosesAt_ = nowMs + limits_.pairScreenMs;
    rotateBoth(nowMs);
}

}  // namespace mithnah::remote
