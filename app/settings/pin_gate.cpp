#include "settings/pin_gate.h"

#include <algorithm>
#include <cmath>

#include "errors/catalogue.h"
#include "shell/pin_pad.h"
#include "shell/secrets_status.h"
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
        case PinOutcome::TryAgain: return shell::strings::pinCheckAgain();   // the check was overtaken: nothing counted
        case PinOutcome::Busy: return shell::strings::pinCheckBusy();        // another check holds the store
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
            // asked of the store without any PIN attempt (authorize(QString()) could count an empty PIN as wrong if the store recovered in between)
            s.message = shell::secretsUnavailableMessage(secrets_);
            break;
        }
    }
    return s;
}

PinGate::PinGate(security::SecretsStore* secrets) : secrets_(secrets), check_(new shell::PinCheck(secrets)) {}

PinGate::~PinGate() = default;

GateStatus PinGate::statusOf(const security::PinResult& r) const {
    GateStatus s;
    if (r.granted()) {
        s.kind = GateStatus::Kind::Open;
        return s;
    }
    if (r.outcome == security::PinOutcome::Unavailable) {
        s.kind = GateStatus::Kind::Unavailable;
        s.message = shell::secretsUnavailableMessage(secrets_);
        return s;
    }
    s.kind = GateStatus::Kind::NeedPin;
    s.message = messageForPinResult(r);
    return s;
}

void PinGate::cancel() { check_->cancel(); }

void PinGate::attemptAsync(const QString& rawPin, Done done) {
    check_->cancel();
    const GateStatus now = probe();
    const QString pin = shell::PinPad::normalizeDigits(rawPin);
    if (now.kind != GateStatus::Kind::NeedPin || pin.size() < security::kPinMinDigits) {   // Open meanwhile, Unavailable, or still being typed
        if (done) done(now);
        return;
    }
    check_->start(pin, [this, done = std::move(done)](const security::PinResult& r) {
        if (done) done(statusOf(r));
    });
}

GateStatus PinGate::attempt(const QString& rawPin) {
    GateStatus now = probe();
    if (now.kind != GateStatus::Kind::NeedPin) return now;  // Open (the PIN was removed meanwhile) or Unavailable
    const QString pin = shell::PinPad::normalizeDigits(rawPin);
    if (pin.size() < security::kPinMinDigits) return now;
    return statusOf(secrets_->authorize(pin));
}

GateStatus PinGate::retry() {
    secrets_->retryIfDue();
    return probe();
}

}  // namespace mithnah::settings
