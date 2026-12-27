#include "settings/pin_gate.h"

#include <algorithm>
#include <cmath>

#include "settings/strings_ar.h"
#include "shell/error_presenter.h"
#include "shell/pin_pad.h"
#include "shell/secrets_status.h"
#include "shell/strings_ar.h"

namespace mithnah::settings {

namespace {
int minutesCeil(std::int64_t ms) { return std::max(1, static_cast<int>(std::ceil(ms / 60000.0))); }
}  // namespace

QString messageForPinResult(const security::PinResult& r, const QString& supportContact) {
    using security::PinOutcome;
    using Help = shell::ErrorPresenter::Help;
    switch (r.outcome) {
        case PinOutcome::Granted: return QString();
        case PinOutcome::Wrong:
            // the title with the attempts left, then the hint: on the spot (ruling 810). A wrong digit is the person's to mend, and the third button of this panel is
            // the way to ask for help (UX-D10); the support lines would be four more lines under a keypad
            if (r.attemptsLeft > 0) return shell::ErrorPresenter::panelText(r.code, Help::OnTheSpot, supportContact, shell::strings::wrongPinAttemptsLeft(r.attemptsLeft));
            return shell::strings::lockedForMinutes(minutesCeil(r.retryAfterMs));
        case PinOutcome::Locked: return shell::strings::lockedForMinutes(minutesCeil(r.retryAfterMs));
        case PinOutcome::TryAgain: return shell::strings::pinCheckAgain();   // the check was overtaken: nothing counted
        case PinOutcome::Busy: return shell::strings::pinCheckBusy();        // another check holds the store
        // a PIN of the wrong shape and «no PIN to remove» are the person's to mend, at the keypad: the title and the hint (as above)
        case PinOutcome::BadFormat:
        case PinOutcome::NotSet: return shell::ErrorPresenter::panelText(r.code, Help::OnTheSpot, supportContact);
        // a store that cannot save or answer: the title, the hint, the support code and whom to call (ruling 651). Under a keypad, when the window has no room for them,
        // the hint goes first, then the support code, then whom to call, down to the title (ruling 814; row 30 of 1.0.4, ErrorPresenter::panelTextGivingWay);
        // storage.transient has no support lines, by its code (ErrorPresenter::panelText)
        default: return shell::ErrorPresenter::panelText(r.code, Help::CallSupport, supportContact);
    }
}

QString unusableStoreMessage(security::SecretsStore* secrets, const QString& supportContact) {
    const QString said = shell::secretsUnavailableMessage(secrets, supportContact);
    if (secrets->unavailableCode() != security::kErrUnavailable) return said;
    return str(Str::GateFileUnreadable) + QLatin1Char('\n') + said.section(QLatin1Char('\n'), 1);   // in the place of the catalogue's title, which names no cause
}

GateStatus PinGate::probe(const QString& supportContact) {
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
            s.message = unusableStoreMessage(secrets_, supportContact);
            break;
        }
    }
    return s;
}

PinGate::PinGate(security::SecretsStore* secrets) : secrets_(secrets), worker_(new security::PinWorker(secrets)) {}

PinGate::~PinGate() = default;

GateStatus PinGate::statusOf(const security::PinResult& r, const QString& supportContact) const {
    GateStatus s;
    if (r.granted()) {
        s.kind = GateStatus::Kind::Open;
        return s;
    }
    if (r.outcome == security::PinOutcome::Unavailable) {
        s.kind = GateStatus::Kind::Unavailable;
        s.message = unusableStoreMessage(secrets_, supportContact);
        return s;
    }
    s.kind = GateStatus::Kind::NeedPin;
    s.message = messageForPinResult(r, supportContact);
    return s;
}

void PinGate::cancel() { worker_->cancel(); }

void PinGate::attemptAsync(const QString& rawPin, Done done, const QString& supportContact) {
    worker_->cancel();
    const GateStatus now = probe(supportContact);
    const QString pin = shell::PinPad::normalizeDigits(rawPin);
    if (now.kind != GateStatus::Kind::NeedPin || pin.size() < security::kPinMinDigits) {   // Open meanwhile, Unavailable, or still being typed
        if (done) done(now);
        return;
    }
    worker_->checkPin(pin, [this, supportContact, done = std::move(done)](const security::PinResult& r) {
        if (done) done(statusOf(r, supportContact));
    });
}

GateStatus PinGate::retry(const QString& supportContact) {
    secrets_->retryIfDue();
    return probe(supportContact);
}

}  // namespace mithnah::settings
