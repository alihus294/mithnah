// Setting, changing and removing the settings PIN (old defect 3 of spec-renderer-2.md: the UI sent only {pin}, the main process wanted
// the current PIN, the error was swallowed and the toggle lied). The rules here:
//  - changing or removing needs the CURRENT PIN, checked first (counted attempt, PinWorker::checkPin) and again by the store's own commit
//    (core's own rule), so even a UI bug cannot change a PIN without it;
//  - nothing here hashes on the UI thread (phase 7 ruling 108): the check of the current PIN, the set/change and the clear all run through
//    security::PinWorker, the one place where app/ touches a PIN hash;
//  - the new PIN is typed twice; a mismatch starts the new-PIN step again, nothing is written;
//  - the outcome is the store's: on any failure the stage shows the catalogue message and the caller re-reads pinState() for what to show.
// No widgets here (the dialog in dialogs.h paints it); the PIN strings live only in this object for the length of the flow.
#pragma once

#include <QString>

#include <functional>
#include <memory>

#include "security/secrets_store.h"
#include "security/pin_worker.h"

namespace mithnah::settings {

class PinFlow {
public:
    enum class Kind { Set, Change, Clear };
    enum class Stage { Current, New, Confirm, Done, Failed };

    /// `kind` is corrected to the store's truth: no PIN yet -> Set; a PIN exists and Set was asked -> Change; Clear with no PIN -> Failed.
    /// `supportContact`: what the owner reads from its config when it opens the flow (empty: none registered); the messages of a store that cannot be used say
    /// whom to call with it (UX-D1).
    PinFlow(security::SecretsStore* secrets, Kind kind, const QString& supportContact = QString());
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

    /// The PIN typed at the current stage (digits of any script); a PIN shorter than 4 digits is ignored. `done(stage)` is called once, on the UI
    /// thread: before this returns for the steps that need no worker (typing the new PIN, a mismatch), later for the current-PIN check, the
    /// set/change and the clear (PinWorker: PBKDF2 off the UI thread, the store's commit back on it), and never after cancel() or after the flow
    /// is gone. The screen paints "checking" before it calls this. A late result is dropped: nothing is counted or changed for it.
    void submitAsync(const QString& pin, std::function<void(Stage)> done);
    /// Drops the job that is still out (the screen closed): nothing is counted or changed for it and `done` is never called.
    void cancel();
    /// A worker result is awaited (a check, a set/change or a clear).
    bool checking() const { return worker_ && worker_->running(); }
    /// Tests only: runs on the worker thread before its work (to hold it). Set while idle.
    void setWorkerHook(std::function<void()> hook) { worker_->setWorkerHook(std::move(hook)); }

private:
    void fail(const security::PinResult& r);
    /// The New step and a Confirm that does not match (no worker involved); `pin` is normalised and long enough. False: Confirm matches and
    /// the store must write it (changePin).
    bool advance(const QString& pin);

    security::SecretsStore* secrets_;
    Kind kind_;
    Stage stage_ = Stage::Current;
    QString supportContact_;
    QString message_;
    std::unique_ptr<security::PinWorker> worker_;
    QString current_;
    QString new_;
};

}  // namespace mithnah::settings
