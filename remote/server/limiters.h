// Rate limiting (README 3.4, 7.2). Pure logic over a monotonic millisecond count the caller passes in: the wall clock can be corrected
// or jump, a limiter must not. Not related to core/security/rate_limit.h, which is the settings PIN's own persisted limiter (phase 4-6
// ruling 6: pairing has its own).
#pragma once

#include <QHash>
#include <QHostAddress>

#include <deque>

#include "remote/server/limits.h"

namespace mithnah::remote {

/// Token bucket. Starts full.
class TokenBucket {
public:
    TokenBucket(double ratePerSec, double burst) : rate_(ratePerSec), burst_(burst), tokens_(burst) {}
    bool take(qint64 nowMs);
    /// Whole seconds (at least 1) until a token is there again.
    int retryAfterSec() const;

private:
    double rate_;
    double burst_;
    double tokens_;
    qint64 lastMs_ = -1;
};

/// How many events happened within the last `windowMs`. Memory is bounded by `keep` events.
class EventWindow {
public:
    EventWindow(qint64 windowMs, int keep) : windowMs_(windowMs), keep_(keep) {}
    /// Records one event and returns the count including it (saturates at `keep`).
    int add(qint64 nowMs);

private:
    qint64 windowMs_;
    int keep_;
    std::deque<qint64> at_;
};

/// Pre-auth failures per source address: `ipFailures` of them within `ipWindowMs` start a back-off of 30 s that doubles with every
/// further failure up to 15 min. An address is forgotten (back-off reset) once a whole window has passed since its last failure and
/// the end of its last back-off. Failures during a back-off change nothing (nothing is evaluated then).
class IpLimiter {
public:
    explicit IpLimiter(const RemoteLimits& limits) : limits_(limits) {}

    /// Milliseconds the address is still refused for; 0 = not refused.
    qint64 blockedForMs(const QHostAddress& ip, qint64 nowMs) const;
    /// Counts a failure. Returns true when this one started (or restarted) a back-off.
    bool failure(const QHostAddress& ip, qint64 nowMs);
    void success(const QHostAddress& ip) { entries_.remove(ip); }
    void clear() { entries_.clear(); }
    int size() const { return entries_.size(); }

    /// A LAN is small; the cap only matters against a host that changes its address all the time. The stalest entry makes room.
    static constexpr int kMaxEntries = 1024;

private:
    struct Entry {
        std::deque<qint64> failures;
        qint64 blockedUntil = 0;
        qint64 nextBackoff = 0;
    };
    bool forgotten(const Entry& e, qint64 nowMs) const;
    void makeRoom(qint64 nowMs);

    RemoteLimits limits_;
    QHash<QHostAddress, Entry> entries_;
};

/// Seconds for `retryAfterSec`: rounded up, 1..3600.
int secondsCeil(qint64 ms);

}  // namespace mithnah::remote
