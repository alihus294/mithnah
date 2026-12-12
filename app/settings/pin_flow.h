// Setting, changing and removing the settings PIN (old defect 3 of spec-renderer-2.md: the UI sent only {pin}, the main process wanted
// the current PIN, the error was swallowed and the toggle lied). The rules here:
//  - changing or removing needs the CURRENT PIN, checked first (counted attempt, SecretsStore::authorize) and again by setPin/clearPin
//    (core's own rule), so even a UI bug cannot change a PIN without it;
//  - the new PIN is typed twice; a mismatch starts the new-PIN step again, nothing is written;
//  - the outcome is the store's: on any failure the stage shows the catalogue message and the caller re-reads pinState() for what to show.
// No widgets here (the dialog in dialogs.h paints it); the PIN strings live only in this object for the length of the flow.
#pragma once

#include <QString>

#include "security/secrets_store.h"

namespace mithnah::settings {

class PinFlow {
public:
    enum class Kind { Set, Change, Clear };
    enum class Stage { Current, New, Confirm, Done, Failed };

    /// `kind` is corrected to the store's truth: no PIN yet -> Set; a PIN exists and Set was asked -> Change; Clear with no PIN -> Failed.
    PinFlow(security::SecretsStore* secrets, Kind kind);

    Kind kind() const { return kind_; }
    Stage stage() const { return stage_; }
    /// The line under the prompt (wrong PIN, mismatch, store problem); empty when none.
    const QString& message() const { return message_; }
    /// The final success text (set / changed / cleared); empty before Done.
    QString doneText() const;
    bool finished() const { return stage_ == Stage::Done || stage_ == Stage::Failed; }

    /// The PIN typed at the current stage (digits of any script). Returns the stage afterwards. A PIN shorter than 4 digits is ignored.
    Stage submit(const QString& pin);

private:
    void fail(const security::PinResult& r);

    security::SecretsStore* secrets_;
    Kind kind_;
    Stage stage_ = Stage::Current;
    QString message_;
    QString current_;
    QString new_;
};

}  // namespace mithnah::settings
