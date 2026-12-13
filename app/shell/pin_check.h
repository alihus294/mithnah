// The PIN check of a gate (the quit dialog; the settings gate through settings::PinGate), off the UI thread (phase 7 rulings 4, 67, 68, 108).
// This is a thin front for security::PinWorker (core/security/pin_worker.h), which is the ONE place where a PIN is hashed: app/ never calls
// beginPinCheck, pinMatches, finishPinCheck or authorize itself (tools/ci/hygiene.sh holds it to that). One PinCheck is one gate's checker.
//
//   start(pin, done)   PinWorker::checkPin: begin on the main thread, PBKDF2 on a worker with copies, finish on the main thread, done(result)
//   cancel()           drops a running check: done is never called, the store's one place is free at once
//
// done is called at most once, always on the main thread: with the store's answer (Granted, Wrong, Locked, Busy, TryAgain, Unavailable ...), also
// before start() returns when the answer needs no worker. Never after cancel(), after start() was called again, or after this object is gone.
// Callers that show "checking" paint it before calling start().
#pragma once

#include <QObject>
#include <QString>

#include <functional>

#include "security/pin_worker.h"
#include "security/secrets_store.h"

namespace mithnah::shell {

class PinCheck : public QObject {   // no signals or slots of its own: no Q_OBJECT, so no moc is needed for this header-only class
public:
    using Done = security::PinWorker::Done;

    explicit PinCheck(security::SecretsStore* store, QObject* parent = nullptr) : QObject(parent), worker_(store, this) {}

    /// Starts a check; a check still running is cancelled first (its done is never called). Main thread only.
    void start(const QString& pin, Done done) { worker_.checkPin(pin, std::move(done)); }
    /// Drops a running check: done is not called, the job is released. Does nothing when idle.
    void cancel() { worker_.cancel(); }
    /// A worker result is still awaited (false for an immediate answer and after cancel).
    bool running() const { return worker_.running(); }

    /// Tests only: runs on the worker thread before its work, to hold or time it. Set while idle.
    void setWorkerHook(std::function<void()> hook) { worker_.setWorkerHook(std::move(hook)); }

private:
    security::PinWorker worker_;
};

}  // namespace mithnah::shell
