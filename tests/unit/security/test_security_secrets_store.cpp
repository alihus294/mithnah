// SecretsStore on the in-memory file system: the PIN gates (is-set is never an attempt; change/clear need the current PIN; fail
// closed), the persistent lockout (survives a restart and a clock rollback; counted before PBKDF2 and durable across a power cut at
// any step), the unavailable states (corrupt, newer schema, transient), and paired devices (limit, revoke, sliding expiry).
#include <QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>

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

    std::unique_ptr<SecretsStore> store() {
        auto s = std::make_unique<SecretsStore>(*df, kPath, clock, rnd, fastOptions());
        s->load();
        return s;
    }
    QJsonObject file() {
        common::Result<QByteArray> r = fs->readAll(kPath);
        return r ? QJsonDocument::fromJson(r.value()).object() : QJsonObject();
    }
    int failuresOnDisk() { return file().value(QStringLiteral("pinFailuresUtcMs")).toArray().size(); }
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
        rig.fs->injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 5);  // outlasts the 5 tries of one read
        auto s = rig.store();  // load() exhausts its retries: Unavailable for now, never "no PIN"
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
        rig.fs->injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 10);  // two whole reads fail
        auto s = rig.store();                                                   // read 1 fails
        const PinResult r = s->authorize(QStringLiteral("4321"));               // read 2 fails: denied, never "no PIN"
        QCOMPARE(r.outcome, PinOutcome::Unavailable);
        QVERIFY(s->authorize(QStringLiteral("4321")).granted());  // read 3 works
    }

    void attemptThatCannotBeCountedIsDenied() {
        Rig rig;
        auto s = rig.store();
        QVERIFY(s->setPin(QStringLiteral("4321"), QString()).granted());
        rig.fs->injectFailure(Op::Create, QString(), storage::kErrNoSpace, 1000);
        const PinResult r = s->authorize(QStringLiteral("4321"));  // correct PIN, but the attempt cannot be recorded
        QCOMPARE(r.outcome, PinOutcome::StorageError);
        QVERIFY(!r.granted());
    }

    void powerCutDuringAttemptNeverHidesAGuess_data() {
        QTest::addColumn<bool>("correct");
        QTest::newRow("wrong") << false;
        QTest::newRow("correct") << true;
    }
    void powerCutDuringAttemptNeverHidesAGuess() {
        // Two failures are on disk. Cut the power after every step of one attempt, then reboot into every disk state the cut can
        // leave: the store always loads, and it shows 2 or 3 failures (or 0 after a successful clear). Whenever the attempt got
        // as far as the PBKDF2 check (its outcome was Wrong or Granted), the counted failure was already durable.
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
            const bool checked = r.outcome == PinOutcome::Wrong || r.outcome == PinOutcome::Granted;
            if (!rig.fs->powerCut()) break;  // the attempt finished before this cut point: all cut points covered
            for (const auto& state : rig.fs->powerCutStates()) {
                ++totalStates;
                storage::DurableFiles df(*state);
                common::FakeClock clock{common::UtcMs{kT0}};
                test::SeededRandom rnd("reboot");
                SecretsStore after(df, kPath, clock, rnd, fastOptions());
                QVERIFY2(after.load().ok(), qPrintable(QStringLiteral("cut %1: store did not load").arg(cut)));
                QCOMPARE(after.pinState(), PinState::Set);
                const QJsonArray fa = QJsonDocument::fromJson(state->readAll(kPath).value()).object()
                                          .value(QStringLiteral("pinFailuresUtcMs")).toArray();
                const int n = fa.size();
                if (checked && !correct) QVERIFY2(n == 3, qPrintable(QStringLiteral("cut %1: guess lost, n=%2").arg(cut).arg(n)));
                if (checked && correct) QVERIFY2(n == 3 || n == 0, qPrintable(QStringLiteral("cut %1: n=%2").arg(cut).arg(n)));
                QVERIFY2(n == 2 || n == 3 || (correct && n == 0), qPrintable(QStringLiteral("cut %1: n=%2").arg(cut).arg(n)));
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

    void limitOfEightPrunesExpiredFirst() {
        Rig rig;
        auto s = rig.store();
        QVector<PairedDevice> devs;
        for (int i = 0; i < kMaxDevices; ++i) {
            auto p = s->addDevice(QStringLiteral("هاتف %1").arg(i));
            QVERIFY(p.ok());
            devs.append(p.value());
            rig.clock.advanceMs(kDay);
        }
        QCOMPARE(s->addDevice(QStringLiteral("زائد")).error().code, std::string(kErrDeviceLimit));
        QCOMPARE(s->devices().size(), kMaxDevices);
        // The first device goes unused for 90 days (counted from its pairing); the others keep resuming.
        rig.clock.setUtc(common::UtcMs{kT0 + 90 * kDay - 1});
        for (int i = 1; i < kMaxDevices; ++i) QVERIFY(s->resumeDevice(devs.at(i).token).ok());
        rig.clock.advanceMs(1);
        QSignalSpy removed(s.get(), &SecretsStore::deviceRemoved);
        auto p = s->addDevice(QStringLiteral("جديد"));
        QVERIFY(p.ok());
        QCOMPARE(removed.count(), 1);
        QCOMPARE(removed.at(0).at(0).toString(), devs.at(0).info.id);
        QCOMPARE(s->resumeDevice(devs.at(0).token).error().code, std::string(kErrAuthFailed));
    }

    void slidingExpiryAndCoarseLastSeenWrites() {
        Rig rig;
        auto s = rig.store();
        const PairedDevice d = s->addDevice(QStringLiteral("هاتف")).value();
        // Reconnects within a day do not write the file.
        rig.fs->resetCounters();
        for (int i = 0; i < 20; ++i) {
            rig.clock.advanceMs(kMin);
            QVERIFY(s->resumeDevice(d.token).ok());
        }
        QVERIFY(!rig.fs->log().contains(Op::Create));
        // Used every 80 days: never expires, and the persisted lastSeen moves (a restart keeps the device).
        for (int k = 1; k <= 3; ++k) {
            rig.clock.setUtc(common::UtcMs{kT0 + k * 80 * kDay});
            auto fresh = rig.store();
            QVERIFY2(fresh->resumeDevice(d.token).ok(), qPrintable(QStringLiteral("k=%1").arg(k)));
        }
        // Then 90 days unused: gone, also after a restart.
        rig.clock.setUtc(common::UtcMs{kT0 + 240 * kDay + 90 * kDay});
        auto late = rig.store();
        QCOMPARE(late->resumeDevice(d.token).error().code, std::string(kErrAuthFailed));
        QCOMPARE(rig.store()->devices().size(), 0);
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
