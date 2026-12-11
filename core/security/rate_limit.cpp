#include "security/rate_limit.h"

#include <algorithm>

namespace mithnah::security {

bool normalizeAttempts(AttemptLog& log, std::int64_t nowUtcMs) {
    const QVector<std::int64_t> before = log.failuresUtcMs;
    QVector<std::int64_t> kept;
    for (std::int64_t t : log.failuresUtcMs) {
        const std::int64_t at = std::min(t, nowUtcMs);  // rollback guard (file comment)
        if (nowUtcMs - at < kPinFailureWindowMs) kept.append(at);
    }
    std::sort(kept.begin(), kept.end());
    while (kept.size() > kPinMaxFailures) kept.removeFirst();
    log.failuresUtcMs = kept;
    return log.failuresUtcMs != before;
}

std::int64_t lockedForMs(const AttemptLog& log, std::int64_t nowUtcMs) {
    if (log.failuresUtcMs.size() < kPinMaxFailures) return 0;
    const std::int64_t oldest = log.failuresUtcMs.at(log.failuresUtcMs.size() - kPinMaxFailures);
    const std::int64_t until = oldest + kPinFailureWindowMs;
    return until > nowUtcMs ? until - nowUtcMs : 0;
}

int attemptsLeft(const AttemptLog& log) { return std::max(0, kPinMaxFailures - static_cast<int>(log.failuresUtcMs.size())); }

void recordFailure(AttemptLog& log, std::int64_t nowUtcMs) {
    normalizeAttempts(log, nowUtcMs);
    log.failuresUtcMs.append(nowUtcMs);
    while (log.failuresUtcMs.size() > kPinMaxFailures) log.failuresUtcMs.removeFirst();
}

}  // namespace mithnah::security
