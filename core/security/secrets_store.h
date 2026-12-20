// secrets.json (DIRECTOR-VERDICT "Persistence"): the ONLY file that holds the settings-PIN hash, the PIN attempt log and the
// paired-device token hashes. Nothing in it is ever sent to the UI, a phone, a config export, diagnostics or a log line: the public
// API below returns states, outcomes and DeviceInfo (no hash), and the one secret that leaves, a new device token, is returned once
// by addDevice() for the pairing reply and is never stored.
//
// File (schema 1, written through core/storage writeDurable: temp -> flush -> atomic replace, last-good kept):
//   {"schema":1,"seq":N,                                                                  (write counter)
//    "pin":{"kdf":"pbkdf2-hmac-sha256","iterations":120000,"salt":"<base64 16 B>","hash":"<base64 32 B>"},   (absent = no PIN)
//    "pinFailuresUtcMs":[...],                                                                                (rate_limit.h)
//    "devices":[{"id":"d_<16 hex>","name":"...","tokenSha256":"<base64 32 B>","createdAtUtcMs":N,"lastSeenUtcMs":N}]}
// Unknown keys are refused (Corrupt): this file is never edited by hand. A higher "schema" is KeepUntouched (never overwritten).
//
// Fail closed (CONVENTIONS section 3): only a MISSING file means "no PIN". Every save is written twice ("seq" differs; phase 4-6
// ruling 8), so <p>.last-good always holds the current PIN, attempt log and device list too: a corrupt main then falls back to the
// same state, never to "no PIN", an old PIN, a revoked device or a shorter attempt log. A file that is corrupt with no intact
// last-good copy, unreadable, or written by a newer version makes the store Unavailable: every PIN gate is denied, no device can
// pair or resume, and nothing is written. A busy file is read again (retryIfDue, ruling 7). A corrupt or newer file stays
// Unavailable until it is replaced (the forgotten-PIN reset: USB marker + wall confirmation) or mended, and load() reads it again: the wall's own look
// (Integration::lookAtSecurityFile) does that every few minutes while it says so.
//
// Phase 7 rulings 60 and 61 stop at this file, on purpose:
//   - A last-good that cannot be refreshed FAILS the save here (storage::StuckLastGood::Refuse), where the settings go on without it. An old
//     last-good would bring back an old PIN, a revoked phone or a shorter attempt log as soon as the main file is damaged.
//   - There is no daily backup, for the same reason. Both copies missing is therefore the same as never used: no PIN, no phones. Whoever
//     can delete both files is at the unlocked PC, where the USB reset is open to them too.
//
// Ruling 7 (no gate call blocks the UI thread > 50 ms): every read and write here is ONE try with no pause
// (storage::RetryPolicy::noWait()). A locked or unreadable secrets.json (transient or I/O error) makes the store Retryable: every
// call fails closed at once with code storage.transient ("busy, try again shortly"); each later call tries one read again, and
// retryIfDue() is the scheduled retry (backoff 1 s .. 60 s, retryDueInMs() for the app's timer). A write that hits a lock is
// denied the same way (PinOutcome::StorageError, code storage.transient). A degraded last-good is never used to authorise.
//
// PIN gates are synchronous (no async verification: defect C4). Lockout is checked before PBKDF2, so a locked-out guess costs no CPU
// and reveals nothing. Writes (phase 7 ruling, for slow disks): a correct PIN with no earlier failures writes NOTHING; a correct PIN
// after failures clears the log (one save); a wrong PIN saves the longer log once, and PinOutcome::Wrong is returned only when that
// save is durable. If it cannot be saved the answer is StorageError, the guess is counted in memory, and no further PIN is checked
// until the log has been written: a locked or full disk never gives more than that one guess per start of the app.
//
// PIN check off the UI thread (phase 7 rulings 4 and 67; PBKDF2 takes about a second on a slow PC):
//   main    PinCheckStart s = store.beginPinCheck();   s.immediate: the answer, no PIN is looked at (no PIN set, locked out, busy ...)
//   worker  bool ok = pinMatches(pin, hash);           hash = a copy of s.job->hash; the worker sees nothing else and never the store
//   main    PinResult r = store.finishPinCheck(*s.job, ok);
// It is authorize() in two halves: both run the same admit() and settle(), so lockout, counting and saving cannot differ. Counting
// happens in finish only; the process killed in between costs whoever guesses a full restart per guess (accepted, rulings 32 and 67).
//   One at a time: a second begin answers Busy. A check ends at its finish, when every copy of its job is gone (a closed dialog that drops
//   the job frees the place at once), or after kPinCheckMaxMs when somebody keeps a job for ever: the next begin then takes over.
//   Stale: a changed or removed PIN, a lockout caused by another check, every load() and a begin that took over. finish then answers
//   TryAgain whatever `matched` says: nothing is granted, counted or written. So does a second finish of the same job.
//   The USB PIN reset has to end in load(), which is what makes a running check stale.
//
// Setting, changing and clearing the PIN off the UI thread too (phase 7 ruling 108), the same way and with the same rules:
//   main    PinChangeStart s = store.beginSetPin(newPin);     or beginClearPin(). s.immediate: the answer (bad format, locked, busy ...)
//   worker  bool ok = s.job->current && pinMatches(currentPin, *s.job->current);   only when a PIN is set
//           Result<PinHash> h = makePinHash(newPin, s.job->salt, s.job->iterations); set and change only; salt drawn by begin
//   main    PinResult r = store.commitPin(*s.job, ok, h);      or commitClearPin(*s.job, ok)
// The current PIN is counted like a check, in commit only. A commit whose job is stale (the list above; also a PIN that was set or
// removed since begin) answers TryAgain: nothing is counted, nothing is changed. Begin and commit share the one place with
// beginPinCheck (Busy). setPin() and clearPin() are these halves in one call, without taking the place. PinWorker (pin_worker.h) runs
// the middle step for the app.
//
// The forgotten-PIN reset from a USB stick (phase 7 rulings 76 and 132), resetPinFromUsb(): a usable store saves its state without the PIN
// and without the attempt log (so without a lockout) and keeps the paired phones; last-good is made to hold that state too, and one that
// cannot be replaced is removed. An unusable store (no intact copy, unreadable, a newer version's file) has both files removed. Either way
// it ends in load(). After a power cut at any step the file reads as the old state or the reset state: PIN and attempt log are in one
// file, written atomically, so there is no PIN-less state with an old lockout, and nothing is left unreadable that was readable.
// It is private on purpose: the only way to it is security::UsbPinReset (usb_pin_reset.h), which app/integration's USB flow includes and
// remote/ never does (test_security_usb_reset fails if any file under remote/ names it). The phone server holds a SecretsStore& and so
// sees only the public API above, which has no way to remove a PIN without the current one.
//
// Main thread only (CONVENTIONS section 6). Signals carry no secret.
#pragma once

#include <QObject>
#include <QHash>
#include <QString>
#include <QVector>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "common/clock.h"
#include "common/result.h"
#include "security/device_tokens.h"
#include "security/pin.h"
#include "security/random_source.h"
#include "security/rate_limit.h"
#include "storage/atomic_file.h"

namespace mithnah::security {

inline constexpr int kSecretsSchema = 1;

enum class PinState {
    NotSet,       ///< no PIN: settings open without a prompt
    Set,          ///< a PIN is set: gates must call authorize()
    Unavailable,  ///< secrets.json cannot be trusted or read: every gate is denied (fail closed)
};

enum class PinOutcome {
    Granted,      ///< correct PIN, or no PIN is set (authorize only)
    Wrong,        ///< wrong PIN; one failure counted
    Locked,       ///< too many failures; nothing was checked
    BadFormat,    ///< setPin: the NEW PIN is not 4-8 ASCII digits; nothing was counted
    NotSet,       ///< clearPin with no PIN set
    Unavailable,  ///< store unavailable (see file comment); code storage.transient when it is only busy (retry scheduled)
    StorageError, ///< the failure log or the change could not be saved: denied, nothing changed
    TryAgain,     ///< finishPinCheck: the check is stale (see the file comment); nothing was granted or counted
    Busy,         ///< beginPinCheck: another check is running; nothing was counted
};

struct PinResult {
    PinOutcome outcome = PinOutcome::Unavailable;
    std::int64_t retryAfterMs = 0;  ///< Locked (or Wrong that just caused the lockout): wait this long
    int attemptsLeft = 0;           ///< attempts left before the lockout
    std::string code;               ///< error code from pin.h, empty when Granted
    bool granted() const { return outcome == PinOutcome::Granted; }
};

/// A PIN check in progress. Keep it on the main thread for finishPinCheck and give the worker a copy of `hash` only.
struct PinCheckJob {
    PinHash hash;                       ///< salt, hash and iteration count to check against
    std::shared_ptr<const int> ticket;  ///< which check this is; the check is over when the last copy is gone
};

/// Exactly one of the two is set.
struct PinCheckStart {
    std::optional<PinResult> immediate;
    std::optional<PinCheckJob> job;
};

/// A PIN change in progress (beginSetPin / beginClearPin). Give the worker copies of the fields, never the ticket.
struct PinChangeJob {
    std::optional<PinHash> current;     ///< the PIN set at begin: the current PIN is checked against it; empty when none is set
    bool clear = false;                 ///< beginClearPin: no new hash
    QByteArray salt;                    ///< for the new hash (set and change)
    int iterations = 0;
    std::shared_ptr<const int> ticket;  ///< as PinCheckJob::ticket
};

/// Exactly one of the two is set.
struct PinChangeStart {
    std::optional<PinResult> immediate;
    std::optional<PinChangeJob> job;
};

struct SecretsOptions {
    int pinIterations = kPinIterations;  ///< for new hashes; tests lower it
};

/// The result of pairing: the record's public info and the ONE copy of the token, to be sent in auth.paired and then dropped.
struct PairedDevice {
    DeviceInfo info;
    QString token;
    std::optional<DeviceInfo> evicted;  ///< the device that had to go because kMaxDevices were paired: tell the operator its name
};

class SecretsStore : public QObject {
    Q_OBJECT
public:
    SecretsStore(storage::DurableFiles& files, QString path, const common::Clock& osClock, RandomSource& random,
                 SecretsOptions options = SecretsOptions(), QObject* parent = nullptr);

    /// Reads secrets.json. Missing file -> empty store (NotSet, no devices). Otherwise see the file comment.
    common::Status load();

    PinState pinState();
    /// The PIN gate. NotSet -> Granted without counting anything; Set -> one attempt (counted when wrong); Unavailable -> denied.
    PinResult authorize(const QString& pin);
    /// Sets or changes the PIN. When a PIN is set, `currentPin` must pass authorize() (counted); when none is set it is ignored.
    PinResult setPin(const QString& newPin, const QString& currentPin);
    /// Removes the PIN; `currentPin` must pass authorize() (counted).
    PinResult clearPin(const QString& currentPin);
    /// authorize() without PBKDF2 on this thread; see the file comment for the order of calls. Nothing is counted here.
    PinCheckStart beginPinCheck();
    /// The second half: `matched` is what pinMatches(pin, job.hash) said. Counts, clears and saves as authorize() does.
    PinResult finishPinCheck(const PinCheckJob& job, bool matched);
    /// setPin() without PBKDF2 on this thread (ruling 108; see the file comment). BadFormat for `newPin`, Locked, Busy and Unavailable
    /// come at once and count nothing.
    PinChangeStart beginSetPin(const QString& newPin);
    /// clearPin() the same way; NotSet when no PIN is set.
    PinChangeStart beginClearPin();
    /// The second half of beginSetPin: `currentMatched` and `newHash` as the worker found them. Counts the current PIN as setPin() does,
    /// then saves the new hash. TryAgain for a stale job; kErrInternal for a hash that was not made from the job's salt.
    PinResult commitPin(const PinChangeJob& job, bool currentMatched, const common::Result<PinHash>& newHash);
    /// The second half of beginClearPin.
    PinResult commitClearPin(const PinChangeJob& job, bool currentMatched);
    /// A job kept longer than this no longer keeps others out (PBKDF2 at kPinIterations on a throttled PC takes about 1 s).
    static constexpr std::int64_t kPinCheckMaxMs = 60000;
    /// Why the store is Unavailable, as of the last read (no new read, no attempt): storage.transient (busy, retried), kErrReadOnly (written
    /// by a newer version) or kErrUnavailable. Empty when it is usable.
    std::string unavailableCode() const;
    /// How long the lockout still lasts (0 = none). Not an attempt.
    std::int64_t pinLockedForMs();

    /// Pairs a new device. With kMaxDevices paired already, deviceToEvict() goes in the same save: deviceRemoved() is emitted for it
    /// before this returns, and PairedDevice::evicted names it. `inUse`: ids with an open connection, evicted only when all have one.
    /// Errors (nothing changed): kErrDeviceName, kErrUnavailable, kErrStorage, storage::kErrTransient (file busy: try again shortly,
    /// ruling 7).
    common::Result<PairedDevice> addDevice(const QString& name, const QSet<QString>& inUse = QSet<QString>());
    /// What addDevice(…, inUse) would evict now; empty while there is room. Errors: kErrUnavailable, storage::kErrTransient.
    common::Result<std::optional<DeviceInfo>> evictionCandidate(const QSet<QString>& inUse);
    /// The device whose token this is; it becomes the most recently used one. Errors: kErrAuthFailed (unknown, malformed or revoked:
    /// indistinguishable on purpose), kErrUnavailable.
    common::Result<DeviceInfo> resumeDevice(const QString& token);
    /// Sorted by the time of pairing (by id when equal), so the list does not move when a phone reconnects.
    QVector<DeviceInfo> devices();
    /// Removes a device (wall revoke, or device.forget). Errors: kErrDeviceUnknown, kErrUnavailable, kErrStorage, storage::kErrTransient.
    common::Status revokeDevice(const QString& deviceId);

    /// The validator handed to core/storage for secrets.json (also used by tests).
    static storage::Verdict judge(const QByteArray& bytes);

    /// Ruling 7: ms until retryIfDue() re-reads a locked/unreadable file (0 = due, -1 = nothing pending).
    std::int64_t retryDueInMs() const;
    /// The scheduled retry: one read, no pause, when due. True when the store is usable afterwards.
    bool retryIfDue();
    static constexpr std::int64_t kRetryInitialMs = 1000;
    static constexpr std::int64_t kRetryMaxMs = 60000;

signals:
    void pinStateChanged(bool pinSet);
    void devicesChanged();
    /// Emitted for each removed device (revoked or evicted); the server closes its connections in the same turn.
    void deviceRemoved(const QString& deviceId);

private:
    friend class UsbPinReset;
    /// See the file comment ("forgotten-PIN reset"). Errors: the save or the removal failed (nothing of the reset state may be on the disk
    /// then; try again), or load() afterwards failed.
    common::Status resetPinFromUsb();

    struct Model {
        std::optional<PinHash> pin;
        AttemptLog attempts;
        QVector<DeviceRecord> devices;  ///< least recently used first (device_tokens.h)
        std::int64_t seq = 0;  ///< +1 on every write (lets saveRotated() write the same state twice)
    };
    enum class LoadState { NotLoaded, Ready, Retryable, Broken };

    static std::optional<Model> parse(const QByteArray& bytes, int* schemaOut);
    static QByteArray serialize(const Model& model);

    bool ensureLoaded();
    /// One durable write (seq + 1), no retry pause. Error code: storage.transient for a lock, else security.storage.
    common::Status writeOnce(const Model& next);
    /// writeOnce() and then the same state again, so last-good holds this state too (ruling 8: every save).
    common::Status save(const Model& next);
    /// Same as save() (kept for the call sites that change the PIN or the device list).
    common::Status saveRotated(const Model& next);
    PinResult unavailable() const;
    /// One counted attempt against the stored PIN (store must be Ready with a PIN).
    PinResult attempt(const QString& pin);
    /// Before any PIN is looked at: the lockout, and a failure that is not on the disk yet. Empty: go on. Store Ready with a PIN.
    std::optional<PinResult> admit(std::int64_t now);
    /// After the PIN was looked at: clears or counts, and saves.
    PinResult settle(bool matched, std::int64_t now);
    /// Begin of a change: the checks before any PIN is looked at, and the job. `takePlace`: the async way (one at a time, ticket).
    PinChangeStart prepareChange(bool clear, const QString& newPin, bool takePlace);
    /// End of a change, after the ticket was checked: counts the current PIN and saves the new state.
    PinResult completeChange(const PinChangeJob& job, bool currentMatched, const common::Result<PinHash>* newHash);
    /// The one place of checks and changes is taken (Busy), see the file comment.
    bool placeTaken(std::int64_t now) const;

    storage::DurableFiles& files_;
    QString path_;
    const common::Clock& osClock_;
    RandomSource& random_;
    SecretsOptions options_;
    LoadState state_ = LoadState::NotLoaded;
    std::string unavailableCode_;
    Model model_;
    /// model_.attempts holds a failure the disk does not: nothing is checked before it is saved (see the file comment).
    bool attemptsUnsaved_ = false;
    /// The ticket of the check between begin and finish. reset() makes that check stale.
    std::weak_ptr<const int> runningCheck_;
    std::int64_t checkStartedAtMs_ = 0;
    QHash<QString, std::int64_t> lastSeenOnDisk_;
    QVector<QString> orderOnDisk_;
    QSet<QString> resumedThisRun_;
    std::int64_t lastLoadAtMs_ = 0;
    std::int64_t retryDelayMs_ = 0;
};

}  // namespace mithnah::security
