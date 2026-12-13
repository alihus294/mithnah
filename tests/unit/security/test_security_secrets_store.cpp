// SecretsStore on the in-memory file system: the PIN gates (is-set is never an attempt; change/clear need the current PIN; fail
// closed), the persistent lockout (survives a restart and a clock rollback; a wrong guess is durable before its answer, across a power cut at
// any step), the unavailable states (corrupt, newer schema, transient), and paired devices (limit, eviction, revoke).
#include <QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <QElapsedTimer>
#include <QThread>

#include <functional>
#include <utility>
#include <memory>

#include "common/clock.h"
#include "security/secrets_store.h"
#include "storage/memory_file_ops.h"
#include "test_random.h"

using namespace mithnah;
using namespace mithnah::security;
using storage::MemoryFileOps;
using Op = MemoryFileOps::Op;

namespace {

const QString kPath = QStringLiteral("/data/secrets.json");
constexpr std::int64_t kMin = 60 * 1000;
constexpr std::int64_t kDay = 24LL * 60 * kMin;
constexpr std::int64_t kT0 = 1767225600000LL;  // 2026-01-01T00:00Z
constexpr int kTestIterations = 50;              // keeps the ASan run fast; the count itself is tested in test_security_pin

#ifdef MITHNAH_TWO_STEP_PIN_CHECK
/// The same tests with every authorize(), setPin() and clearPin() done the way the app does it off the UI thread (rulings 67 and 108):
/// begin, the PBKDF2 work on copies, then finish or commit.
class Store final : public SecretsStore {
public:
    using SecretsStore::SecretsStore;
    PinResult authorize(const QString& pin) {
        const PinCheckStart start = beginPinCheck();
        if (start.immediate) return *start.immediate;
        const PinHash copy = start.job->hash;
        return finishPinCheck(*start.job, pinMatches(pin, copy));
    }
    PinResult setPin(const QString& newPin, const QString& currentPin) {
        const PinChangeStart start = beginSetPin(newPin);
        if (start.immediate) return *start.immediate;
        const PinChangeJob& job = *start.job;
        const bool matched = job.current && pinMatches(currentPin, *job.current);
        return commitPin(job, matched, makePinHash(newPin, job.salt, job.iterations));
    }
    PinResult clearPin(const QString& currentPin) {
        const PinChangeStart start = beginClearPin();
        if (start.immediate) return *start.immediate;
        return commitClearPin(*start.job, pinMatches(currentPin, *start.job->current));
    }
};
#else
using Store = SecretsStore;
#endif

SecretsOptions fastOptions() {
    SecretsOptions o;
    o.pinIterations = kTestIterations;
    return o;
}

/// One "machine": a disk, a clock, a random source. store() builds a fresh SecretsStore (= an app start) on the same disk.
struct Rig {
    std::unique_ptr<MemoryFileOps> fs = std::make_unique<MemoryFileOps>();
    common::FakeClock clock{common::UtcMs{kT0}};
    test::SeededRandom rnd{"rig"};
    std::unique_ptr<storage::DurableFiles> df = std::make_unique<storage::DurableFiles>(*fs);

    std::unique_ptr<Store> store() {
        auto s = std::make_unique<Store>(*df, kPath, clock, rnd, fastOptions());
        s->load();
        return s;
    }
    QJsonObject file() {
        common::Result<QByteArray> r = fs->readAll(kPath);
        return r ? QJsonDocument::fromJson(r.value()).object() : QJsonObject();
    }
    int failuresOnDisk() { return file().value(QStringLiteral("pinFailuresUtcMs")).toArray().size(); }
};

/// FileOps decorator whose pause() really sleeps (and is recorded by the wrapped MemoryFileOps): wall-clock time then shows any
/// retry backoff a call would cost on the UI thread.
class SleepingFileOps final : public storage::FileOps {
public:
    explicit SleepingFileOps(MemoryFileOps& m) : m_(m) {}
    common::Result<QByteArray> readAll(const QString& p) override { return m_.readAll(p); }
    common::Result<std::unique_ptr<storage::WritableFile>> createTruncate(const QString& p) override { return m_.createTruncate(p); }
    common::Status replace(const QString& a, const QString& b) override { return m_.replace(a, b); }
    common::Status syncDir(const QString& d) override { return m_.syncDir(d); }
    common::Status remove(const QString& p) override { return m_.remove(p); }
    bool exists(const QString& p) override { return m_.exists(p); }
    common::Result<QStringList> listFiles(const QString& d) override { return m_.listFiles(d); }
    void pause(int ms) override {
        QThread::msleep(static_cast<unsigned long>(ms));
        m_.pause(ms);
    }

private:
    MemoryFileOps& m_;
};

QByteArray withSchema(int schema) {
    return QByteArray("{\"schema\":") + QByteArray::number(schema) + ",\"devices\":[]}";
}

}  // namespace

class TestSecuritySecretsStore : public QObject {
    Q_OBJECT
private slots:
    // --- PIN state and gates -------------------------------------------------------------------------------------------------
    void missingFileMeansNoPin() {
        Rig rig;
        auto s = rig.store();
        QCOMPARE(s->pinState(), PinState::NotSet);
        QVERIFY(s->authorize(QStringLiteral("0000")).granted());
        QVERIFY(s->authorize(QString()).granted());
        QVERIFY(!rig.fs->exists(kPath));  // granting with no PIN writes nothing
        QCOMPARE(s->clearPin(QStringLiteral("1234")).outcome, PinOutcome::NotSet);
    }

    void isPinSetIsNeverAnAttempt() {
        Rig rig;
        auto s = rig.store();
        QVERIFY(s->setPin(QStringLiteral("2580"), QString()).granted());
        rig.fs->resetCounters();
        for (int i = 0; i < 50; ++i) QCOMPARE(s->pinState(), PinState::Set);
        for (int i = 0; i < 50; ++i) QCOMPARE(s->pinLockedForMs(), std::int64_t(0));
        QCOMPARE(rig.fs->steps(), 0);  // not even a read: nothing counted, nothing written
        QCOMPARE(rig.failuresOnDisk(), 0);
        QVERIFY(s->authorize(QStringLiteral("2580")).granted());
    }

    void setChangeClear() {
        Rig rig;
        auto s = rig.store();
        QSignalSpy spy(s.get(), &SecretsStore::pinStateChanged);
        QCOMPARE(s->setPin(QStringLiteral("12"), QString()).outcome, PinOutcome::BadFormat);
        QVERIFY(s->setPin(QStringLiteral("1234"), QString()).granted());
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), true);
        QCOMPARE(s->pinState(), PinState::Set);
        QCOMPARE(rig.file().value(QStringLiteral("pin")).toObject().value(QStringLiteral("iterations")).toInt(), kTestIterations);

        // Change needs the current PIN; a wrong current PIN is counted.
        PinResult r = s->setPin(QStringLiteral("5678"), QStringLiteral("0000"));
        QCOMPARE(r.outcome, PinOutcome::Wrong);
        QCOMPARE(r.attemptsLeft, 4);
        QCOMPARE(rig.failuresOnDisk(), 1);
        QVERIFY(s->authorize(QStringLiteral("1234")).granted());  // old PIN still valid
        // A bad NEW PIN is refused before the current PIN is checked: nothing counted.
        QCOMPARE(s->setPin(QStringLiteral("12345678901"), QStringLiteral("0000")).outcome, PinOutcome::BadFormat);
        QCOMPARE(rig.failuresOnDisk(), 0);
        QVERIFY(s->setPin(QStringLiteral("5678"), QStringLiteral("1234")).granted());
        QCOMPARE(s->authorize(QStringLiteral("1234")).outcome, PinOutcome::Wrong);
        QVERIFY(s->authorize(QStringLiteral("5678")).granted());
        QCOMPARE(rig.failuresOnDisk(), 0);  // success clears the log

        // Clear needs the current PIN.
        QCOMPARE(s->clearPin(QStringLiteral("1234")).outcome, PinOutcome::Wrong);
        QCOMPARE(s->pinState(), PinState::Set);
        QVERIFY(s->clearPin(QStringLiteral("5678")).granted());
        QCOMPARE(s->pinState(), PinState::NotSet);
        QCOMPARE(spy.count(), 2);
        QCOMPARE(spy.at(1).at(0).toBool(), false);
        QVERIFY(!rig.file().contains(QStringLiteral("pin")));

        // A new start reads the same state.
        auto again = rig.store();
        QCOMPARE(again->pinState(), PinState::NotSet);
    }

    // --- lockout -----------------------------------------------------------------------------------------------------------
    void lockoutAfterFiveAndCorrectPinRefused() {
        Rig rig;
        auto s = rig.store();
        QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
        for (int i = 0; i < 5; ++i) {
            const PinResult r = s->authorize(QStringLiteral("1111"));
            QCOMPARE(r.outcome, PinOutcome::Wrong);
            QCOMPARE(r.attemptsLeft, 4 - i);
            rig.clock.advanceMs(1000);
        }
        rig.fs->resetCounters();
        const PinResult locked = s->authorize(QStringLiteral("4321"));  // the CORRECT PIN, during the lockout
        QCOMPARE(locked.outcome, PinOutcome::Locked);
        QCOMPARE(locked.code, std::string(kErrPinLocked));
        QVERIFY(locked.retryAfterMs > 14 * kMin);
        QCOMPARE(rig.fs->steps(), 0);  // refused before anything is counted or written
        QCOMPARE(s->setPin(QStringLiteral("9999"), QStringLiteral("4321")).outcome, PinOutcome::Locked);
        QCOMPARE(s->clearPin(QStringLiteral("4321")).outcome, PinOutcome::Locked);
        rig.clock.advanceMs(15 * kMin);
        QVERIFY(s->authorize(QStringLiteral("4321")).granted());
    }

    void lockoutSurvivesRestart() {
        Rig rig;
        {
            auto s = rig.store();
            QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
            for (int i = 0; i < 5; ++i) s->authorize(QStringLiteral("1111"));
        }
        auto restarted = rig.store();
        QCOMPARE(restarted->authorize(QStringLiteral("4321")).outcome, PinOutcome::Locked);
        QVERIFY(restarted->pinLockedForMs() > 14 * kMin);
    }

    void lockoutSurvivesRestartAndClockRollback() {
        Rig rig;
        {
            auto s = rig.store();
            QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
            for (int i = 0; i < 5; ++i) s->authorize(QStringLiteral("1111"));
        }
        // Restart with the clock one year back (CMOS reset, or an attempt to reset the counter).
        rig.clock.setUtc(common::UtcMs{kT0 - 365 * kDay});
        auto s = rig.store();
        PinResult r = s->authorize(QStringLiteral("4321"));
        QCOMPARE(r.outcome, PinOutcome::Locked);
        QCOMPARE(r.retryAfterMs, 15 * kMin);
        // Another restart further back still: still locked.
        rig.clock.setUtc(common::UtcMs{kT0 - 400 * kDay});
        auto s2 = rig.store();
        QCOMPARE(s2->authorize(QStringLiteral("4321")).outcome, PinOutcome::Locked);
        // 15 minutes of real time after the rollback was seen: open again (not "in a year").
        rig.clock.advanceMs(15 * kMin);
        auto s3 = rig.store();
        QVERIFY(s3->authorize(QStringLiteral("4321")).granted());
    }

    void deletingSecretsIsTheOnlyWayToNoPin() {
        // Truncating or garbling the file never yields "no PIN" (fail closed); only a missing file does.
        Rig rig;
        rig.fs->putDurable(kPath, QByteArray("{\"schema\":1,\"pin\":{\"kdf\":\"pbkdf2-hmac-sha256\""));
        auto s = rig.store();
        QCOMPARE(s->pinState(), PinState::Unavailable);
        const PinResult r = s->authorize(QString());
        QVERIFY(!r.granted());
        QCOMPARE(r.outcome, PinOutcome::Unavailable);
        QCOMPARE(r.code, std::string(kErrUnavailable));
        QVERIFY(!s->setPin(QStringLiteral("1234"), QString()).granted());
        QVERIFY(!s->clearPin(QStringLiteral("1234")).granted());
        QVERIFY(!s->addDevice(QStringLiteral("هاتف")).ok());
        QVERIFY(!s->resumeDevice(QStringLiteral("x")).ok());
        QVERIFY(s->devices().isEmpty());
        // Nothing was written over the corrupt file (it was only copied aside by the read).
        QCOMPARE(rig.fs->readAll(kPath).value(), QByteArray("{\"schema\":1,\"pin\":{\"kdf\":\"pbkdf2-hmac-sha256\""));
    }

    void corruptMainFallsBackToLastGood() {
        Rig rig;
        {
            auto s = rig.store();
            QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
            QVERIFY(s->authorize(QStringLiteral("4321")).granted());  // second write: last-good now holds the PIN
        }
        rig.fs->putDurable(kPath, QByteArray("garbage"));
        auto s = rig.store();
        QCOMPARE(s->pinState(), PinState::Set);
        QVERIFY(s->authorize(QStringLiteral("4321")).granted());
    }

    void lastGoodAlwaysHoldsTheCurrentState() {
        // A corrupt main falls back to last-good; that copy must be the CURRENT PIN and device list, never the state before the last
        // change (which would mean "no PIN" right after the first PIN was set, the old PIN, or a revoked device coming back).
        Rig rig;
        auto s = rig.store();
        const PairedDevice phone = s->addDevice(QStringLiteral("هاتف")).value();
        QVERIFY(s->setPin(QStringLiteral("1357"), QString()).granted());
        rig.fs->putDurable(kPath, QByteArray("garbage-1"));
        auto a = rig.store();
        QCOMPARE(a->pinState(), PinState::Set);
        QVERIFY(a->authorize(QStringLiteral("1357")).granted());

        QVERIFY(a->setPin(QStringLiteral("2468"), QStringLiteral("1357")).granted());
        rig.fs->putDurable(kPath, QByteArray("garbage-2"));
        auto b = rig.store();
        QCOMPARE(b->authorize(QStringLiteral("1357")).outcome, PinOutcome::Wrong);
        QVERIFY(b->authorize(QStringLiteral("2468")).granted());

        QVERIFY(b->revokeDevice(phone.info.id).ok());
        rig.fs->putDurable(kPath, QByteArray("garbage-3"));
        auto c = rig.store();
        QCOMPARE(c->resumeDevice(phone.token).error().code, std::string(kErrAuthFailed));
        QVERIFY(c->devices().isEmpty());

        QVERIFY(c->clearPin(QStringLiteral("2468")).granted());
        rig.fs->putDurable(kPath, QByteArray("garbage-4"));
        QCOMPARE(rig.store()->pinState(), PinState::NotSet);
    }

    void schemaValuesAreTotal() {
        // Out-of-range numbers must not reach a float-to-int cast (UBSan would flag it); very large whole numbers are "newer".
        QCOMPARE(SecretsStore::judge("{\"schema\":1e300}"), storage::Verdict::Corrupt);
        QCOMPARE(SecretsStore::judge("{\"schema\":-1e300}"), storage::Verdict::Corrupt);
        QCOMPARE(SecretsStore::judge("{\"schema\":1.5}"), storage::Verdict::Corrupt);
        QCOMPARE(SecretsStore::judge("{\"schema\":0}"), storage::Verdict::Corrupt);
        QCOMPARE(SecretsStore::judge("{\"schema\":2147483648}"), storage::Verdict::KeepUntouched);
        QCOMPARE(SecretsStore::judge("{\"schema\":9007199254740992}"), storage::Verdict::KeepUntouched);
        QCOMPARE(SecretsStore::judge("{\"schema\":1,\"pin\":{\"kdf\":\"pbkdf2-hmac-sha256\",\"iterations\":1e300,\"salt\":\"\",\"hash\":\"\"}}"),
                 storage::Verdict::Corrupt);
        QCOMPARE(SecretsStore::judge("{\"schema\":1,\"pinFailuresUtcMs\":[1e300]}"), storage::Verdict::Corrupt);
        QCOMPARE(SecretsStore::judge("{\"schema\":1}"), storage::Verdict::Intact);
    }

    void tamperedFieldsAreCorrupt_data() {
        QTest::addColumn<QByteArray>("json");
        const QByteArray salt = QByteArray(16, 'a').toBase64();
        const QByteArray hash = QByteArray(32, 'b').toBase64();
        auto pin = [&](const QByteArray& iterations, const QByteArray& s, const QByteArray& h, const QByteArray& kdf) {
            return "{\"schema\":1,\"pin\":{\"kdf\":\"" + kdf + "\",\"iterations\":" + iterations + ",\"salt\":\"" + s +
                   "\",\"hash\":\"" + h + "\"}}";
        };
        QTest::newRow("huge-iterations") << pin("2147483647", salt, hash, "pbkdf2-hmac-sha256");
        QTest::newRow("zero-iterations") << pin("0", salt, hash, "pbkdf2-hmac-sha256");
        QTest::newRow("fraction-iterations") << pin("1000.5", salt, hash, "pbkdf2-hmac-sha256");
        QTest::newRow("short-salt") << pin("1000", QByteArray(8, 'a').toBase64(), hash, "pbkdf2-hmac-sha256");
        QTest::newRow("short-hash") << pin("1000", salt, QByteArray(31, 'b').toBase64(), "pbkdf2-hmac-sha256");
        QTest::newRow("lenient-base64") << pin("1000", salt + "!!", hash, "pbkdf2-hmac-sha256");
        QTest::newRow("other-kdf") << pin("1000", salt, hash, "scrypt");
        QTest::newRow("unknown-key") << QByteArray("{\"schema\":1,\"settingsPinHash\":\"x\"}");
        QTest::newRow("no-schema") << QByteArray("{\"devices\":[]}");
        QTest::newRow("too-many-failures") << QByteArray("{\"schema\":1,\"pinFailuresUtcMs\":[1,2,3,4,5,6]}");
        QTest::newRow("negative-failure") << QByteArray("{\"schema\":1,\"pinFailuresUtcMs\":[-1]}");
        QTest::newRow("bad-device-id") << QByteArray("{\"schema\":1,\"devices\":[{\"id\":\"d_1\",\"name\":\"a\",\"tokenSha256\":\"" +
                                                     hash + "\",\"createdAtUtcMs\":1,\"lastSeenUtcMs\":1}]}");
        QTest::newRow("not-json") << QByteArray("\xff\xfe");
        QTest::newRow("array") << QByteArray("[]");
    }
    void tamperedFieldsAreCorrupt() {
        QFETCH(QByteArray, json);
        QCOMPARE(SecretsStore::judge(json), storage::Verdict::Corrupt);
        Rig rig;
        rig.fs->putDurable(kPath, json);
        auto s = rig.store();
        QCOMPARE(s->pinState(), PinState::Unavailable);
        QVERIFY(!s->authorize(QStringLiteral("1234")).granted());
    }

    void newerSchemaIsReadOnlyAndDenied() {
        Rig rig;
        rig.fs->putDurable(kPath, withSchema(2));
        QCOMPARE(SecretsStore::judge(withSchema(2)), storage::Verdict::KeepUntouched);
        auto s = rig.store();
        QCOMPARE(s->pinState(), PinState::Unavailable);
        const PinResult r = s->authorize(QString());
        QCOMPARE(r.outcome, PinOutcome::Unavailable);
        QCOMPARE(r.code, std::string(kErrReadOnly));
        QVERIFY(!s->setPin(QStringLiteral("1234"), QString()).granted());
        QCOMPARE(rig.fs->readAll(kPath).value(), withSchema(2));
    }

    void transientReadIsRetriedLater() {
        Rig rig;
        {
            auto s = rig.store();
            QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
        }
        rig.fs->injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 1);  // one read = one try (ruling 7: no pause)
        auto s = rig.store();  // load() fails: Unavailable for now, never "no PIN"
        // The lock (antivirus scan) is gone now: the next call reloads and works.
        QCOMPARE(s->pinState(), PinState::Set);
        QVERIFY(s->authorize(QStringLiteral("4321")).granted());
    }

    void transientReadDeniesWhileItLasts() {
        Rig rig;
        {
            auto s = rig.store();
            QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
        }
        rig.fs->injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 2);  // two reads fail (one try each, ruling 7)
        auto s = rig.store();                                                   // read 1 fails
        const PinResult r = s->authorize(QStringLiteral("4321"));               // read 2 fails: denied, never "no PIN"
        QCOMPARE(r.outcome, PinOutcome::Unavailable);
        QCOMPARE(r.code, std::string(storage::kErrTransient));  // friendly "busy, try again shortly"
        QVERIFY(s->authorize(QStringLiteral("4321")).granted());  // read 3 works
    }

    // --- ruling 7 (phase 4-6): no gate call blocks the UI thread > 50 ms while secrets.json is locked ---------------------------
    // Measured as wall-clock time per call over a FileOps whose pause() really sleeps, plus the backoff schedule requested (must be
    // empty). A real Windows lock (antivirus handle) is not reproduced here; that is unverified until Windows CI.
    void gateCallsReturnWithin50msWhileLocked_data() {
        QTest::addColumn<bool>("lockedBeforeLoad");
        QTest::newRow("locked at start (Retryable)") << true;
        QTest::newRow("locked after a good load (Ready)") << false;
    }
    void gateCallsReturnWithin50msWhileLocked() {
        QFETCH(bool, lockedBeforeLoad);
        Rig rig;
        PairedDevice phone;
        {
            auto s = rig.store();
            QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
            phone = s->addDevice(QStringLiteral("هاتف")).value();
        }
        SleepingFileOps sleepy(*rig.fs);
        storage::DurableFiles files(sleepy);  // the production default RetryPolicy (5 tries, up to 750 ms of pauses)
        auto make = [&] { return std::make_unique<Store>(files, kPath, rig.clock, rig.rnd, fastOptions()); };
        std::unique_ptr<Store> s = make();
        if (lockedBeforeLoad) {
            rig.fs->injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 1000000);
            rig.fs->resetCounters();
            QElapsedTimer t;
            t.start();
            QVERIFY(!s->load().ok());
            QVERIFY2(t.elapsed() < 50, qPrintable(QStringLiteral("load took %1 ms").arg(t.elapsed())));
        } else {
            QVERIFY(s->load().ok());
            rig.fs->injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 1000000);
            rig.fs->resetCounters();
        }
        const QByteArray before = rig.fs->readAll(kPath + QStringLiteral(".last-good")).value();

        struct Call {
            const char* name;
            std::function<bool()> run;  // true = the call failed closed / did not grant
        };
        const QVector<Call> calls = {
            {"pinState", [&] { return s->pinState() != PinState::NotSet; }},
            {"pinLockedForMs", [&] { return s->pinLockedForMs() >= 0; }},
            {"authorize", [&] {
                 // Nothing to record for the right PIN, so a loaded store opens; an unread one stays closed.
                 const PinResult r = s->authorize(QStringLiteral("4321"));
                 return lockedBeforeLoad ? (!r.granted() && r.code == storage::kErrTransient) : r.granted();
             }},
            {"authorize wrong", [&] {
                 const PinResult r = s->authorize(QStringLiteral("1111"));
                 return !r.granted() && r.code == storage::kErrTransient;
             }},
            {"setPin", [&] {
                 const PinResult r = s->setPin(QStringLiteral("5678"), QStringLiteral("4321"));
                 return !r.granted() && r.code == storage::kErrTransient;
             }},
            {"clearPin", [&] {
                 const PinResult r = s->clearPin(QStringLiteral("4321"));
                 return !r.granted() && r.code == storage::kErrTransient;
             }},
            {"addDevice", [&] {
                 const auto r = s->addDevice(QStringLiteral("آخر"));
                 return !r.ok() && r.error().code == storage::kErrTransient;
             }},
            {"resumeDevice", [&] {
                 const auto r = s->resumeDevice(phone.token);
                 return lockedBeforeLoad ? (!r.ok() && r.error().code == storage::kErrTransient) : r.ok();
             }},
            {"devices", [&] { return s->devices().size() == (lockedBeforeLoad ? 0 : 1); }},
            {"revokeDevice", [&] {
                 const auto r = s->revokeDevice(phone.info.id);
                 return !r.ok() && r.error().code == storage::kErrTransient;
             }},
            {"evictionCandidate", [&] {
                 const auto r = s->evictionCandidate({});
                 return lockedBeforeLoad ? (!r.ok() && r.error().code == storage::kErrTransient) : r.ok();
             }},
            {"retryIfDue", [&] { return !s->retryIfDue(); }},
        };
        for (const Call& c : calls) {
            QElapsedTimer t;
            t.start();
            const bool asExpected = c.run();
            const qint64 ms = t.elapsed();
            QVERIFY2(asExpected, c.name);
            QVERIFY2(ms < 50, qPrintable(QStringLiteral("%1 took %2 ms").arg(QLatin1String(c.name)).arg(ms)));
        }
        QVERIFY2(rig.fs->pauses().isEmpty(), "a gate call asked for a retry pause on the UI thread");
        QCOMPARE(rig.fs->readAll(kPath + QStringLiteral(".last-good")).value(), before);  // nothing was written

        // The lock goes away: the next call works (Retryable reloads with one read), the PIN is intact.
        rig.fs->clearFailures();
        QVERIFY(s->authorize(QStringLiteral("4321")).granted());
        QCOMPARE(s->pinState(), PinState::Set);
    }

    // A wrong guess that could not be recorded counts once; the "busy" answers after it (the PIN is not looked at) count nothing, so
    // they cannot add up to a lockout.
    void busyAnswersDoNotLockTheOperatorOut() {
        Rig rig;
        auto s = rig.store();
        QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
        rig.fs->injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 1000000);
        QVERIFY(s->authorize(QStringLiteral("4321")).granted());  // nothing to record
        QCOMPARE(s->authorize(QStringLiteral("1111")).outcome, PinOutcome::StorageError);  // not "wrong": the count is not on the disk
        for (int i = 0; i < kPinMaxFailures + 2; ++i) {
            const PinResult r = s->authorize(QStringLiteral("4321"));
            QCOMPARE(r.outcome, PinOutcome::StorageError);
            QCOMPARE(r.code, std::string(storage::kErrTransient));
        }
        rig.fs->clearFailures();
        QCOMPARE(s->authorize(QStringLiteral("2222")).attemptsLeft, kPinMaxFailures - 2);  // both wrong guesses, nothing else
        QCOMPARE(rig.failuresOnDisk(), 2);
        QCOMPARE(s->pinLockedForMs(), std::int64_t(0));
        QVERIFY(s->authorize(QStringLiteral("4321")).granted());
        QCOMPARE(rig.failuresOnDisk(), 0);
    }

    // secrets.json is gone (quarantined, deleted) and its last-good copy cannot be read right now: fail closed, never "no PIN".
    void missingMainWithUnreadableLastGoodStaysClosed() {
        for (const int win32 : {8, 1450, 4, 170, 21, 32}) {
            Rig rig;
            QVERIFY(rig.store()->setPin(QStringLiteral("4321"), QString()).granted());
            QVERIFY(rig.fs->remove(kPath).ok());
            rig.fs->injectFailure(Op::ReadAll, kPath + QStringLiteral(".last-good"),
                                  storage::detail::classifyWin32Error(static_cast<unsigned long>(win32)), 1000000);
            auto s = rig.store();
            QCOMPARE(s->pinState(), PinState::Unavailable);
            QVERIFY(!s->authorize(QString()).granted());
            QVERIFY(!s->setPin(QStringLiteral("9999"), QString()).granted());
            rig.fs->clearFailures();
            QCOMPARE(s->pinState(), PinState::Set);
            QVERIFY(s->authorize(QStringLiteral("4321")).granted());
        }
    }

    // Ruling 61 checked here: secrets.json gone, last-good there: the PIN and the phones are still there. (Both gone: missingFileMeansNoPin.)
    void missingMainUsesLastGood() {
        Rig rig;
        PairedDevice phone;
        {
            auto s = rig.store();
            QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
            phone = s->addDevice(QStringLiteral("هاتف")).value();
        }
        QVERIFY(rig.fs->remove(kPath).ok());
        auto s = rig.store();
        QCOMPARE(s->pinState(), PinState::Set);
        QVERIFY(s->authorize(QStringLiteral("4321")).granted());
        QVERIFY(s->resumeDevice(phone.token).ok());
    }

    // Ruling 60 stops here: a save that cannot refresh last-good fails. Otherwise the revoked phone, or the old PIN, would be back as soon
    // as main is damaged.
    void stuckLastGoodFailsTheSave() {
        for (const bool unreadable : {true, false}) {
            Rig rig;
            auto s = rig.store();
            QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
            const PairedDevice phone = s->addDevice(QStringLiteral("هاتف")).value();
            const QString lastGood = kPath + QStringLiteral(".last-good");
            if (unreadable) rig.fs->injectFailure(Op::ReadAll, lastGood, storage::kErrIo, 1000000);
            rig.fs->injectFailure(Op::Replace, lastGood, storage::kErrIo, 1000000);
            const QByteArray before = rig.fs->readAll(kPath).value();
            QVERIFY(s->authorize(QStringLiteral("4321")).granted());
            const common::Status revoked = s->revokeDevice(phone.info.id);
            QVERIFY2(!revoked.ok(), "saved although last-good still holds the phone");
            QCOMPARE(revoked.error().code, std::string(kErrStorage));
            QCOMPARE(s->setPin(QStringLiteral("8642"), QStringLiteral("4321")).outcome, PinOutcome::StorageError);
            QCOMPARE(s->authorize(QStringLiteral("1111")).outcome, PinOutcome::StorageError);
            QCOMPARE(rig.fs->readAll(kPath).value(), before);
            rig.fs->clearFailures();
            QVERIFY(s->authorize(QStringLiteral("4321")).granted());
        }
    }

    // The realistic Windows lock: reads work, the rename onto secrets.json fails (antivirus handle without FILE_SHARE_DELETE).
    void gateCallsReturnWithin50msWhenOnlyTheReplaceIsLocked() {
        Rig rig;
        PairedDevice phone;
        {
            auto s = rig.store();
            QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
            phone = s->addDevice(QStringLiteral("هاتف")).value();
        }
        SleepingFileOps sleepy(*rig.fs);
        storage::DurableFiles files(sleepy);
        Store s(files, kPath, rig.clock, rig.rnd, fastOptions());
        QVERIFY(s.load().ok());
        const QByteArray mainBefore = rig.fs->readAll(kPath).value();
        rig.fs->injectFailure(Op::Replace, kPath, storage::kErrTransient, 1000000);
        rig.fs->resetCounters();
        const QVector<std::pair<const char*, std::function<bool()>>> calls = {
            {"authorize", [&] { return s.authorize(QStringLiteral("4321")).granted(); }},
            {"authorize wrong", [&] { return s.authorize(QStringLiteral("1111")).code == storage::kErrTransient; }},
            {"setPin", [&] { return s.setPin(QStringLiteral("5678"), QStringLiteral("4321")).code == storage::kErrTransient; }},
            {"clearPin", [&] { return s.clearPin(QStringLiteral("4321")).code == storage::kErrTransient; }},
            {"addDevice", [&] { return s.addDevice(QStringLiteral("آخر")).error().code == storage::kErrTransient; }},
            {"revokeDevice", [&] { return s.revokeDevice(phone.info.id).error().code == storage::kErrTransient; }},
        };
        for (const auto& c : calls) {
            QElapsedTimer t;
            t.start();
            const bool asExpected = c.second();
            const qint64 ms = t.elapsed();
            QVERIFY2(asExpected, c.first);
            QVERIFY2(ms < 50, qPrintable(QStringLiteral("%1 took %2 ms").arg(QLatin1String(c.first)).arg(ms)));
        }
        QVERIFY(rig.fs->pauses().isEmpty());
        QCOMPARE(rig.fs->readAll(kPath).value(), mainBefore);  // main never replaced (last-good may have been refreshed)
        rig.fs->clearFailures();
        QVERIFY(s.authorize(QStringLiteral("4321")).granted());
    }

    void retryIsScheduledWithBackoff() {
        Rig rig;
        { QVERIFY(rig.store()->setPin(QStringLiteral("4321"), QString()).granted()); }
        rig.fs->injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 1000000);
        auto s = rig.store();
        QCOMPARE(s->retryDueInMs(), SecretsStore::kRetryInitialMs);
        QVERIFY(!s->retryIfDue());  // not due
        rig.clock.advanceMs(SecretsStore::kRetryInitialMs);
        QVERIFY(!s->retryIfDue());  // due, still locked: wait doubles
        QCOMPARE(s->retryDueInMs(), 2 * SecretsStore::kRetryInitialMs);
        rig.fs->clearFailures();
        rig.clock.advanceMs(2 * SecretsStore::kRetryInitialMs);
        QVERIFY(s->retryIfDue());
        QCOMPARE(s->retryDueInMs(), std::int64_t(-1));
        QCOMPARE(s->pinState(), PinState::Set);
    }

    // --- ruling 8: last-good refreshed on every successful save, the attempt log included -------------------------------------
    void lastGoodHoldsTheAttemptLogToo() {
        Rig rig;
        auto s = rig.store();
        QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
        QCOMPARE(s->authorize(QStringLiteral("1111")).outcome, PinOutcome::Wrong);
        QCOMPARE(s->authorize(QStringLiteral("2222")).outcome, PinOutcome::Wrong);
        const QJsonObject lastGood =
            QJsonDocument::fromJson(rig.fs->readAll(kPath + QStringLiteral(".last-good")).value()).object();
        QCOMPARE(lastGood.value(QStringLiteral("pinFailuresUtcMs")).toArray().size(), 2);
        QCOMPARE(rig.failuresOnDisk(), 2);
        rig.fs->putDurable(kPath, QByteArray("garbage"));
        auto after = rig.store();
        QCOMPARE(after->authorize(QStringLiteral("3333")).attemptsLeft, kPinMaxFailures - 3);
    }

    // Phase 7 ruling: on a slow disk the right PIN must not wait for writes; a wrong one is saved exactly once.
    void pinGateWritesOnlyWhatChanged() {
        Rig rig;
        auto s = rig.store();
        QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
        const auto writes = [&] {
            int n = 0;
            for (Op op : rig.fs->log()) n += op == Op::Replace ? 1 : 0;
            return n;
        };
        rig.fs->resetCounters();
        QVERIFY(s->addDevice(QStringLiteral("هاتف")).ok());
        const int oneSave = writes();  // main and last-good, each twice (ruling 8)
        QVERIFY(oneSave > 0);
        rig.fs->resetCounters();
        for (int i = 0; i < 5; ++i) QVERIFY(s->authorize(QStringLiteral("4321")).granted());
        QVERIFY2(rig.fs->log().isEmpty(), "a right PIN with no failures before it touched the disk");
        QCOMPARE(s->authorize(QStringLiteral("1111")).outcome, PinOutcome::Wrong);
        QCOMPARE(writes(), oneSave);
        QCOMPARE(rig.failuresOnDisk(), 1);
        rig.fs->resetCounters();
        QVERIFY(s->authorize(QStringLiteral("4321")).granted());
        QCOMPARE(writes(), oneSave);  // clears the log
        QCOMPARE(rig.failuresOnDisk(), 0);
        rig.fs->resetCounters();
        QVERIFY(s->authorize(QStringLiteral("4321")).granted());
        QVERIFY(rig.fs->log().isEmpty());
        // a failure older than the window is cleared too: with the clock set back it would count again
        QCOMPARE(s->authorize(QStringLiteral("1111")).outcome, PinOutcome::Wrong);
        rig.clock.advanceMs(kDay);
        QVERIFY(s->authorize(QStringLiteral("4321")).granted());
        QCOMPARE(rig.failuresOnDisk(), 0);
    }

    // The numbers for the Windows runner (ctest -V prints them): what the gate costs on a real disk.
    void pinGateTimingOnTheRealDisk() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        storage::DurableFiles files(storage::platformFileOps());
        common::FakeClock clock{common::UtcMs{kT0}};
        test::SeededRandom rnd{"timing"};
        SecretsOptions o;
        o.pinIterations = 1;  // the disk, not PBKDF2 (test_security_pbkdf2 measures that)
        Store s(files, dir.filePath(QStringLiteral("secrets.json")), clock, rnd, o);
        QVERIFY(s.load().ok());
        QVERIFY(s.setPin(QStringLiteral("4321"), QString()).granted());
        constexpr int kRuns = 20;
        qint64 right = 0, wrong = 0, clear = 0, worstWrong = 0;
        for (int i = 0; i < kRuns; ++i) {
            QElapsedTimer t;
            t.start();
            QVERIFY(s.authorize(QStringLiteral("4321")).granted());
            right += t.nsecsElapsed();
            t.restart();
            QCOMPARE(s.authorize(QStringLiteral("1111")).outcome, PinOutcome::Wrong);
            worstWrong = qMax(worstWrong, t.nsecsElapsed());
            wrong += t.nsecsElapsed();
            t.restart();
            QVERIFY(s.authorize(QStringLiteral("4321")).granted());
            clear += t.nsecsElapsed();
        }
        qInfo("event=pin.gate_timing runs=%d right_mean_ms=%.3f wrong_mean_ms=%.3f wrong_max_ms=%.3f right_after_wrong_mean_ms=%.3f", kRuns, right / 1e6 / kRuns,
              wrong / 1e6 / kRuns, worstWrong / 1e6, clear / 1e6 / kRuns);
    }

    void attemptThatCannotBeCountedIsDenied() {
        Rig rig;
        auto s = rig.store();
        QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
        rig.fs->injectFailure(Op::Create, QString(), storage::kErrNoSpace, 1000);
        QCOMPARE(s->authorize(QStringLiteral("1111")).outcome, PinOutcome::StorageError);  // checked, could not be recorded
        // From here no PIN is checked, the right one included: a full disk is not a way to unlimited guesses.
        for (int i = 0; i < 3; ++i) {
            const PinResult r = s->authorize(QStringLiteral("4321"));
            QCOMPARE(r.outcome, PinOutcome::StorageError);
            QVERIFY(!r.granted());
        }
        rig.fs->clearFailures();
        QVERIFY(s->authorize(QStringLiteral("4321")).granted());
        QCOMPARE(rig.failuresOnDisk(), 0);
    }

    // The right PIN opens even when the old failures cannot be cleared now; the disk then counts too many, never too few.
    void rightPinOpensWhenTheLogCannotBeCleared() {
        Rig rig;
        auto s = rig.store();
        QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
        QCOMPARE(s->authorize(QStringLiteral("1111")).outcome, PinOutcome::Wrong);
        rig.fs->injectFailure(Op::Replace, kPath, storage::kErrTransient, 1000);
        QVERIFY(s->authorize(QStringLiteral("4321")).granted());
        QCOMPARE(rig.failuresOnDisk(), 1);
        rig.fs->clearFailures();
        QCOMPARE(rig.store()->authorize(QStringLiteral("2222")).attemptsLeft, kPinMaxFailures - 2);
    }

    // Review A, B1: secrets.json corrupt and last-good locked at start: wait and recover, never "broken for good".
    void corruptMainWithUnreadableLastGoodRecovers() {
        for (const char* code : {storage::kErrTransient, storage::kErrIo}) {
            Rig rig;
            {
                auto s = rig.store();
                QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
            }
            rig.fs->putDurable(kPath, QByteArray("{torn"));
            rig.fs->injectFailure(Op::ReadAll, kPath + QStringLiteral(".last-good"), code, 1000000);
            auto s = rig.store();
            QCOMPARE(s->pinState(), PinState::Unavailable);
            QVERIFY(s->retryDueInMs() >= 0);  // a retry is scheduled
            QVERIFY(!s->authorize(QStringLiteral("4321")).granted());
            QVERIFY(!s->setPin(QStringLiteral("9999"), QString()).granted());
            // Ruling 13: unlike the config, this store never gives up by itself, however long it takes.
            for (int i = 0; i < 100; ++i) {
                rig.clock.advanceMs(s->retryDueInMs());
                QVERIFY(!s->retryIfDue());
            }
            QCOMPARE(s->pinState(), PinState::Unavailable);
            QCOMPARE(rig.fs->readAll(kPath).value(), QByteArray("{torn"));
            rig.fs->clearFailures();
            rig.clock.advanceMs(kMin * 60);
            QVERIFY(s->retryIfDue());
            QCOMPARE(s->pinState(), PinState::Set);
            QVERIFY(s->authorize(QStringLiteral("4321")).granted());
        }
    }

    void powerCutDuringAttemptNeverHidesAGuess_data() {
        QTest::addColumn<bool>("correct");
        QTest::newRow("wrong") << false;
        QTest::newRow("correct") << true;
    }
    void powerCutDuringAttemptNeverHidesAGuess() {
        // Two failures are on disk. Cut the power after every step of one attempt, then reboot into every disk state the cut can
        // leave: the store always loads. A wrong guess shows 2 or 3 failures, and 3 whenever the caller was told "wrong"; a right one
        // shows 2 until the log is cleared, then 0.
        QFETCH(bool, correct);
        int totalStates = 0;
        for (int cut = 0; cut < 64; ++cut) {
            Rig rig;
            auto s = rig.store();
            QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
            s->authorize(QStringLiteral("1111"));
            s->authorize(QStringLiteral("2222"));
            rig.fs->resetCounters();
            rig.fs->failAfterSteps(cut);
            const PinResult r = s->authorize(correct ? QStringLiteral("4321") : QStringLiteral("3333"));
            if (correct) QVERIFY(r.granted());
            else QVERIFY(r.outcome == PinOutcome::Wrong || r.outcome == PinOutcome::StorageError);
            if (!rig.fs->powerCut()) break;  // the attempt finished before this cut point: all cut points covered
            for (const auto& state : rig.fs->powerCutStates()) {
                ++totalStates;
                storage::DurableFiles df(*state);
                common::FakeClock clock{common::UtcMs{kT0}};
                test::SeededRandom rnd("reboot");
                Store after(df, kPath, clock, rnd, fastOptions());
                QVERIFY2(after.load().ok(), qPrintable(QStringLiteral("cut %1: store did not load").arg(cut)));
                QCOMPARE(after.pinState(), PinState::Set);
                const QJsonArray fa = QJsonDocument::fromJson(state->readAll(kPath).value()).object()
                                          .value(QStringLiteral("pinFailuresUtcMs")).toArray();
                const int n = fa.size();
                if (r.outcome == PinOutcome::Wrong) QVERIFY2(n == 3, qPrintable(QStringLiteral("cut %1: guess lost, n=%2").arg(cut).arg(n)));
                QVERIFY2(n == 2 || n == (correct ? 0 : 3), qPrintable(QStringLiteral("cut %1: n=%2").arg(cut).arg(n)));
            }
        }
        QVERIFY(totalStates > 0);
        qInfo("event=pin.power_cut correct=%d states_checked=%d", correct ? 1 : 0, totalStates);
    }

    // --- devices -----------------------------------------------------------------------------------------------------------
    void pairResumeRevoke() {
        Rig rig;
        auto s = rig.store();
        QSignalSpy changed(s.get(), &SecretsStore::devicesChanged);
        QSignalSpy removed(s.get(), &SecretsStore::deviceRemoved);
        auto paired = s->addDevice(QStringLiteral("هاتف الإمام"));
        QVERIFY(paired.ok());
        QCOMPARE(paired.value().token.size(), 43);
        QVERIFY(isValidDeviceId(paired.value().info.id));
        QCOMPARE(changed.count(), 1);
        // On disk only the hash of the decoded token.
        const QJsonObject dev = rig.file().value(QStringLiteral("devices")).toArray().at(0).toObject();
        QCOMPARE(QByteArray::fromBase64(dev.value(QStringLiteral("tokenSha256")).toString().toLatin1()),
                 deviceTokenHash(*decodeDeviceToken(paired.value().token)));
        QVERIFY(!rig.fs->readAll(kPath).value().contains(paired.value().token.toLatin1()));

        auto again = rig.store();  // restart
        auto who = again->resumeDevice(paired.value().token);
        QVERIFY(who.ok());
        QCOMPARE(who.value().id, paired.value().info.id);
        QCOMPARE(again->resumeDevice(encodeDeviceToken(QByteArray(32, '\x07'))).error().code, std::string(kErrAuthFailed));
        QCOMPARE(again->resumeDevice(QStringLiteral("short")).error().code, std::string(kErrAuthFailed));

        QSignalSpy removed2(again.get(), &SecretsStore::deviceRemoved);
        QVERIFY(again->revokeDevice(paired.value().info.id).ok());
        QCOMPARE(removed2.count(), 1);
        QCOMPARE(removed2.at(0).at(0).toString(), paired.value().info.id);
        QCOMPARE(again->resumeDevice(paired.value().token).error().code, std::string(kErrAuthFailed));
        QCOMPARE(again->revokeDevice(paired.value().info.id).error().code, std::string(kErrDeviceUnknown));
        QCOMPARE(rig.store()->devices().size(), 0);
        QCOMPARE(removed.count(), 0);
    }

    void deviceNameRules() {
        Rig rig;
        auto s = rig.store();
        QCOMPARE(s->addDevice(QString()).error().code, std::string(kErrDeviceName));
        QCOMPARE(s->addDevice(QString(41, QLatin1Char('a'))).error().code, std::string(kErrDeviceName));
        QCOMPARE(s->addDevice(QStringLiteral("a‮b")).error().code, std::string(kErrDeviceName));
        QVERIFY(!rig.fs->exists(kPath));
    }

    // Decision 6: no expiry by time, and the ninth device takes the place of the least recently used one.
    static QVector<PairedDevice> pairEight(SecretsStore& s) {
        QVector<PairedDevice> devs;
        for (int i = 0; i < kMaxDevices; ++i) devs.append(s.addDevice(QStringLiteral("هاتف %1").arg(i)).value());
        return devs;
    }
    static QVector<QString> idsOf(SecretsStore& s) {
        QVector<QString> out;
        for (const DeviceInfo& d : s.devices()) out.append(d.id);
        return out;
    }

    void devicesNeverExpire() {
        Rig rig;
        auto s = rig.store();
        const QVector<PairedDevice> devs = pairEight(*s);
        rig.clock.advanceMs(10000 * kDay);
        auto later = rig.store();
        QCOMPARE(later->devices().size(), kMaxDevices);
        for (const PairedDevice& d : devs) QVERIFY(later->resumeDevice(d.token).ok());
        rig.clock.setUtc(common::UtcMs{kT0 - 9000 * kDay});  // dead CMOS battery
        auto back = rig.store();
        for (const PairedDevice& d : devs) QVERIFY(back->resumeDevice(d.token).ok());
        QCOMPARE(back->devices().size(), kMaxDevices);
    }

    void ninthDeviceEvictsTheLeastRecentlyUsed() {
        Rig rig;
        auto s = rig.store();
        const QVector<PairedDevice> devs = pairEight(*s);
        QVERIFY(s->resumeDevice(devs.at(0).token).ok());  // 1 is now the least recent
        QSignalSpy removed(s.get(), &SecretsStore::deviceRemoved);
        QCOMPARE(s->evictionCandidate({}).value()->id, devs.at(1).info.id);
        QCOMPARE(removed.count(), 0);  // asking changes nothing
        auto p = s->addDevice(QStringLiteral("جديد"));
        QVERIFY(p.ok());
        QVERIFY(p.value().evicted.has_value());
        QCOMPARE(p.value().evicted->id, devs.at(1).info.id);
        QCOMPARE(p.value().evicted->name, QStringLiteral("هاتف 1"));
        QCOMPARE(removed.count(), 1);
        QCOMPARE(removed.at(0).at(0).toString(), devs.at(1).info.id);
        QCOMPARE(s->devices().size(), kMaxDevices);
        QCOMPARE(s->resumeDevice(devs.at(1).token).error().code, std::string(kErrAuthFailed));
        // Connected devices are spared while another one can go; with all connected the order decides.
        QSet<QString> connected{devs.at(2).info.id, devs.at(3).info.id};
        QCOMPARE(s->addDevice(QStringLiteral("ثان"), connected).value().evicted->id, devs.at(4).info.id);
        for (const DeviceInfo& d : s->devices()) connected.insert(d.id);
        QCOMPARE(s->addDevice(QStringLiteral("ثالث"), connected).value().evicted->id, devs.at(2).info.id);
        // and the disk agrees, last-good included
        QCOMPARE(idsOf(*rig.store()), idsOf(*s));
        rig.fs->putDurable(kPath, QByteArray("garbage"));
        QCOMPARE(rig.store()->resumeDevice(devs.at(1).token).error().code, std::string(kErrAuthFailed));
    }

    void evictionThatCannotBeSavedChangesNothing() {
        Rig rig;
        auto s = rig.store();
        const QVector<PairedDevice> devs = pairEight(*s);
        QSignalSpy removed(s.get(), &SecretsStore::deviceRemoved);
        rig.fs->injectFailure(Op::Replace, kPath, storage::kErrTransient, 1);
        QCOMPARE(s->addDevice(QStringLiteral("جديد")).error().code, std::string(storage::kErrTransient));
        QCOMPARE(removed.count(), 0);
        for (const PairedDevice& d : devs) QVERIFY(s->resumeDevice(d.token).ok());
    }

    // The order must survive restarts with the clock standing years in the past, where lastSeen never moves.
    void recencyDoesNotDependOnTheClock() {
        Rig rig;
        QVector<PairedDevice> devs;
        {
            auto s = rig.store();
            devs = pairEight(*s);
        }
        rig.clock.setUtc(common::UtcMs{kT0 - 3000 * kDay});
        {
            auto s = rig.store();
            QVERIFY(s->resumeDevice(devs.at(0).token).ok());
            QVERIFY(s->resumeDevice(devs.at(1).token).ok());
        }
        rig.clock.setUtc(common::UtcMs{kT0 - 3000 * kDay});  // every start begins at the same wrong date
        auto s = rig.store();
        QCOMPARE(s->addDevice(QStringLiteral("جديد")).value().evicted->id, devs.at(2).info.id);
        QVERIFY(s->resumeDevice(devs.at(0).token).ok());
        // The list on the screen stays in the order of pairing within one clock era.
        auto order = idsOf(*s);
        QVERIFY(s->resumeDevice(devs.at(5).token).ok());
        QCOMPARE(idsOf(*s), order);
    }

    void coarseDeviceWrites() {
        Rig rig;
        auto s = rig.store();
        const PairedDevice a = s->addDevice(QStringLiteral("أ")).value();
        const PairedDevice b = s->addDevice(QStringLiteral("ب")).value();
        // First use after pairing: the order changes once for each, then reconnects within a day write nothing.
        QVERIFY(s->resumeDevice(a.token).ok());
        QVERIFY(s->resumeDevice(b.token).ok());
        rig.fs->resetCounters();
        for (int i = 0; i < 20; ++i) {
            rig.clock.advanceMs(kMin);
            QVERIFY(s->resumeDevice(i % 2 ? a.token : b.token).ok());
        }
        QVERIFY(!rig.fs->log().contains(Op::Create));
        rig.clock.advanceMs(kDay);
        QVERIFY(s->resumeDevice(a.token).ok());
        QVERIFY(rig.fs->log().contains(Op::Create));
        QCOMPARE(rig.store()->devices().at(0).lastSeenUtcMs, kT0 + 20 * kMin + kDay);
    }

    void lastSeenNeverMovesBack() {
        Rig rig;
        auto s = rig.store();
        const PairedDevice d = s->addDevice(QStringLiteral("هاتف")).value();
        rig.clock.setUtc(common::UtcMs{kT0 - 3000 * kDay});  // CMOS reset to ~2017
        QVERIFY(s->resumeDevice(d.token).ok());
        QCOMPARE(s->devices().at(0).lastSeenUtcMs, kT0);
        rig.clock.setUtc(common::UtcMs{kT0 + 10 * kDay});  // clock fixed
        QVERIFY(s->resumeDevice(d.token).ok());
    }

    void deviceInfoHasNoHash() {
        // Compile-time shape check: DeviceInfo has exactly id, name and two instants.
        static_assert(sizeof(DeviceInfo) == 2 * sizeof(QString) + 2 * sizeof(std::int64_t), "DeviceInfo must not carry a hash");
    }
};

QTEST_APPLESS_MAIN(TestSecuritySecretsStore)
#include "test_security_secrets_store.moc"
