// The PIN check off the UI thread (phase 7 rulings 4, 67 and 68). PBKDF2 takes about a second on a weak PC, so a PIN gate must not run it
// on the thread that paints and reads the keys. One PinCheck is one gate's checker (the quit dialog has one; U2's settings gate and PIN
// flow use the same class). The order of calls, all of it inside start():
//   main    PinCheckStart s = store->beginPinCheck();        s.immediate is the whole answer (no PIN set, locked, busy, unavailable ...)
//   worker  bool ok = security::pinMatches(pin, hashCopy);   the worker gets a copy of the PIN and a copy of the hash, never the store
//   main    PinResult r = store->finishPinCheck(*s.job, ok); the result is queued back; counting and saving happen only here
//   main    done(r)
//
// done is called at most once, always on the main thread, and:
//   - with the answer of the store when the check ran through (also Busy from begin and TryAgain from finish: nothing was counted);
//   - with Unavailable (security.unavailable) when there is no store or it was deleted before the check came back: the gate shows its
//     message and nothing is granted;
//   - never after cancel(), after start() was called again, or after this object is gone. A result that arrives then is dropped, and no
//     attempt is counted for it (finish is not called).
// Closing the gate = cancel() (or deleting the PinCheck): the job is dropped at once, which frees the store's one place for the next
// check, so a closed dialog never leaves the store Busy. The worker itself cannot be interrupted (PBKDF2 has no cancel point); it ends on
// its own, touches nothing but its own copies, and the thread pool waits for it only when the process really exits.
//
// start() with an answer that needs no worker (immediate) calls done before it returns. Callers that need "checking" feedback paint it
// before calling start() (the quit dialog does).
//
// The PIN: start() takes a copy into a private buffer for the worker; the worker overwrites that buffer as soon as the comparison is done
// (best effort: the caller's own copy, for example the pad's digits, is the caller's to clear). Nothing here logs, stores or emits it.
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>
#include <memory>

#include "security/pin.h"
#include "security/secrets_store.h"

namespace mithnah::shell {

class PinCheck : public QObject {
    Q_OBJECT
public:
    using Done = std::function<void(const security::PinResult&)>;
    /// What the worker runs on its copies. The default is security::pinMatches; a test replaces it to hold or time the worker.
    using Matcher = std::function<bool(const QString& pin, const security::PinHash& hash)>;

    explicit PinCheck(security::SecretsStore* store, QObject* parent = nullptr);
    ~PinCheck() override;

    /// Starts a check; a check still running is cancelled first (its done is never called). Main thread only.
    void start(const QString& pin, Done done);
    /// Drops a running check: done is not called, the job is released. Does nothing when idle.
    void cancel();
    /// A worker result is still awaited (false for an immediate answer and after cancel).
    bool running() const { return run_ != nullptr; }

    /// Tests only: replaces the worker's comparison. Must be set while idle.
    void setMatcher(Matcher matcher) { matcher_ = std::move(matcher); }

private:
    struct Run;
    void onWorkerFinished(quint64 id);

    QPointer<security::SecretsStore> store_;
    Matcher matcher_;
    std::unique_ptr<Run> run_;
    quint64 nextId_ = 0;
};

}  // namespace mithnah::shell
