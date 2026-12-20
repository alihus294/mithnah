// The settings-PIN attempt limiter: at most kPinMaxFailures wrong PINs within kPinFailureWindowMs (5 per 15 minutes); the next
// attempt is refused without running PBKDF2 until the oldest of those failures leaves the window. One limiter for every PIN gate
// (open settings, change, clear, kiosk quit). Its state is a list of failure instants persisted in secrets.json (SecretsStore), so a
// restart does not reset it.
//
// Clock rollback: an instant later than "now" means the OS clock went backwards (operator change, dead CMOS battery). Such an
// instant is pulled back to "now", so the failure keeps counting for a full window from the moment the rollback is seen. That
// never shortens a lockout, and never stretches it to "until the clock catches up" (which after a CMOS reset could be years).
// A clock moved FORWARD does shorten it: nothing behind a wall clock can tell that from real time passing (accepted: whoever can
// change the Windows clock is already at the unlocked PC). The app's corrected time is never "now" here: confirming a phone's time at the wall
// needs no PIN (ruling 621).
#pragma once

#include <QVector>

#include <cstdint>

namespace mithnah::security {

inline constexpr int kPinMaxFailures = 5;
inline constexpr std::int64_t kPinFailureWindowMs = 15LL * 60 * 1000;

struct AttemptLog {
    /// UTC ms of each counted failure, oldest first, at most kPinMaxFailures entries.
    QVector<std::int64_t> failuresUtcMs;
};

/// Pulls instants later than `nowUtcMs` back to it, drops failures that left the window, keeps the newest kPinMaxFailures.
/// Returns true when `log` changed (the caller persists it with the next write).
bool normalizeAttempts(AttemptLog& log, std::int64_t nowUtcMs);

/// Milliseconds until the next attempt is allowed; 0 = allowed now. Call normalizeAttempts first.
std::int64_t lockedForMs(const AttemptLog& log, std::int64_t nowUtcMs);

/// Attempts left before the lockout (kPinMaxFailures - counted failures). Call normalizeAttempts first.
int attemptsLeft(const AttemptLog& log);

/// Counts one failure at `nowUtcMs` (normalises first).
void recordFailure(AttemptLog& log, std::int64_t nowUtcMs);

}  // namespace mithnah::security
