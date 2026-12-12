#include "settings/pin_gate.h"

#include <algorithm>
#include <cmath>

#include "errors/catalogue.h"
#include "shell/pin_pad.h"
#include "shell/strings_ar.h"

namespace mithnah::settings {

namespace {
int minutesCeil(std::int64_t ms) { return std::max(1, static_cast<int>(std::ceil(ms / 60000.0))); }
}  // namespace

QString messageForPinResult(const security::PinResult& r) {
    using security::PinOutcome;
    switch (r.outcome) {
        case PinOutcome::Granted: return QString();
        case PinOutcome::Wrong:
            if (r.attemptsLeft > 0) return errors::describe(r.code).title + QStringLiteral(" — ") + shell::strings::wrongPinAttemptsLeft(r.attemptsLeft);
            return shell::strings::lockedForMinutes(minutesCeil(r.retryAfterMs));
        case PinOutcome::Locked: return shell::strings::lockedForMinutes(minutesCeil(r.retryAfterMs));
        default: return errors::describe(r.code).title;
    }
}

GateStatus PinGate::probe() {
    GateStatus s;
    switch (secrets_->pinState()) {
        case security::PinState::NotSet:
            s.kind = GateStatus::Kind::Open;
            break;
        case security::PinState::Set: {
            s.kind = GateStatus::Kind::NeedPin;
            const std::int64_t locked = secrets_->pinLockedForMs();
            if (locked > 0) s.message = shell::strings::lockedForMinutes(minutesCeil(locked));
            break;
        }
        case security::PinState::Unavailable: {
            s.kind = GateStatus::Kind::Unavailable;
            // authorize() on an unavailable store is denied without counting anything and carries the reason (storage.transient = busy)
            s.message = errors::describe(secrets_->authorize(QString()).code).title;
            break;
        }
    }
    return s;
}

GateStatus PinGate::attempt(const QString& rawPin) {
    GateStatus now = probe();
    if (now.kind != GateStatus::Kind::NeedPin) return now;  // Open (the PIN was removed meanwhile) or Unavailable
    const QString pin = shell::PinPad::normalizeDigits(rawPin);
    if (pin.size() < security::kPinMinDigits) return now;
    const security::PinResult r = secrets_->authorize(pin);
    GateStatus s;
    if (r.granted()) {
        s.kind = GateStatus::Kind::Open;
        return s;
    }
    s.kind = (r.outcome == security::PinOutcome::Unavailable) ? GateStatus::Kind::Unavailable : GateStatus::Kind::NeedPin;
    s.message = messageForPinResult(r);
    return s;
}

GateStatus PinGate::retry() {
    secrets_->retryIfDue();
    return probe();
}

}  // namespace mithnah::settings
