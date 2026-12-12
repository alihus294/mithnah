#include "remote/server/limiters.h"

#include <algorithm>
#include <cmath>

namespace mithnah::remote {

int secondsCeil(qint64 ms) { return static_cast<int>(qBound<qint64>(1, (ms + 999) / 1000, 3600)); }

bool TokenBucket::take(qint64 nowMs) {
    if (lastMs_ >= 0 && nowMs > lastMs_) tokens_ = std::min(burst_, tokens_ + static_cast<double>(nowMs - lastMs_) * rate_ / 1000.0);
    if (nowMs > lastMs_) lastMs_ = nowMs;
    // The small allowance absorbs rounding: 10 refills of 0.1 must make one whole token.
    if (tokens_ < 1.0 - 1e-9) return false;
    tokens_ = std::max(0.0, tokens_ - 1.0);
    return true;
}

int TokenBucket::retryAfterSec() const { return std::max(1, static_cast<int>(std::ceil((1.0 - tokens_) / rate_ - 1e-9))); }

int EventWindow::add(qint64 nowMs) {
    while (!at_.empty() && nowMs - at_.front() >= windowMs_) at_.pop_front();
    at_.push_back(nowMs);
    while (static_cast<int>(at_.size()) > keep_) at_.pop_front();
    return static_cast<int>(at_.size());
}

bool IpLimiter::forgotten(const Entry& e, qint64 nowMs) const {
    const qint64 last = std::max(e.blockedUntil, e.failures.empty() ? qint64(0) : e.failures.back());
    return nowMs - last >= limits_.ipWindowMs;
}

qint64 IpLimiter::blockedForMs(const QHostAddress& ip, qint64 nowMs) const {
    const auto it = entries_.constFind(ip);
    return it == entries_.constEnd() ? 0 : std::max<qint64>(0, it->blockedUntil - nowMs);
}

void IpLimiter::makeRoom(qint64 nowMs) {
    if (entries_.size() < kMaxEntries) return;
    for (auto it = entries_.begin(); it != entries_.end();) it = forgotten(it.value(), nowMs) ? entries_.erase(it) : std::next(it);
    while (entries_.size() >= kMaxEntries) {
        auto stalest = entries_.begin();
        const auto age = [](const Entry& e) { return std::max(e.blockedUntil, e.failures.empty() ? qint64(0) : e.failures.back()); };
        for (auto it = entries_.begin(); it != entries_.end(); ++it) {
            if (age(it.value()) < age(stalest.value())) stalest = it;
        }
        entries_.erase(stalest);
    }
}

bool IpLimiter::failure(const QHostAddress& ip, qint64 nowMs) {
    if (blockedForMs(ip, nowMs) > 0) return false;
    if (!entries_.contains(ip)) makeRoom(nowMs);
    Entry& e = entries_[ip];
    if (forgotten(e, nowMs)) e = Entry();
    e.failures.push_back(nowMs);
    while (static_cast<int>(e.failures.size()) > limits_.ipFailures) e.failures.pop_front();
    const bool repeat = e.nextBackoff > 0;  // it already had a back-off and is failing again
    const bool full = static_cast<int>(e.failures.size()) >= limits_.ipFailures && nowMs - e.failures.front() < limits_.ipWindowMs;
    if (!repeat && !full) return false;
    const qint64 backoff = repeat ? e.nextBackoff : limits_.ipBackoffFirstMs;
    e.blockedUntil = nowMs + backoff;
    e.nextBackoff = std::min(limits_.ipBackoffMaxMs, backoff * 2);
    return true;
}

}  // namespace mithnah::remote
