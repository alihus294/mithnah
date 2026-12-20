// The pairing screen's secrets and their state machine (README 3.1, 3.2 and the global code trip of 3.4). One per wall app. Pure logic:
// monotonic milliseconds are passed in, randomness is injected, nothing is logged. The secrets live only here, in memory.
//
//   CLOSED: no secret exists, every attempt is refused.
//   OPEN:   a 256-bit QR token and a 6-digit code, 2 minutes each, with separate rotation: only code events rotate the code alone
//           (5 wrong tries, its expiry, the global trip); a successful pairing or the token's expiry rotates both.
//           A QR token that time alone replaced is still accepted for one more period (ruling 726; every limit is in README 3.2, "The previous QR token").
//   Closes by itself 10 minutes after it was opened or after the last successful pairing.
// The settings PIN plays no part here (phase 4-6 ruling 6): opening the screen is gated on the wall, never over the network.
#pragma once

#include <QString>

#include "remote/server/limiters.h"
#include "remote/server/limits.h"
#include "security/random_source.h"

namespace mithnah::remote {

/// What the wall's pairing screen shows.
struct PairingView {
    bool open = false;
    QString token;              ///< for the QR only: http://<ip>:<port>/#p=<token>. The current one; the previous one is never shown
    QString code;               ///< six ASCII digits; the screen renders them in its own digit script
    int attemptsLeft = 0;
    qint64 tokenExpiresInMs = 0;
    qint64 codeExpiresInMs = 0;
    qint64 codeBlockedForMs = 0;
};

class Pairing {
public:
    enum class CodeResult { Match, Wrong, Locked };

    Pairing(security::RandomSource& random, const RemoteLimits& limits);

    /// Opens (or reopens) the screen with fresh secrets. False when the random source fails: it stays closed.
    bool open(qint64 nowMs);
    void close();
    /// Expires and rotates what is due. True when the view changed. Every other call runs it first.
    bool tick(qint64 nowMs);
    /// Milliseconds until tick() has something to do; -1 when closed.
    qint64 nextTickInMs(qint64 nowMs) const;

    bool isOpen() const { return open_; }
    PairingView view(qint64 nowMs) const;

    /// Constant-time compare with the current token and with the previous one while it is accepted; which of them matched is not told. Changes nothing: a
    /// match must be followed by consume() once there is room for the phone.
    bool tokenMatches(const QString& token, qint64 nowMs) const;
    /// While the global trip is active the code must not be compared at all.
    qint64 codeBlockedForMs(qint64 nowMs) const { return qMax<qint64>(0, codeBlockedUntil_ - nowMs); }
    /// Constant-time compare. A wrong code uses up one try; the last one, or the global trip, rotates the code (Locked).
    CodeResult tryCode(const QString& code, qint64 nowMs);
    /// A phone was paired, with either token or the code: every secret is spent, the previous token included, both are replaced, and the screen's 10 minutes start again.
    void consume(qint64 nowMs);
    int attemptsLeft() const { return attemptsLeft_; }

private:
    bool rotateBoth(qint64 nowMs);
    bool rotateCode(qint64 nowMs);
    void dropPrevious();

    security::RandomSource& random_;
    RemoteLimits limits_;
    bool open_ = false;
    QString token_;
    QString previousToken_;          ///< set only by the timed rotation in tick(); empty: none
    qint64 previousAcceptedUntil_ = 0;  ///< two periods after that token was drawn, however late tick() ran
    QString code_;
    int attemptsLeft_ = 0;
    qint64 tokenExpiresAt_ = 0;
    qint64 codeExpiresAt_ = 0;
    qint64 screenClosesAt_ = 0;
    qint64 codeBlockedUntil_ = 0;
    EventWindow wrongCodes_;
};

}  // namespace mithnah::remote
