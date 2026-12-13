// The PIN gate of the settings screen and of the pairing screen, as logic without widgets (old defects 1 and 2 of spec-renderer-2.md):
//  - the check is counted by the secrets store and decided by the store alone. attemptAsync() runs the slow part (PBKDF2, about a second on a
//    weak PC) on a worker through shell::PinCheck (phase 7 rulings 4, 67, 68): the screen paints "checking" first, `done` comes back on the UI
//    thread exactly once, and never after cancel() or after the gate is gone. attempt() is the same check on the calling thread (the pairing
//    screen still uses it);
//  - the PROBE ("is a PIN set?") is SecretsStore::pinState(), never an attempt: opening the screen ten times counts nothing;
//  - a locked-out, unavailable or unwritable store keeps the gate shut with its own message (fail closed, never "open");
//  - nothing is remembered between two openings: a gate object belongs to one screen instance.
#pragma once

#include <QString>

#include <functional>
#include <memory>

#include "security/secrets_store.h"
#include "shell/pin_check.h"

namespace mithnah::settings {

struct GateStatus {
    enum class Kind {
        Open,         ///< no PIN is set, or the PIN was just granted
        NeedPin,      ///< a PIN is set: ask for it (message: why the last try failed, or the lockout)
        Unavailable,  ///< the secrets store cannot be trusted or read right now: denied, "try again" is offered
    };
    Kind kind = Kind::Unavailable;
    QString message;
    bool open() const { return kind == Kind::Open; }
};

/// The friendly text for a refused PIN attempt (wrong with attempts left, locked for N minutes, store problems from the catalogue).
QString messageForPinResult(const security::PinResult& result);

class PinGate {
public:
    using Done = std::function<void(const GateStatus&)>;

    explicit PinGate(security::SecretsStore* secrets);
    ~PinGate();
    PinGate(const PinGate&) = delete;
    PinGate& operator=(const PinGate&) = delete;

    /// The state when the screen opens. Counts nothing.
    GateStatus probe();
    /// One counted attempt. A PIN shorter than the minimum is not an attempt (the keypad is still being typed on). Digits of any script are accepted.
    GateStatus attempt(const QString& pin);
    /// One counted attempt with the check off the UI thread. A PIN that is too short, or a gate that is no longer asking (the PIN was removed, the
    /// store is unavailable or locked), answers at once, before this returns. Otherwise `done` is called once, later, on the UI thread, with
    /// Open (granted), NeedPin (wrong, locked, "try again", busy) or Unavailable. Starting another attempt cancels the one running.
    void attemptAsync(const QString& pin, Done done);
    /// Drops a running attempt: `done` is never called for it and nothing is counted for it. Call when the screen closes.
    void cancel();
    /// An attempt is waiting for its worker.
    bool checking() const { return check_ && check_->running(); }
    /// Unavailable: reads the store again (one try, no pause), then probes.
    GateStatus retry();

private:
    GateStatus statusOf(const security::PinResult& r) const;

    security::SecretsStore* secrets_;
    std::unique_ptr<shell::PinCheck> check_;
};

}  // namespace mithnah::settings
