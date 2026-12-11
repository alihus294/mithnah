// The attempt limiter: 5 failures per 15 minutes, sliding; clock rollback never shortens a lockout and never stretches it beyond
// a full window from the moment the rollback is seen.
#include <QtTest>

#include "security/rate_limit.h"

using namespace mithnah::security;

namespace {
constexpr std::int64_t kMin = 60 * 1000;
constexpr std::int64_t kT0 = 1767225600000LL;  // 2026-01-01T00:00Z
}  // namespace

class TestSecurityRateLimit : public QObject {
    Q_OBJECT
private slots:
    void fiveFailuresLock() {
        AttemptLog log;
        for (int i = 0; i < 4; ++i) {
            recordFailure(log, kT0 + i * kMin);
            QCOMPARE(lockedForMs(log, kT0 + i * kMin), std::int64_t(0));
            QCOMPARE(attemptsLeft(log), 4 - i);
        }
        recordFailure(log, kT0 + 4 * kMin);
        QCOMPARE(attemptsLeft(log), 0);
        // Locked until the FIRST failure leaves the window: t0 + 15 min.
        QCOMPARE(lockedForMs(log, kT0 + 4 * kMin), 11 * kMin);
        std::int64_t now = kT0 + 15 * kMin - 1;
        normalizeAttempts(log, now);
        QCOMPARE(lockedForMs(log, now), std::int64_t(1));
        now = kT0 + 15 * kMin;
        normalizeAttempts(log, now);
        QCOMPARE(lockedForMs(log, now), std::int64_t(0));
        QCOMPARE(attemptsLeft(log), 1);
    }

    void oldFailuresExpire() {
        AttemptLog log;
        recordFailure(log, kT0);
        recordFailure(log, kT0 + kMin);
        normalizeAttempts(log, kT0 + 15 * kMin);  // the first is exactly 15 min old: out; the second 14 min: in
        QCOMPARE(log.failuresUtcMs.size(), 1);
        normalizeAttempts(log, kT0 + 16 * kMin);
        QVERIFY(log.failuresUtcMs.isEmpty());
    }

    void rollbackKeepsLockout() {
        AttemptLog log;
        for (int i = 0; i < 5; ++i) recordFailure(log, kT0 + i * 1000);
        // The clock jumps back one year (dead CMOS battery, or someone hoping to reset the counter).
        const std::int64_t back = kT0 - 365LL * 24 * 60 * kMin;
        QVERIFY(normalizeAttempts(log, back));
        QCOMPARE(log.failuresUtcMs.size(), 5);
        QCOMPARE(lockedForMs(log, back), 15 * kMin);  // a full window from the moment the rollback is seen
        normalizeAttempts(log, back + 15 * kMin - 1);
        QVERIFY(lockedForMs(log, back + 15 * kMin - 1) > 0);
        // ... and not until the clock catches up a year later.
        normalizeAttempts(log, back + 15 * kMin);
        QCOMPARE(lockedForMs(log, back + 15 * kMin), std::int64_t(0));
    }

    void smallRollbackDoesNotShorten() {
        AttemptLog log;
        for (int i = 0; i < 5; ++i) recordFailure(log, kT0 + i * kMin);
        const std::int64_t back = kT0 + 4 * kMin - 2 * kMin;  // 2 minutes back
        normalizeAttempts(log, back);
        QVERIFY(lockedForMs(log, back) >= 11 * kMin);
    }

    void keepsAtMostFive() {
        AttemptLog log;
        for (int i = 0; i < 9; ++i) recordFailure(log, kT0 + i);
        QCOMPARE(log.failuresUtcMs.size(), kPinMaxFailures);
        QCOMPARE(log.failuresUtcMs.first(), kT0 + 4);
    }
};

QTEST_APPLESS_MAIN(TestSecurityRateLimit)
#include "test_security_rate_limit.moc"
