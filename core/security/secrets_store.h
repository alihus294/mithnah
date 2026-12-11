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
// Fail closed (CONVENTIONS section 3): only a MISSING file means "no PIN". Every change of the PIN or of the device list is written
// twice ("seq" differs), so <p>.last-good always holds the current PIN and device list too: a corrupt main then falls back to the same state, never
// to "no PIN", an old PIN or a revoked device. (The attempt log is written once per attempt: a corrupt main can fall back to a log
// one attempt shorter. Whoever can corrupt the file can also delete it, which is the forgotten-PIN path anyway.) A file that is corrupt with no intact last-good copy,
// unreadable, or written by a newer version makes the store Unavailable: every PIN gate is denied, no device can pair or resume,
// and nothing is written. A transient/IO read error is retried on the next call; a corrupt or newer file stays Unavailable until
// the forgotten-PIN reset (USB marker + wall confirmation, a later phase) replaces it.
//
// PIN gates are synchronous (no async verification: defect C4). Each attempt is counted BEFORE PBKDF2 runs and persisted first, so
// cutting the power during the check cannot hide a wrong guess; a correct PIN then clears the log. If that first write fails the
// attempt is denied (kErrStorage). Lockout check happens before PBKDF2, so a locked-out guess costs no CPU and reveals nothing.
//
// Main thread only (CONVENTIONS section 6). Signals carry no secret.
#pragma once

#include <QObject>
#include <QHash>
#include <QString>
#include <QVector>

#include <cstdint>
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
    Unavailable,  ///< store unavailable (see file comment)
    StorageError, ///< the attempt or the change could not be saved: denied, nothing changed
};

struct PinResult {
    PinOutcome outcome = PinOutcome::Unavailable;
    std::int64_t retryAfterMs = 0;  ///< Locked (or Wrong that just caused the lockout): wait this long
    int attemptsLeft = 0;           ///< attempts left before the lockout
    std::string code;               ///< error code from pin.h, empty when Granted
    bool granted() const { return outcome == PinOutcome::Granted; }
};

struct SecretsOptions {
    int pinIterations = kPinIterations;  ///< for new hashes; tests lower it
};

/// The result of pairing: the record's public info and the ONE copy of the token, to be sent in auth.paired and then dropped.
struct PairedDevice {
    DeviceInfo info;
    QString token;
};

class SecretsStore : public QObject {
    Q_OBJECT
public:
    SecretsStore(storage::DurableFiles& files, QString path, const common::Clock& clock, RandomSource& random,
                 SecretsOptions options = SecretsOptions(), QObject* parent = nullptr);

    /// Reads secrets.json. Missing file -> empty store (NotSet, no devices). Otherwise see the file comment.
    common::Status load();

    PinState pinState();
    /// The PIN gate. NotSet -> Granted without counting anything; Set -> one counted attempt; Unavailable -> denied.
    PinResult authorize(const QString& pin);
    /// Sets or changes the PIN. When a PIN is set, `currentPin` must pass authorize() (counted); when none is set it is ignored.
    PinResult setPin(const QString& newPin, const QString& currentPin);
    /// Removes the PIN; `currentPin` must pass authorize() (counted).
    PinResult clearPin(const QString& currentPin);
    /// How long the lockout still lasts (0 = none). Not an attempt.
    std::int64_t pinLockedForMs();

    /// Pairs a new device. Errors: kErrDeviceName, kErrDeviceLimit (after expired records are pruned), kErrUnavailable, kErrStorage.
    common::Result<PairedDevice> addDevice(const QString& name);
    /// The device whose token this is (and slides its expiry). Errors: kErrAuthFailed (unknown, malformed, revoked or expired:
    /// indistinguishable on purpose), kErrUnavailable.
    common::Result<DeviceInfo> resumeDevice(const QString& token);
    QVector<DeviceInfo> devices();
    /// Removes a device (wall revoke, or device.forget). Errors: kErrDeviceUnknown, kErrUnavailable, kErrStorage.
    common::Status revokeDevice(const QString& deviceId);
    /// Removes expired devices now (the server also calls this periodically); returns their ids.
    common::Result<QVector<QString>> pruneExpiredDevices();

    /// The validator handed to core/storage for secrets.json (also used by tests).
    static storage::Verdict judge(const QByteArray& bytes);

signals:
    void pinStateChanged(bool pinSet);
    void devicesChanged();
    /// Emitted for each removed device (revoked or expired); the server closes its connections in the same turn.
    void deviceRemoved(const QString& deviceId);

private:
    struct Model {
        std::optional<PinHash> pin;
        AttemptLog attempts;
        QVector<DeviceRecord> devices;
        std::int64_t seq = 0;  ///< +1 on every write (lets saveRotated() write the same state twice)
    };
    enum class LoadState { NotLoaded, Ready, Retryable, Broken };

    static std::optional<Model> parse(const QByteArray& bytes, int* schemaOut);
    static QByteArray serialize(const Model& model);

    bool ensureLoaded();
    common::Status save(const Model& next);
    /// save() and then the same bytes again, so last-good holds this state too (PIN set/clear, device added/removed).
    common::Status saveRotated(const Model& next);
    PinResult unavailable() const;
    /// One counted attempt against the stored PIN (store must be Ready with a PIN).
    PinResult attempt(const QString& pin);
    common::Status pruneInto(Model& next, QVector<QString>& removed);
    void emitRemoved(const QVector<QString>& removed);

    storage::DurableFiles& files_;
    QString path_;
    const common::Clock& clock_;
    RandomSource& random_;
    SecretsOptions options_;
    LoadState state_ = LoadState::NotLoaded;
    std::string unavailableCode_;
    Model model_;
    QHash<QString, std::int64_t> lastSeenOnDisk_;
};

}  // namespace mithnah::security
