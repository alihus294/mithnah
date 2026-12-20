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

void Pairing::dropPrevious() {
    previousToken_.clear();
    previousAcceptedUntil_ = 0;
}

bool Pairing::open(qint64 nowMs) {
    dropPrevious();
    open_ = true;
    screenClosesAt_ = nowMs + limits_.pairScreenMs;
    return rotateBoth(nowMs);
}

void Pairing::close() {
    open_ = false;
    token_.clear();
    dropPrevious();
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
        // The only rotation that keeps the token it replaces (ruling 726). Set after the new secrets were drawn: when that fails, close() has ended everything.
        const QString replaced = token_;
        const qint64 until = tokenExpiresAt_ + limits_.pairSecretMs;
        dropPrevious();
        if (rotateBoth(nowMs) && nowMs < until) {
            previousToken_ = replaced;
            previousAcceptedUntil_ = until;
        }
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

bool Pairing::tokenMatches(const QString& token, qint64 nowMs) const {
    if (!open_ || token_.isEmpty()) return false;
    // Always two comparisons of the same length, both done before either result is looked at: the time taken tells neither which token matched nor whether a
    // previous one is kept. The previous one's end is asked here too, because a late timer would leave it in place.
    const bool previousAccepted = !previousToken_.isEmpty() && nowMs < previousAcceptedUntil_;
    const QByteArray given = token.toUtf8();
    const bool current = security::constantTimeEquals(given, token_.toUtf8());
    const bool previous = security::constantTimeEquals(given, (previousAccepted ? previousToken_ : token_).toUtf8());
    return (static_cast<int>(current) | static_cast<int>(previous)) != 0;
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
    dropPrevious();
    screenClosesAt_ = nowMs + limits_.pairScreenMs;
    rotateBoth(nowMs);
}

}  // namespace mithnah::remote
