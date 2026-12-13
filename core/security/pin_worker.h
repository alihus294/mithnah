// The one place where the app's PIN hashing runs (phase 7 rulings 4, 67, 68 and 108): PBKDF2 takes about a second on a weak PC, so no
// PIN check, set, change or clear may run it on the thread that paints and reads the keys. app/ never hashes a PIN itself; every gate
// and every PIN dialog uses a PinWorker (tools/ci/hygiene.sh holds app/ to it).
//
// Each call runs the store's two halves (secrets_store.h) around one worker step:
//   checkPin(pin)               beginPinCheck()          pinMatches(pin, hash copy)                       finishPinCheck()
//   changePin(new, current)     beginSetPin(new)         pinMatches(current, ...), makePinHash(new, ...)  commitPin()
//   removePin(current)          beginClearPin()          pinMatches(current, ...)                         commitClearPin()
// The worker gets copies of the PINs, the hash and the salt, never the store or the job's ticket, so nothing it does can touch an object
// that is gone, and a closed dialog frees the store's one place at once.
//
// done is called at most once, always on the thread that owns the PinWorker (the main thread), and:
//   - with the store's answer when the call ran through (also Busy, BadFormat, Locked ... from begin, and TryAgain from the commit);
//   - with Unavailable (security.unavailable) when there is no store or it was deleted before the worker came back;
//   - never after cancel(), after the next call, or after this object is gone. A result that arrives then is dropped: nothing is
//     counted or changed for it (the commit is not called).
// An answer that needs no worker (immediate) calls done before the call returns. Callers that show "checking" paint it first.
// The worker cannot be interrupted (PBKDF2 has no cancel point); it ends on its own and the thread pool waits for it only at exit.
//
// The PINs: the worker takes private copies and overwrites them when it is done (best effort; the caller's own copies are its to clear).
// Nothing here logs, stores or emits a PIN, a salt or a hash.
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>
#include <memory>

#include "security/secrets_store.h"

namespace mithnah::security {

class PinWorker : public QObject {
    Q_OBJECT
public:
    using Done = std::function<void(const PinResult&)>;

    explicit PinWorker(SecretsStore* store, QObject* parent = nullptr);
    ~PinWorker() override;

    /// authorize() off this thread. A call still running is cancelled first (its done is never called).
    void checkPin(const QString& pin, Done done);
    /// setPin(newPin, currentPin) off this thread; `currentPin` is ignored when no PIN is set.
    void changePin(const QString& newPin, const QString& currentPin, Done done);
    /// clearPin(currentPin) off this thread.
    void removePin(const QString& currentPin, Done done);
    /// Drops a running call: done is not called, the job is released. Does nothing when idle.
    void cancel();
    /// A worker result is still awaited (false for an immediate answer and after cancel).
    bool running() const { return run_ != nullptr; }

    /// Tests only: runs on the worker thread before its work (to hold or time it). Set while idle.
    void setWorkerHook(std::function<void()> hook) { hook_ = std::move(hook); }

private:
    struct Run;
    struct Work;
    void startWork(std::unique_ptr<Run> run, const Work& work);
    void onWorkerFinished(quint64 id);
    void answer(const Done& done, const PinResult& r);

    QPointer<SecretsStore> store_;
    std::function<void()> hook_;
    std::unique_ptr<Run> run_;
    quint64 nextId_ = 0;
};

}  // namespace mithnah::security
