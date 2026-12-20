#include "security/secrets_store.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QSet>

#include <algorithm>
#include <utility>

namespace mithnah::security {

namespace {

Q_LOGGING_CATEGORY(lcSecurity, "mithnah.security")

constexpr double kMaxSafeInteger = 9007199254740992.0;  // 2^53: every ms value round-trips through a JSON double

const QString kKeySchema = QStringLiteral("schema");
const QString kKeyPin = QStringLiteral("pin");
const QString kKeyFailures = QStringLiteral("pinFailuresUtcMs");
const QString kKeyDevices = QStringLiteral("devices");
const QString kKdfName = QStringLiteral("pbkdf2-hmac-sha256");

/// Base64 that decodes to exactly `size` bytes and re-encodes to the same text (QByteArray::fromBase64 alone is lenient).
std::optional<QByteArray> strictBase64(const QJsonValue& v, int size) {
    if (!v.isString()) return std::nullopt;
    const QByteArray text = v.toString().toLatin1();
    const QByteArray raw = QByteArray::fromBase64(text);
    if (raw.size() != size || raw.toBase64() != text) return std::nullopt;
    return raw;
}

std::optional<std::int64_t> msValue(const QJsonValue& v) {
    if (!v.isDouble()) return std::nullopt;
    const double d = v.toDouble();
    if (!(d >= 0.0 && d <= kMaxSafeInteger)) return std::nullopt;
    const auto i = static_cast<std::int64_t>(d);
    if (static_cast<double>(i) != d) return std::nullopt;
    return i;
}

bool onlyKeys(const QJsonObject& o, std::initializer_list<const char*> allowed) {
    for (auto it = o.begin(); it != o.end(); ++it) {
        bool known = false;
        for (const char* k : allowed) known = known || it.key() == QLatin1String(k);
        if (!known) return false;
    }
    return true;
}

std::int64_t nowMs(const common::Clock& osClock) { return osClock.nowUtc().ms; }

// Ruling 7 (phase 4-6): every storage call of this store is one try with no pause, so no gate call blocks the UI thread on a locked
// secrets.json (DurableFiles' default would sleep up to 750 ms per read). A lock fails the call at once ("busy, try again shortly");
// the store stays Retryable and the next gate call, or retryIfDue(), tries again.
storage::RetryPolicy noWait() { return storage::RetryPolicy::noWait(); }

/// The code a caller shows for a failed write: the friendly "busy, try again shortly" for a lock, else security.storage.
const char* writeFailureCode(const std::string& storageCode) {
    return storageCode == storage::kErrTransient ? storage::kErrTransient : kErrStorage;
}

PinResult outcome(PinOutcome o, const char* code) {
    PinResult r;
    r.outcome = o;
    r.code = code;
    return r;
}

PinResult granted() {
    PinResult r = outcome(PinOutcome::Granted, "");
    r.attemptsLeft = kPinMaxFailures;
    return r;
}

}  // namespace

SecretsStore::SecretsStore(storage::DurableFiles& files, QString path, const common::Clock& osClock, RandomSource& random,
                           SecretsOptions options, QObject* parent)
    : QObject(parent), files_(files), path_(std::move(path)), osClock_(osClock), random_(random), options_(options) {}

// --- file format --------------------------------------------------------------------------------------------------------------

std::optional<SecretsStore::Model> SecretsStore::parse(const QByteArray& bytes, int* schemaOut) {
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return std::nullopt;
    const QJsonObject root = doc.object();
    const QJsonValue schemaValue = root.value(kKeySchema);
    if (!schemaValue.isDouble()) return std::nullopt;
    const double schema = schemaValue.toDouble();
    // Range first: a float-to-int cast of an out-of-range value is undefined behaviour ("schema":1e300). Any whole number above
    // ours is a newer version (KeepUntouched); a fraction, zero, negative or non-finite value is damage.
    if (!(schema >= 1 && schema <= kMaxSafeInteger) || schema != static_cast<double>(static_cast<std::int64_t>(schema))) {
        return std::nullopt;
    }
    if (schemaOut) *schemaOut = schema > kSecretsSchema ? kSecretsSchema + 1 : static_cast<int>(schema);
    if (schema != kSecretsSchema) return std::nullopt;
    if (!onlyKeys(root, {"schema", "seq", "pin", "pinFailuresUtcMs", "devices"})) return std::nullopt;

    Model m;
    if (root.contains(QStringLiteral("seq"))) {
        const std::optional<std::int64_t> seq = msValue(root.value(QStringLiteral("seq")));
        if (!seq) return std::nullopt;
        m.seq = *seq;
    }
    if (root.contains(kKeyPin)) {
        const QJsonValue pv = root.value(kKeyPin);
        if (!pv.isObject()) return std::nullopt;
        const QJsonObject p = pv.toObject();
        if (!onlyKeys(p, {"kdf", "iterations", "salt", "hash"})) return std::nullopt;
        if (p.value(QStringLiteral("kdf")).toString() != kKdfName) return std::nullopt;
        const QJsonValue it = p.value(QStringLiteral("iterations"));
        if (!it.isDouble()) return std::nullopt;
        const double iterations = it.toDouble();
        if (!(iterations >= kPinMinIterations && iterations <= kPinMaxIterations) ||
            iterations != static_cast<double>(static_cast<int>(iterations))) {
            return std::nullopt;
        }
        const std::optional<QByteArray> salt = strictBase64(p.value(QStringLiteral("salt")), kPinSaltBytes);
        const std::optional<QByteArray> hash = strictBase64(p.value(QStringLiteral("hash")), kPinHashBytes);
        if (!salt || !hash) return std::nullopt;
        m.pin = PinHash{static_cast<int>(iterations), *salt, *hash};
    }
    if (root.contains(kKeyFailures)) {
        const QJsonValue fv = root.value(kKeyFailures);
        if (!fv.isArray()) return std::nullopt;
        const QJsonArray fa = fv.toArray();
        if (fa.size() > kPinMaxFailures) return std::nullopt;
        for (const QJsonValue& v : fa) {
            const std::optional<std::int64_t> t = msValue(v);
            if (!t) return std::nullopt;
            m.attempts.failuresUtcMs.append(*t);
        }
    }
    if (root.contains(kKeyDevices)) {
        const QJsonValue dv = root.value(kKeyDevices);
        if (!dv.isArray()) return std::nullopt;
        const QJsonArray da = dv.toArray();
        if (da.size() > kMaxDevices) return std::nullopt;
        QSet<QString> ids;
        QSet<QByteArray> hashes;
        for (const QJsonValue& v : da) {
            if (!v.isObject()) return std::nullopt;
            const QJsonObject o = v.toObject();
            if (!onlyKeys(o, {"id", "name", "tokenSha256", "createdAtUtcMs", "lastSeenUtcMs"})) return std::nullopt;
            DeviceRecord d;
            d.id = o.value(QStringLiteral("id")).toString();
            d.name = o.value(QStringLiteral("name")).toString();
            const std::optional<QByteArray> h = strictBase64(o.value(QStringLiteral("tokenSha256")), 32);
            const std::optional<std::int64_t> created = msValue(o.value(QStringLiteral("createdAtUtcMs")));
            const std::optional<std::int64_t> seen = msValue(o.value(QStringLiteral("lastSeenUtcMs")));
            if (!isValidDeviceId(d.id) || !isValidDeviceName(d.name) || !h || !created || !seen) return std::nullopt;
            if (ids.contains(d.id) || hashes.contains(*h)) return std::nullopt;
            ids.insert(d.id);
            hashes.insert(*h);
            d.tokenSha256 = *h;
            d.createdAtUtcMs = *created;
            d.lastSeenUtcMs = *seen;
            m.devices.append(d);
        }
    }
    return m;
}

storage::Verdict SecretsStore::judge(const QByteArray& bytes) {
    int schema = 0;
    if (parse(bytes, &schema)) return storage::Verdict::Intact;
    return schema > kSecretsSchema ? storage::Verdict::KeepUntouched : storage::Verdict::Corrupt;
}

QByteArray SecretsStore::serialize(const Model& m) {
    QJsonObject root;
    root.insert(kKeySchema, kSecretsSchema);
    root.insert(QStringLiteral("seq"), static_cast<double>(m.seq));
    if (m.pin) {
        QJsonObject p;
        p.insert(QStringLiteral("kdf"), kKdfName);
        p.insert(QStringLiteral("iterations"), m.pin->iterations);
        p.insert(QStringLiteral("salt"), QString::fromLatin1(m.pin->salt.toBase64()));
        p.insert(QStringLiteral("hash"), QString::fromLatin1(m.pin->hash.toBase64()));
        root.insert(kKeyPin, p);
    }
    QJsonArray failures;
    for (std::int64_t t : m.attempts.failuresUtcMs) failures.append(static_cast<double>(t));
    root.insert(kKeyFailures, failures);
    QJsonArray devices;
    for (const DeviceRecord& d : m.devices) {
        QJsonObject o;
        o.insert(QStringLiteral("id"), d.id);
        o.insert(QStringLiteral("name"), d.name);
        o.insert(QStringLiteral("tokenSha256"), QString::fromLatin1(d.tokenSha256.toBase64()));
        o.insert(QStringLiteral("createdAtUtcMs"), static_cast<double>(d.createdAtUtcMs));
        o.insert(QStringLiteral("lastSeenUtcMs"), static_cast<double>(d.lastSeenUtcMs));
        devices.append(o);
    }
    root.insert(kKeyDevices, devices);
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

// --- loading and saving -------------------------------------------------------------------------------------------------------

common::Status SecretsStore::load() {
    storage::ReadOptions opts;
    opts.retry = noWait();  // ruling 7; and never serveDegraded: authorisation never rests on a copy that may be stale
    lastLoadAtMs_ = nowMs(osClock_);
    runningCheck_.reset();  // its hash belongs to the file as it was read before
    const common::Result<storage::DurableRead> r = files_.readDurable(path_, &SecretsStore::judge, opts);
    if (!r.ok()) {
        const std::string& code = r.error().code;
        if (code == storage::kErrNotFound) {
            model_ = Model();
            lastSeenOnDisk_.clear();
            orderOnDisk_.clear();
            state_ = LoadState::Ready;
            qCInfo(lcSecurity).noquote().nospace() << "event=secrets.load result=missing";
            return common::Status();
        }
        // Transient and other I/O errors may pass; a file with no intact copy will not.
        if (code == storage::kErrCorrupt) {
            state_ = LoadState::Broken;
            unavailableCode_ = kErrUnavailable;
        } else {
            // Ruling 7: fail closed with the friendly "busy, try again shortly" (storage.transient), retry scheduled.
            retryDelayMs_ = state_ == LoadState::Retryable ? std::min<std::int64_t>(kRetryMaxMs, retryDelayMs_ * 2) : kRetryInitialMs;
            state_ = LoadState::Retryable;
            unavailableCode_ = storage::kErrTransient;
        }
        qCWarning(lcSecurity).noquote().nospace() << "event=secrets.load result=unavailable reason=" << code.c_str();
        return common::Error{kErrUnavailable, "secrets.json unavailable: " + code};
    }
    if (r.value().readOnly) {
        state_ = LoadState::Broken;
        unavailableCode_ = kErrReadOnly;
        qCWarning(lcSecurity).noquote().nospace() << "event=secrets.load result=read_only";
        return common::Error{kErrReadOnly, "secrets.json was written by a newer version"};
    }
    std::optional<Model> m = parse(r.value().bytes, nullptr);
    if (!m) {  // cannot happen: the validator judged these bytes Intact
        state_ = LoadState::Broken;
        unavailableCode_ = kErrUnavailable;
        return common::Error{kErrUnavailable, "secrets.json failed to parse after validation"};
    }
    model_ = *m;
    lastSeenOnDisk_.clear();
    orderOnDisk_.clear();
    for (const DeviceRecord& d : model_.devices) {
        lastSeenOnDisk_.insert(d.id, d.lastSeenUtcMs);
        orderOnDisk_.append(d.id);
    }
    state_ = LoadState::Ready;
    qCInfo(lcSecurity).noquote().nospace() << "event=secrets.load result=ok source=" 
                                               << (r.value().source == storage::Copy::Main ? "main" : "last_good")
                                               << " pin_set=" << model_.pin.has_value() << " devices=" << model_.devices.size();
    return common::Status();
}

bool SecretsStore::ensureLoaded() {
    if (state_ == LoadState::Ready) return true;
    if (state_ == LoadState::Broken) return false;
    return load().ok();  // NotLoaded / Retryable: one try, no pause (ruling 7)
}

std::int64_t SecretsStore::retryDueInMs() const {
    if (state_ != LoadState::Retryable) return -1;
    const std::int64_t now = nowMs(osClock_);
    if (now < lastLoadAtMs_) return 0;  // clock went back
    return std::max<std::int64_t>(0, lastLoadAtMs_ + retryDelayMs_ - now);
}

bool SecretsStore::retryIfDue() {
    if (retryDueInMs() != 0) return false;
    return load().ok();
}

common::Status SecretsStore::writeOnce(const Model& nextIn) {
    Model next = nextIn;
    next.seq = model_.seq + 1;
    const common::Status s = files_.writeDurable(path_, serialize(next), &SecretsStore::judge, noWait());
    if (!s.ok()) {
        qCWarning(lcSecurity).noquote().nospace() << "event=secrets.write result=failed reason=" << s.error().code.c_str();
        return common::Error{writeFailureCode(s.error().code), "secrets.json write failed: " + s.error().code};
    }
    model_ = next;
    attemptsUnsaved_ = false;  // every model saved carries the current attempt log
    lastSeenOnDisk_.clear();
    orderOnDisk_.clear();
    for (const DeviceRecord& d : model_.devices) {
        lastSeenOnDisk_.insert(d.id, d.lastSeenUtcMs);
        orderOnDisk_.append(d.id);
    }
    return common::Status();
}

common::Status SecretsStore::save(const Model& next) {
    const common::Status s = writeOnce(next);
    if (!s.ok()) return s;
    // Ruling 8: every successful save also refreshes <p>.last-good. The same state is written once more (only "seq" differs;
    // storage skips byte-identical writes), and storage copies the new main into last-good before replacing it. A later corrupt
    // main then falls back to THIS state (PIN, attempt log, devices), never to the one before it ("no PIN", the old PIN, a revoked
    // device, an attempt log one guess shorter). If this second write fails the change still stands; last-good lags one step until
    // the next successful save, and the failure is logged.
    const common::Status again = writeOnce(model_);
    if (!again.ok()) qCWarning(lcSecurity).noquote().nospace() << "event=secrets.rotate result=failed";
    return common::Status();
}

common::Status SecretsStore::saveRotated(const Model& next) { return save(next); }

std::string SecretsStore::unavailableCode() const {
    if (state_ == LoadState::Ready) return std::string();
    return unavailableCode_.empty() ? std::string(kErrUnavailable) : unavailableCode_;
}

PinResult SecretsStore::unavailable() const { return outcome(PinOutcome::Unavailable, unavailableCode().c_str()); }

// --- PIN ------------------------------------------------------------------------------------------------------------------------

PinState SecretsStore::pinState() {
    if (!ensureLoaded()) return PinState::Unavailable;
    return model_.pin ? PinState::Set : PinState::NotSet;
}

// The lockout runs on the raw clock of this PC and must never get the corrected time: the wall's time question opens without the PIN, so anybody
// at the wall with a phone set 15 minutes ahead could end a lockout by confirming that time (ruling 621). Setting Windows' own clock takes the
// unlocked PC (rate_limit.h). The same holds for every nowMs(osClock_) of this file that reaches admit() or settle().
std::int64_t SecretsStore::pinLockedForMs() {
    if (!ensureLoaded()) return 0;
    AttemptLog log = model_.attempts;
    const std::int64_t now = nowMs(osClock_);
    normalizeAttempts(log, now);
    return lockedForMs(log, now);
}

PinResult SecretsStore::attempt(const QString& pin) {
    const std::int64_t now = nowMs(osClock_);
    if (const std::optional<PinResult> denied = admit(now)) return *denied;
    return settle(pinMatches(pin, *model_.pin), now);
}

bool SecretsStore::placeTaken(std::int64_t now) const {
    const std::int64_t age = now - checkStartedAtMs_;
    // A negative age is a clock set back: it must not keep the place taken until the clock has caught up.
    return !runningCheck_.expired() && age >= 0 && age < kPinCheckMaxMs;
}

PinCheckStart SecretsStore::beginPinCheck() {
    PinCheckStart out;
    if (!ensureLoaded()) {
        out.immediate = unavailable();
        return out;
    }
    if (!model_.pin) {
        out.immediate = granted();
        return out;
    }
    const std::int64_t now = nowMs(osClock_);
    if (placeTaken(now)) {
        qCInfo(lcSecurity).noquote().nospace() << "event=pin.check result=busy";
        out.immediate = outcome(PinOutcome::Busy, kErrPinCheckBusy);
        return out;
    }
    out.immediate = admit(now);
    if (out.immediate) return out;
    PinCheckJob job{*model_.pin, std::make_shared<const int>(0)};
    runningCheck_ = job.ticket;
    checkStartedAtMs_ = now;
    out.job = std::move(job);
    return out;
}

PinResult SecretsStore::finishPinCheck(const PinCheckJob& job, bool matched) {
    const auto tryAgain = [] {
        qCInfo(lcSecurity).noquote().nospace() << "event=pin.check result=stale";
        return outcome(PinOutcome::TryAgain, kErrPinCheckStale);
    };
    if (!job.ticket || runningCheck_.lock() != job.ticket) return tryAgain();
    runningCheck_.reset();
    // Once more: another check may have left a failure that is not on the disk, and a clock set back can bring a lockout back.
    const std::int64_t now = nowMs(osClock_);
    if (const std::optional<PinResult> denied = admit(now)) return denied->outcome == PinOutcome::Locked ? tryAgain() : *denied;
    return settle(matched, now);
}

std::optional<PinResult> SecretsStore::admit(std::int64_t now) {
    Model next = model_;
    const bool reanchored = normalizeAttempts(next.attempts, now);
    const std::int64_t wait = lockedForMs(next.attempts, now);
    if (wait > 0) {
        // Persist a rollback re-anchoring, so a restart (with the clock still behind) does not start a new full window, and a
        // failure that could not be saved when it happened. Best effort: the attempt is refused anyway.
        if (!(reanchored || attemptsUnsaved_) || !save(next).ok()) model_.attempts = next.attempts;
        PinResult r = outcome(PinOutcome::Locked, kErrPinLocked);
        r.retryAfterMs = wait;
        qCInfo(lcSecurity).noquote().nospace() << "event=pin.attempt result=locked retry_after_ms=" << wait;
        return r;
    }
    if (attemptsUnsaved_) {
        // An earlier wrong guess is not on the disk yet. Without this, a disk that refuses writes plus restarts would give
        // uncounted guesses. The PIN is not looked at, so this denial is not an attempt and is not counted.
        const common::Status caughtUp = save(next);
        if (!caughtUp.ok()) {
            qCWarning(lcSecurity).noquote().nospace() << "event=pin.attempt result=denied reason=storage";
            return outcome(PinOutcome::StorageError, caughtUp.error().code.c_str());
        }
    }
    return std::nullopt;
}

PinResult SecretsStore::settle(bool matched, std::int64_t now) {
    if (matched) {
        // The log is cleared when it holds anything at all, failures older than the window included: a clock that jumps back would
        // make them count again. If that cannot be saved the gate still opens; the file then counts too many, never too few.
        if (!model_.attempts.failuresUtcMs.isEmpty()) {
            Model cleared = model_;
            cleared.attempts.failuresUtcMs.clear();
            if (!save(cleared).ok()) model_.attempts.failuresUtcMs.clear();
        }
        qCInfo(lcSecurity).noquote().nospace() << "event=pin.attempt result=granted";
        return granted();
    }
    // Wrong: the caller hears it only after the failure is durable.
    Model next = model_;
    recordFailure(next.attempts, now);
    if (lockedForMs(next.attempts, now) > 0) runningCheck_.reset();  // a lockout ends the check that is running beside this one
    const common::Status counted = save(next);
    if (!counted.ok()) {
        model_.attempts = next.attempts;
        attemptsUnsaved_ = true;
        qCWarning(lcSecurity).noquote().nospace() << "event=pin.attempt result=denied reason=storage";
        return outcome(PinOutcome::StorageError, counted.error().code.c_str());
    }
    PinResult r = outcome(PinOutcome::Wrong, kErrPinWrong);
    r.attemptsLeft = attemptsLeft(model_.attempts);
    r.retryAfterMs = lockedForMs(model_.attempts, now);
    qCInfo(lcSecurity).noquote().nospace() << "event=pin.attempt result=wrong attempts_left=" << r.attemptsLeft;
    return r;
}

PinResult SecretsStore::authorize(const QString& pin) {
    if (!ensureLoaded()) return unavailable();
    if (!model_.pin) return granted();
    return attempt(pin);
}

PinResult SecretsStore::setPin(const QString& newPin, const QString& currentPin) {
    const PinChangeStart s = prepareChange(false, newPin, false);
    if (s.immediate) return *s.immediate;
    const bool matched = s.job->current && pinMatches(currentPin, *s.job->current);
    const common::Result<PinHash> h = makePinHash(newPin, s.job->salt, s.job->iterations);
    return completeChange(*s.job, matched, &h);
}

PinResult SecretsStore::clearPin(const QString& currentPin) {
    const PinChangeStart s = prepareChange(true, QString(), false);
    if (s.immediate) return *s.immediate;
    return completeChange(*s.job, pinMatches(currentPin, *s.job->current), nullptr);
}

PinChangeStart SecretsStore::beginSetPin(const QString& newPin) { return prepareChange(false, newPin, true); }

PinChangeStart SecretsStore::beginClearPin() { return prepareChange(true, QString(), true); }

PinChangeStart SecretsStore::prepareChange(bool clear, const QString& newPin, bool takePlace) {
    PinChangeStart out;
    if (!ensureLoaded()) {
        out.immediate = unavailable();
        return out;
    }
    if (clear && !model_.pin) {
        out.immediate = outcome(PinOutcome::NotSet, kErrPinNotSet);
        return out;
    }
    if (!clear && !isValidPinFormat(newPin)) {
        out.immediate = outcome(PinOutcome::BadFormat, kErrPinFormat);
        return out;
    }
    const std::int64_t now = nowMs(osClock_);
    if (takePlace && placeTaken(now)) {
        qCInfo(lcSecurity).noquote().nospace() << "event=pin.change result=busy";
        out.immediate = outcome(PinOutcome::Busy, kErrPinCheckBusy);
        return out;
    }
    if (model_.pin) {
        out.immediate = admit(now);  // a lockout costs no PBKDF2
        if (out.immediate) return out;
    }
    PinChangeJob job;
    job.current = model_.pin;
    job.clear = clear;
    if (!clear) {
        job.salt = random_.bytes(kPinSaltBytes);
        job.iterations = options_.pinIterations;
    }
    if (takePlace) {
        job.ticket = std::make_shared<const int>(0);
        runningCheck_ = job.ticket;
        checkStartedAtMs_ = now;
    }
    out.job = std::move(job);
    return out;
}

PinResult SecretsStore::commitPin(const PinChangeJob& job, bool currentMatched, const common::Result<PinHash>& newHash) {
    if (job.clear) return outcome(PinOutcome::StorageError, kErrInternal);
    if (!job.ticket || runningCheck_.lock() != job.ticket) {
        qCInfo(lcSecurity).noquote().nospace() << "event=pin.change result=stale";
        return outcome(PinOutcome::TryAgain, kErrPinCheckStale);
    }
    runningCheck_.reset();
    return completeChange(job, currentMatched, &newHash);
}

PinResult SecretsStore::commitClearPin(const PinChangeJob& job, bool currentMatched) {
    if (!job.ticket || runningCheck_.lock() != job.ticket) {
        qCInfo(lcSecurity).noquote().nospace() << "event=pin.change result=stale";
        return outcome(PinOutcome::TryAgain, kErrPinCheckStale);
    }
    runningCheck_.reset();
    return completeChange(job, currentMatched, nullptr);
}

PinResult SecretsStore::completeChange(const PinChangeJob& job, bool currentMatched, const common::Result<PinHash>* newHash) {
    const auto tryAgain = [] {
        qCInfo(lcSecurity).noquote().nospace() << "event=pin.change result=stale";
        return outcome(PinOutcome::TryAgain, kErrPinCheckStale);
    };
    // A PIN set, changed or removed since begin needs no check here: each of them ends the ticket (runningCheck_.reset(), load()).
    if (!job.clear) {
        // Before anything is counted, as setPin() always did: a new PIN of the wrong format costs no attempt. A set job given to
        // commitClearPin has no hash and is refused here too.
        if (!newHash) return outcome(PinOutcome::StorageError, kErrInternal);
        if (!newHash->ok() && newHash->error().code == kErrPinFormat) return outcome(PinOutcome::BadFormat, kErrPinFormat);
        if (!newHash->ok() || newHash->value().salt != job.salt || newHash->value().iterations != job.iterations ||
            !isWellFormed(newHash->value())) {
            return outcome(PinOutcome::StorageError, kErrInternal);
        }
    }
    PinResult gate = granted();
    if (job.current) {
        // Once more, as in finishPinCheck: another check may have left a failure that is not on the disk, or the clock went back.
        const std::int64_t now = nowMs(osClock_);
        if (const std::optional<PinResult> denied = admit(now)) return denied->outcome == PinOutcome::Locked ? tryAgain() : *denied;
        gate = settle(currentMatched, now);
        if (!gate.granted()) return gate;
    }
    const bool hadPin = model_.pin.has_value();
    Model next = model_;
    if (job.clear) next.pin.reset();
    else next.pin = newHash->value();
    next.attempts.failuresUtcMs.clear();
    const common::Status saved = saveRotated(next);
    if (!saved.ok()) return outcome(PinOutcome::StorageError, saved.error().code.c_str());
    runningCheck_.reset();  // it compares with the old PIN
    if (job.clear) {
        qCInfo(lcSecurity).noquote().nospace() << "event=pin.clear result=ok";
        emit pinStateChanged(false);
        return gate;
    }
    qCInfo(lcSecurity).noquote().nospace() << "event=pin.set result=ok changed=" << hadPin;
    if (!hadPin) emit pinStateChanged(true);
    return granted();
}

// --- forgotten-PIN reset (rulings 76 and 132) -----------------------------------------------------------------------------------

common::Status SecretsStore::resetPinFromUsb() {
    const bool usable = ensureLoaded();
    const bool hadDevices = !model_.devices.isEmpty();
    if (usable) {
        Model next = model_;
        next.pin.reset();
        next.attempts.failuresUtcMs.clear();
        next.seq = model_.seq + 1;
        QString issue;
        // Skip: a stuck last-good must not stop the reset (it is the way out of a lockout). Main is replaced atomically.
        common::Status s = files_.writeDurable(path_, serialize(next), &SecretsStore::judge, noWait(), storage::StuckLastGood::Skip, &issue);
        if (!s) {
            qCWarning(lcSecurity).noquote().nospace() << "event=pin.usb_reset result=failed step=save reason=" << s.error().code.c_str();
            return common::Error{writeFailureCode(s.error().code), "secrets.json reset could not be saved: " + s.error().code};
        }
        // Once more, so last-good holds the reset state too; one that still cannot be replaced is removed, never left with the old PIN.
        Model again = next;
        again.seq = next.seq + 1;
        issue.clear();
        s = files_.writeDurable(path_, serialize(again), &SecretsStore::judge, noWait(), storage::StuckLastGood::Skip, &issue);
        if (!s || !issue.isEmpty()) {
            const common::Status removed = files_.removeCopies(path_, false);
            qCWarning(lcSecurity).noquote().nospace() << "event=pin.usb_reset step=last_good result=" << (removed ? "removed" : "stuck")
                                                      << " reason=" << (s ? issue : QString::fromStdString(s.error().code));
        }
    } else {
        const common::Status s = files_.removeCopies(path_, true);
        if (!s) {
            qCWarning(lcSecurity).noquote().nospace() << "event=pin.usb_reset result=failed step=remove reason=" << s.error().code.c_str();
            return common::Error{writeFailureCode(s.error().code), "secrets.json could not be removed: " + s.error().code};
        }
    }
    const common::Status loaded = load();
    qCInfo(lcSecurity).noquote().nospace() << "event=pin.usb_reset result=" << (loaded ? "ok" : "load_failed") << " kept_devices=" << usable;
    if (!loaded) return loaded;
    emit pinStateChanged(false);
    if (!usable && hadDevices) emit devicesChanged();
    return common::Status();
}

// --- devices --------------------------------------------------------------------------------------------------------------------

common::Result<std::optional<DeviceInfo>> SecretsStore::evictionCandidate(const QSet<QString>& inUse) {
    if (!ensureLoaded()) return common::Error{unavailableCode_, "secrets unavailable"};
    const std::optional<int> index = deviceToEvict(model_.devices, inUse);
    return index ? std::optional<DeviceInfo>(publicInfo(model_.devices.at(*index))) : std::nullopt;
}

common::Result<PairedDevice> SecretsStore::addDevice(const QString& name, const QSet<QString>& inUse) {
    if (!ensureLoaded()) return common::Error{unavailableCode_, "secrets unavailable"};
    if (!isValidDeviceName(name)) return common::Error{kErrDeviceName, "device name is not valid wall text of 1-40 chars"};
    Model next = model_;
    std::optional<DeviceInfo> evicted;
    if (const std::optional<int> index = deviceToEvict(next.devices, inUse)) {
        evicted = publicInfo(next.devices.at(*index));
        next.devices.removeAt(*index);
    }

    const QByteArray raw = random_.bytes(kDeviceTokenBytes);
    if (raw.size() != kDeviceTokenBytes) return common::Error{kErrInternal, "random source returned too few bytes"};
    QString id;
    for (int tries = 0; tries < 8; ++tries) {
        const QString candidate = QStringLiteral("d_") + QString::fromLatin1(random_.bytes(8).toHex());
        bool taken = !isValidDeviceId(candidate);
        for (const DeviceRecord& d : next.devices) taken = taken || d.id == candidate;
        if (!taken) {
            id = candidate;
            break;
        }
    }
    if (id.isEmpty()) return common::Error{kErrInternal, "could not draw a unique device id"};
    const std::int64_t now = nowMs(osClock_);
    DeviceRecord rec{id, name, deviceTokenHash(raw), now, now};
    next.devices.append(rec);
    const common::Status saved = saveRotated(next);
    if (!saved.ok()) return saved.error();
    qCInfo(lcSecurity).noquote().nospace() << "event=device.paired id=" << id << " devices=" << model_.devices.size();
    if (evicted) {
        qCInfo(lcSecurity).noquote().nospace() << "event=device.removed reason=evicted id=" << evicted->id;
        emit deviceRemoved(evicted->id);
    }
    emit devicesChanged();
    return PairedDevice{publicInfo(rec), encodeDeviceToken(raw), evicted};
}

common::Result<DeviceInfo> SecretsStore::resumeDevice(const QString& token) {
    if (!ensureLoaded()) return common::Error{unavailableCode_, "secrets unavailable"};
    Model next = model_;
    const std::optional<int> index = findDeviceByToken(next.devices, token);
    if (!index) {
        qCInfo(lcSecurity).noquote().nospace() << "event=device.resume result=auth_failed";
        return common::Error{kErrAuthFailed, "token matches no device"};
    }
    DeviceRecord d = next.devices.takeAt(*index);
    const std::int64_t now = nowMs(osClock_);
    if (now > d.lastSeenUtcMs) d.lastSeenUtcMs = now;  // never moves back (clock rollback)
    next.devices.append(d);                            // the most recently used one, whatever the clock says
    const DeviceInfo info = publicInfo(d);
    // Written when a day has passed, and once per device and start of the app when its place in the order changed: a clock that stands
    // in the past never moves lastSeen, and the order must not depend on it. At most one save per device and day or start.
    QVector<QString> order;
    for (const DeviceRecord& r : next.devices) order.append(r.id);
    const bool dayPassed = d.lastSeenUtcMs - lastSeenOnDisk_.value(d.id, 0) >= kDeviceLastSeenPersistMs;
    const bool firstThisRun = !resumedThisRun_.contains(d.id);
    if (!(dayPassed || (firstThisRun && order != orderOnDisk_)) || save(next).ok()) resumedThisRun_.insert(d.id);
    model_.devices = next.devices;  // also when the disk refused: tried again at the next resume
    qCInfo(lcSecurity).noquote().nospace() << "event=device.resume result=ok id=" << info.id;
    return info;
}

QVector<DeviceInfo> SecretsStore::devices() {
    QVector<DeviceInfo> out;
    if (!ensureLoaded()) return out;
    for (const DeviceRecord& d : model_.devices) out.append(publicInfo(d));
    // The records are kept by use; a list on the screen must not jump when a phone reconnects.
    std::sort(out.begin(), out.end(), [](const DeviceInfo& a, const DeviceInfo& b) {
        return a.createdAtUtcMs != b.createdAtUtcMs ? a.createdAtUtcMs < b.createdAtUtcMs : a.id < b.id;
    });
    return out;
}

common::Status SecretsStore::revokeDevice(const QString& deviceId) {
    if (!ensureLoaded()) return common::Error{unavailableCode_, "secrets unavailable"};
    Model next = model_;
    int index = -1;
    for (int i = 0; i < next.devices.size(); ++i) {
        if (next.devices.at(i).id == deviceId) index = i;
    }
    if (index < 0) return common::Error{kErrDeviceUnknown, "no device with that id"};
    next.devices.removeAt(index);
    const common::Status saved = saveRotated(next);
    if (!saved.ok()) return saved.error();
    qCInfo(lcSecurity).noquote().nospace() << "event=device.removed reason=revoked id=" << deviceId;
    emit deviceRemoved(deviceId);
    emit devicesChanged();
    return common::Status();
}

}  // namespace mithnah::security
