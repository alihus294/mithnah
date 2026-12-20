#include "settings/pin_flow.h"

#include "errors/catalogue.h"
#include "settings/pin_gate.h"
#include "settings/strings_ar.h"
#include "shell/error_presenter.h"
#include "shell/pin_pad.h"
#include "shell/secrets_status.h"

namespace mithnah::settings {

PinFlow::PinFlow(security::SecretsStore* secrets, Kind kind, const QString& supportContact)
    : secrets_(secrets), kind_(kind), supportContact_(supportContact), worker_(new security::PinWorker(secrets)) {
    switch (secrets_->pinState()) {
        case security::PinState::NotSet:
            if (kind_ == Kind::Clear) {
                stage_ = Stage::Failed;
                // «لا يوجد رقم سري لحذفه»: its hint («لم يُضبط رقم سري أصلاً.») says the same again, and there is nothing to mend: the title stays alone
                // (UX-D1: a hint that repeats what the screen shows is left out)
                message_ = errors::describe(security::kErrPinNotSet).title;
            } else {
                kind_ = Kind::Set;
                stage_ = Stage::New;
            }
            break;
        case security::PinState::Set:
            if (kind_ == Kind::Set) kind_ = Kind::Change;
            stage_ = Stage::Current;
            break;
        case security::PinState::Unavailable:
            stage_ = Stage::Failed;
            message_ = shell::secretsUnavailableMessage(secrets_, supportContact_);   // no PIN attempt is made to find out (FIX-QUEUE 4)
            break;
    }
}

QString PinFlow::doneText() const {
    if (stage_ != Stage::Done) return QString();
    switch (kind_) {
        case Kind::Set: return str(Str::FlowSetDone);
        case Kind::Change: return str(Str::FlowChangedDone);
        case Kind::Clear: return str(Str::FlowClearedDone);
    }
    return QString();
}

PinFlow::~PinFlow() = default;

void PinFlow::cancel() {
    worker_->cancel();
    current_.clear();
    new_.clear();
}

void PinFlow::fail(const security::PinResult& r) {
    message_ = r.outcome == security::PinOutcome::Unavailable ? shell::secretsUnavailableMessage(secrets_, supportContact_) : messageForPinResult(r, supportContact_);
    current_.clear();
    new_.clear();
    // a wrong or locked current PIN may be tried again (the limiter decides); anything else ends the flow: the store is the truth
    // ("try again" and "busy" counted nothing: the same step is asked again)
    using security::PinOutcome;
    const bool retryable = r.outcome == PinOutcome::Wrong || r.outcome == PinOutcome::BadFormat || r.outcome == PinOutcome::TryAgain || r.outcome == PinOutcome::Busy;
    stage_ = retryable ? (stage_ == Stage::Current ? Stage::Current : Stage::New) : Stage::Failed;
}

bool PinFlow::advance(const QString& pin) {
    switch (stage_) {
        case Stage::New:
            if (!security::isValidPinFormat(pin)) {
                message_ = shell::ErrorPresenter::panelText(security::kErrPinFormat, shell::ErrorPresenter::Help::CallSupport, supportContact_);
                break;
            }
            new_ = pin;
            stage_ = Stage::Confirm;
            break;
        case Stage::Confirm:
            if (pin != new_) {
                message_ = str(Str::FlowMismatch);
                new_.clear();
                stage_ = Stage::New;
                break;
            }
            return false;
        case Stage::Current:
        case Stage::Done:
        case Stage::Failed: break;
    }
    return true;
}

void PinFlow::submitAsync(const QString& rawPin, std::function<void(Stage)> done) {
    worker_->cancel();
    if (finished()) {
        if (done) done(stage_);
        return;
    }
    const QString pin = shell::PinPad::normalizeDigits(rawPin);
    if (pin.size() < security::kPinMinDigits) {
        if (done) done(stage_);
        return;
    }
    message_.clear();
    if (stage_ == Stage::Current) {
        if (kind_ == Kind::Clear) {
            // one job: the store checks the current PIN again inside the clear (core's own rule), counted once
            worker_->removePin(pin, [this, done = std::move(done)](const security::PinResult& r) {
                if (r.granted()) stage_ = Stage::Done;
                else fail(r);
                current_.clear();
                if (done) done(stage_);
            });
        } else {
            worker_->checkPin(pin, [this, pin, done = std::move(done)](const security::PinResult& r) {
                if (!r.granted()) {
                    fail(r);
                } else {
                    current_ = pin;
                    stage_ = Stage::New;
                }
                if (done) done(stage_);
            });
        }
        return;
    }
    if (advance(pin)) {
        if (done) done(stage_);
        return;
    }
    // Confirm matched: the store writes it (it checks the current PIN once more and hashes the new one), off the UI thread
    worker_->changePin(new_, current_, [this, done = std::move(done)](const security::PinResult& r) {
        current_.clear();
        new_.clear();
        if (r.granted()) {
            stage_ = Stage::Done;
        } else {
            fail(r);
            if (stage_ == Stage::Current) stage_ = Stage::New;
        }
        if (done) done(stage_);
    });
}

}  // namespace mithnah::settings
