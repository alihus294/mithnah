#include "settings/pin_flow.h"

#include "errors/catalogue.h"
#include "settings/pin_gate.h"
#include "settings/strings_ar.h"
#include "shell/pin_pad.h"

namespace mithnah::settings {

PinFlow::PinFlow(security::SecretsStore* secrets, Kind kind) : secrets_(secrets), kind_(kind) {
    switch (secrets_->pinState()) {
        case security::PinState::NotSet:
            if (kind_ == Kind::Clear) {
                stage_ = Stage::Failed;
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
            message_ = errors::describe(secrets_->authorize(QString()).code).title;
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

void PinFlow::fail(const security::PinResult& r) {
    message_ = messageForPinResult(r);
    current_.clear();
    new_.clear();
    // a wrong or locked current PIN may be tried again (the limiter decides); anything else ends the flow: the store is the truth
    const bool retryable = r.outcome == security::PinOutcome::Wrong || r.outcome == security::PinOutcome::BadFormat;
    stage_ = retryable ? (stage_ == Stage::Current ? Stage::Current : Stage::New) : Stage::Failed;
}

PinFlow::Stage PinFlow::submit(const QString& rawPin) {
    if (finished()) return stage_;
    const QString pin = shell::PinPad::normalizeDigits(rawPin);
    if (pin.size() < security::kPinMinDigits) return stage_;
    message_.clear();
    switch (stage_) {
        case Stage::Current: {
            const security::PinResult r = secrets_->authorize(pin);
            if (!r.granted()) {
                fail(r);
                break;
            }
            current_ = pin;
            if (kind_ == Kind::Clear) {
                const security::PinResult c = secrets_->clearPin(current_);
                if (c.granted()) {
                    stage_ = Stage::Done;
                    current_.clear();
                } else {
                    fail(c);
                }
            } else {
                stage_ = Stage::New;
            }
            break;
        }
        case Stage::New:
            if (!security::isValidPinFormat(pin)) {
                message_ = errors::describe(security::kErrPinFormat).title;
                break;
            }
            new_ = pin;
            stage_ = Stage::Confirm;
            break;
        case Stage::Confirm: {
            if (pin != new_) {
                message_ = str(Str::FlowMismatch);
                new_.clear();
                stage_ = Stage::New;
                break;
            }
            const security::PinResult r = secrets_->setPin(new_, current_);
            current_.clear();
            new_.clear();
            if (r.granted()) {
                stage_ = Stage::Done;
            } else {
                fail(r);
                if (stage_ == Stage::Current) stage_ = Stage::New;
            }
            break;
        }
        case Stage::Done:
        case Stage::Failed: break;
    }
    return stage_;
}

}  // namespace mithnah::settings
