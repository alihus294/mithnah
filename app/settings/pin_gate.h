// The PIN gate of the settings screen and of the pairing screen, as logic without widgets (old defects 1 and 2 of spec-renderer-2.md):
//  - the check is SecretsStore::authorize(), synchronous and counted (nothing to await, so no truthy Promise lets a wrong PIN through);
//  - the PROBE ("is a PIN set?") is SecretsStore::pinState(), never an attempt: opening the screen ten times counts nothing;
//  - a locked-out, unavailable or unwritable store keeps the gate shut with its own message (fail closed, never "open");
//  - nothing is remembered between two openings: a gate object belongs to one screen instance.
#pragma once

#include <QString>

#include "security/secrets_store.h"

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
    explicit PinGate(security::SecretsStore* secrets) : secrets_(secrets) {}

    /// The state when the screen opens. Counts nothing.
    GateStatus probe();
    /// One counted attempt. A PIN shorter than the minimum is not an attempt (the keypad is still being typed on). Digits of any script are accepted.
    GateStatus attempt(const QString& pin);
    /// Unavailable: reads the store again (one try, no pause), then probes.
    GateStatus retry();

private:
    security::SecretsStore* secrets_;
};

}  // namespace mithnah::settings
