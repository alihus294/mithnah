#include "security/secrets_store.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QSet>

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

std::int64_t nowMs(const common::Clock& clock) { return clock.nowUtc().ms; }

PinResult outcome(PinOutcome o, const char* code) {
    PinResult r;
    r.outcome = o;
    r.code = code;
    return r;
}

}  // namespace

SecretsStore::SecretsStore(storage::DurableFiles& files, QString path, const common::Clock& clock, RandomSource& random,
                           SecretsOptions options, QObject* parent)
    : QObject(parent), files_(files), path_(std::move(path)), clock_(clock), random_(random), options_(options) {}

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
    const common::Result<storage::DurableRead> r = files_.readDurable(path_, &SecretsStore::judge);
    if (!r.ok()) {
        const std::string& code = r.error().code;
        if (code == storage::kErrNotFound) {
            model_ = Model();
            lastSeenOnDisk_.clear();
            state_ = LoadState::Ready;
            qCInfo(lcSecurity).noquote().nospace() << "event=secrets.load result=missing";
            return common::Status();
        }
        // Transient and other I/O errors may pass; a file with no intact copy will not.
        state_ = (code == storage::kErrCorrupt) ? LoadState::Broken : LoadState::Retryable;
        unavailableCode_ = kErrUnavailable;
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
    for (const DeviceRecord& d : model_.devices) lastSeenOnDisk_.insert(d.id, d.lastSeenUtcMs);
    state_ = LoadState::Ready;
    qCInfo(lcSecurity).noquote().nospace() << "event=secrets.load result=ok source=" 
                                               << (r.value().source == storage::Copy::Main ? "main" : "last_good")
                                               << " pin_set=" << model_.pin.has_value() << " devices=" << model_.devices.size();
    return common::Status();
}

bool SecretsStore::ensureLoaded() {
    if (state_ == LoadState::Ready) return true;
    if (state_ == LoadState::Broken) return false;
    return load().ok();
}

common::Status SecretsStore::saveRotated(const Model& next) {
    const common::Status s = save(next);
    if (!s.ok()) return s;
    // Write the same state once more (only "seq" differs; storage skips byte-identical writes): storage then refreshes <p>.last-good
    // from the new main, so a later corrupt main falls back to THIS state, not to the one before it (which could be "no PIN", the
    // old PIN, or a device that was just revoked). If this second write fails the change still stands; last-good lags one step.
    const common::Status again = save(model_);
    if (!again.ok()) qCWarning(lcSecurity).noquote().nospace() << "event=secrets.rotate result=failed";
    return common::Status();
}

common::Status SecretsStore::save(const Model& nextIn) {
    Model next = nextIn;
    next.seq = model_.seq + 1;
    const common::Status s = files_.writeDurable(path_, serialize(next), &SecretsStore::judge);
    if (!s.ok()) {
        qCWarning(lcSecurity).noquote().nospace() << "event=secrets.write result=failed reason=" << s.error().code.c_str();
        return common::Error{kErrStorage, "secrets.json write failed: " + s.error().code};
    }
    model_ = next;
    lastSeenOnDisk_.clear();
    for (const DeviceRecord& d : model_.devices) lastSeenOnDisk_.insert(d.id, d.lastSeenUtcMs);
    return common::Status();
}

PinResult SecretsStore::unavailable() const {
    return outcome(PinOutcome::Unavailable, unavailableCode_.empty() ? kErrUnavailable : unavailableCode_.c_str());
}

// --- PIN ------------------------------------------------------------------------------------------------------------------------

PinState SecretsStore::pinState() {
    if (!ensureLoaded()) return PinState::Unavailable;
    return model_.pin ? PinState::Set : PinState::NotSet;
}

std::int64_t SecretsStore::pinLockedForMs() {
    if (!ensureLoaded()) return 0;
    AttemptLog log = model_.attempts;
    const std::int64_t now = nowMs(clock_);
    normalizeAttempts(log, now);
    return lockedForMs(log, now);
}

PinResult SecretsStore::attempt(const QString& pin) {
    const std::int64_t now = nowMs(clock_);
    Model next = model_;
    const bool reanchored = normalizeAttempts(next.attempts, now);
    const std::int64_t wait = lockedForMs(next.attempts, now);
    if (wait > 0) {
        // Persist a rollback re-anchoring, so a restart (with the clock still behind) does not start a new full window.
        // Best effort: if it cannot be written the attempt is refused anyway.
        if (!reanchored || !save(next).ok()) model_.attempts = next.attempts;
        PinResult r = outcome(PinOutcome::Locked, kErrPinLocked);
        r.retryAfterMs = wait;
        qCInfo(lcSecurity).noquote().nospace() << "event=pin.attempt result=locked retry_after_ms=" << wait;
        return r;
    }
    // Count the attempt first and make it durable, then check (file comment).
    recordFailure(next.attempts, now);
    const common::Status counted = save(next);
    if (!counted.ok()) {
        model_.attempts = next.attempts;  // deny, and still count it in memory
        qCWarning(lcSecurity).noquote().nospace() << "event=pin.attempt result=denied reason=storage";
        return outcome(PinOutcome::StorageError, kErrStorage);
    }
    if (pinMatches(pin, *model_.pin)) {
        Model cleared = model_;
        cleared.attempts.failuresUtcMs.clear();
        if (!save(cleared).ok()) model_.attempts.failuresUtcMs.clear();  // granted anyway; the file still counts it, harmless
        PinResult r = outcome(PinOutcome::Granted, "");
        r.attemptsLeft = kPinMaxFailures;
        qCInfo(lcSecurity).noquote().nospace() << "event=pin.attempt result=granted";
        return r;
    }
    PinResult r = outcome(PinOutcome::Wrong, kErrPinWrong);
    r.attemptsLeft = attemptsLeft(model_.attempts);
    r.retryAfterMs = lockedForMs(model_.attempts, now);
    qCInfo(lcSecurity).noquote().nospace() << "event=pin.attempt result=wrong attempts_left=" << r.attemptsLeft;
    return r;
}

PinResult SecretsStore::authorize(const QString& pin) {
    if (!ensureLoaded()) return unavailable();
    if (!model_.pin) {
        PinResult r = outcome(PinOutcome::Granted, "");
        r.attemptsLeft = kPinMaxFailures;
        return r;
    }
    return attempt(pin);
}

PinResult SecretsStore::setPin(const QString& newPin, const QString& currentPin) {
    if (!ensureLoaded()) return unavailable();
    if (!isValidPinFormat(newPin)) return outcome(PinOutcome::BadFormat, kErrPinFormat);
    const bool hadPin = model_.pin.has_value();
    if (hadPin) {
        const PinResult gate = attempt(currentPin);
        if (!gate.granted()) return gate;
    }
    common::Result<PinHash> h = makePinHash(newPin, random_, options_.pinIterations);
    if (!h.ok()) return outcome(PinOutcome::StorageError, kErrInternal);
    Model next = model_;
    next.pin = h.value();
    next.attempts.failuresUtcMs.clear();
    if (!saveRotated(next).ok()) return outcome(PinOutcome::StorageError, kErrStorage);
    qCInfo(lcSecurity).noquote().nospace() << "event=pin.set result=ok changed=" << hadPin;
    if (!hadPin) emit pinStateChanged(true);
    PinResult r = outcome(PinOutcome::Granted, "");
    r.attemptsLeft = kPinMaxFailures;
    return r;
}

PinResult SecretsStore::clearPin(const QString& currentPin) {
    if (!ensureLoaded()) return unavailable();
    if (!model_.pin) return outcome(PinOutcome::NotSet, kErrPinNotSet);
    const PinResult gate = attempt(currentPin);
    if (!gate.granted()) return gate;
    Model next = model_;
    next.pin.reset();
    next.attempts.failuresUtcMs.clear();
    if (!saveRotated(next).ok()) return outcome(PinOutcome::StorageError, kErrStorage);
    qCInfo(lcSecurity).noquote().nospace() << "event=pin.clear result=ok";
    emit pinStateChanged(false);
    return gate;
}

// --- devices --------------------------------------------------------------------------------------------------------------------

common::Status SecretsStore::pruneInto(Model& next, QVector<QString>& removed) {
    removed = security::pruneExpiredDevices(next.devices, nowMs(clock_));
    if (removed.isEmpty()) return common::Status();
    return saveRotated(next);
}

void SecretsStore::emitRemoved(const QVector<QString>& removed) {
    if (removed.isEmpty()) return;
    for (const QString& id : removed) {
        qCInfo(lcSecurity).noquote().nospace() << "event=device.removed reason=expired id=" << id;
        emit deviceRemoved(id);
    }
    emit devicesChanged();
}

common::Result<QVector<QString>> SecretsStore::pruneExpiredDevices() {
    if (!ensureLoaded()) return common::Error{unavailableCode_, "secrets unavailable"};
    Model next = model_;
    QVector<QString> removed;
    const common::Status s = pruneInto(next, removed);
    if (!s.ok()) return s.error();
    emitRemoved(removed);
    return removed;
}

common::Result<PairedDevice> SecretsStore::addDevice(const QString& name) {
    if (!ensureLoaded()) return common::Error{unavailableCode_, "secrets unavailable"};
    if (!isValidDeviceName(name)) return common::Error{kErrDeviceName, "device name is not valid wall text of 1-40 chars"};
    Model next = model_;
    QVector<QString> removed;
    if (!pruneInto(next, removed).ok()) return common::Error{kErrStorage, "secrets.json write failed"};
    emitRemoved(removed);
    if (next.devices.size() >= kMaxDevices) return common::Error{kErrDeviceLimit, "device limit reached"};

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
    const std::int64_t now = nowMs(clock_);
    DeviceRecord rec{id, name, deviceTokenHash(raw), now, now};
    next.devices.append(rec);
    if (!saveRotated(next).ok()) return common::Error{kErrStorage, "secrets.json write failed"};
    qCInfo(lcSecurity).noquote().nospace() << "event=device.paired id=" << id << " devices=" << model_.devices.size();
    emit devicesChanged();
    return PairedDevice{publicInfo(rec), encodeDeviceToken(raw)};
}

common::Result<DeviceInfo> SecretsStore::resumeDevice(const QString& token) {
    if (!ensureLoaded()) return common::Error{unavailableCode_, "secrets unavailable"};
    Model next = model_;
    QVector<QString> removed;
    const common::Status pruned = pruneInto(next, removed);
    if (pruned.ok()) {
        emitRemoved(removed);
    } else {
        // Could not persist the removal: still never accept an expired record.
        next = model_;
        security::pruneExpiredDevices(next.devices, nowMs(clock_));
    }
    const std::optional<int> index = findDeviceByToken(next.devices, token);
    if (!index) {
        qCInfo(lcSecurity).noquote().nospace() << "event=device.resume result=auth_failed";
        return common::Error{kErrAuthFailed, "token matches no device"};
    }
    DeviceRecord& d = next.devices[*index];
    const std::int64_t now = nowMs(clock_);
    if (now > d.lastSeenUtcMs) d.lastSeenUtcMs = now;  // never moves back (clock rollback)
    const DeviceInfo info = publicInfo(d);
    if (d.lastSeenUtcMs - lastSeenOnDisk_.value(d.id, 0) >= kDeviceLastSeenPersistMs) {
        if (!save(next).ok()) model_.devices = next.devices;  // the in-memory expiry still slides
    } else {
        model_.devices = next.devices;
    }
    qCInfo(lcSecurity).noquote().nospace() << "event=device.resume result=ok id=" << info.id;
    return info;
}

QVector<DeviceInfo> SecretsStore::devices() {
    QVector<DeviceInfo> out;
    if (!ensureLoaded()) return out;
    for (const DeviceRecord& d : model_.devices) out.append(publicInfo(d));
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
    if (!saveRotated(next).ok()) return common::Error{kErrStorage, "secrets.json write failed"};
    qCInfo(lcSecurity).noquote().nospace() << "event=device.removed reason=revoked id=" << deviceId;
    emit deviceRemoved(deviceId);
    emit devicesChanged();
    return common::Status();
}

}  // namespace mithnah::security
