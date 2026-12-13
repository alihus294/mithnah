// Setting, changing and removing the settings PIN (old defect 3 of spec-renderer-2.md: the UI sent only {pin}, the main process wanted
// the current PIN, the error was swallowed and the toggle lied). The rules here:
//  - changing or removing needs the CURRENT PIN, checked first (counted attempt, SecretsStore::authorize) and again by setPin/clearPin
//    (core's own rule), so even a UI bug cannot change a PIN without it;
//  - the new PIN is typed twice; a mismatch starts the new-PIN step again, nothing is written;
//  - the outcome is the store's: on any failure the stage shows the catalogue message and the caller re-reads pinState() for what to show.
// No widgets here (the dialog in dialogs.h paints it); the PIN strings live only in this object for the length of the flow.
#pragma once

#include <QString>

#include <functional>
#include <memory>

#include "security/secrets_store.h"
#include "shell/pin_check.h"

namespace mithnah::settings {

class PinFlow {
public:
    enum class Kind { Set, Change, Clear };
    enum class Stage { Current, New, Confirm, Done, Failed };

    /// `kind` is corrected to the store's truth: no PIN yet -> Set; a PIN exists and Set was asked -> Change; Clear with no PIN -> Failed.
    PinFlow(security::SecretsStore* secrets, Kind kind);
    ~PinFlow();
    PinFlow(const PinFlow&) = delete;
    PinFlow& operator=(const PinFlow&) = delete;

    Kind kind() const { return kind_; }
    Stage stage() const { return stage_; }
    /// The line under the prompt (wrong PIN, mismatch, store problem); empty when none.
    const QString& message() const { return message_; }
    /// The final success text (set / changed / cleared); empty before Done.
    QString doneText() const;
    bool finished() const { return stage_ == Stage::Done || stage_ == Stage::Failed; }

    /// The PIN typed at the current stage (digits of any script). Returns the stage afterwards. A PIN shorter than 4 digits is ignored.
    /// Everything on the calling thread (tests, tools); the screen uses submitAsync.
    Stage submit(const QString& pin);
    /// As submit(), but the check of the CURRENT PIN runs off the UI thread through shell::PinCheck (phase 7 rulings 4, 67, 68): `done(stage)` is
    /// called once, on the UI thread, before this returns for the stages that need no check, later for the current-PIN step, and never after
    /// cancel() or after the flow is gone. The one thing that stays on the calling thread is the store's own final write (setPin, clearPin:
    /// each checks the current PIN again and hashes the new one, about one to two seconds on a weak PC). Core offers no split for them, so
    /// the screen paints its "checking" state first and keeps it up; see the report for what core would have to offer.
    void submitAsync(const QString& pin, std::function<void(Stage)> done);
    /// Drops a check that is still out (the screen closed): nothing is counted for it and `done` is never called.
    void cancel();
    /// A current-PIN check is waiting for its worker.
    bool checking() const { return check_ && check_->running(); }

private:
    void fail(const security::PinResult& r);
    /// What follows a current PIN that the store has just granted (the clear, or the move to the new-PIN step).
    void currentGranted(const QString& pin);
    /// The New and Confirm steps (no check involved); `pin` is normalised and long enough.
    void advance(const QString& pin);

    security::SecretsStore* secrets_;
    Kind kind_;
    Stage stage_ = Stage::Current;
    QString message_;
    std::unique_ptr<shell::PinCheck> check_;
    QString current_;
    QString new_;
};

}  // namespace mithnah::settings
