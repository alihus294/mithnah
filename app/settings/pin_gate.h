// The PIN gate of the settings screen and of the pairing screen, as logic without widgets (old defects 1 and 2 of spec-renderer-2.md):
//  - the check is counted by the secrets store and decided by the store alone. attemptAsync() runs the slow part (PBKDF2, about a second on a
//    weak PC) on a worker through security::PinWorker (phase 7 rulings 4, 67, 68, 108): the screen paints "checking" first, `done` comes back
//    on the UI thread exactly once, and never after cancel() or after the gate is gone. There is no synchronous attempt: nothing in app/
//    hashes a PIN on the UI thread;
//  - the PROBE ("is a PIN set?") is SecretsStore::pinState(), never an attempt: opening the screen ten times counts nothing;
//  - a locked-out, unavailable or unwritable store keeps the gate shut with its own message (fail closed, never "open");
//  - nothing is remembered between two openings: a gate object belongs to one screen instance.
#pragma once

#include <QString>

#include <functional>
#include <memory>

#include "security/secrets_store.h"
#include "security/pin_worker.h"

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

/// The friendly text for a refused PIN attempt (wrong with attempts left, locked for N minutes, store problems from the catalogue): the catalogue's title AND
/// its hint (UX-D1), and for a store that cannot answer the support code and whom to call, from `supportContact` (what the caller reads from its config;
/// empty: none registered). The lockout, "try again" and "busy" are the shell's own sentences, each of which already says what to do.
QString messageForPinResult(const security::PinResult& result, const QString& supportContact = QString());

/// What a prompt says while the store cannot be used (shell::secretsUnavailableMessage; empty when it can). For a security file that cannot be read the first line
/// names the file and what to press: the wall does not say it, the settings' and the pairing's prompts do (the quit dialog keeps the catalogue's title).
QString unusableStoreMessage(security::SecretsStore* secrets, const QString& supportContact);

class PinGate {
public:
    using Done = std::function<void(const GateStatus&)>;

    explicit PinGate(security::SecretsStore* secrets);
    ~PinGate();
    PinGate(const PinGate&) = delete;
    PinGate& operator=(const PinGate&) = delete;

    /// The state when the screen opens. Counts nothing. `supportContact`: see messageForPinResult (every call below takes the one the owner reads at that moment).
    GateStatus probe(const QString& supportContact = QString());
    /// One counted attempt with the check off the UI thread. A PIN that is too short, or a gate that is no longer asking (the PIN was removed, the
    /// store is unavailable or locked), answers at once, before this returns. Otherwise `done` is called once, later, on the UI thread, with
    /// Open (granted), NeedPin (wrong, locked, "try again", busy) or Unavailable. Starting another attempt cancels the one running.
    void attemptAsync(const QString& pin, Done done, const QString& supportContact = QString());
    /// Drops a running attempt: `done` is never called for it and nothing is counted for it. Call when the screen closes.
    void cancel();
    /// An attempt is waiting for its worker.
    bool checking() const { return worker_ && worker_->running(); }
    /// Tests only: runs on the worker thread before its work (to hold it). Set while idle.
    void setWorkerHook(std::function<void()> hook) { worker_->setWorkerHook(std::move(hook)); }
    /// Unavailable: reads the store again (one try, no pause), then probes.
    GateStatus retry(const QString& supportContact = QString());

private:
    GateStatus statusOf(const security::PinResult& r, const QString& supportContact) const;

    security::SecretsStore* secrets_;
    std::unique_ptr<security::PinWorker> worker_;
};

}  // namespace mithnah::settings
