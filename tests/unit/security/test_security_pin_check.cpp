// The PIN check in two halves (phase 7 ruling 67): beginPinCheck() on the main thread, pinMatches() on a worker, finishPinCheck() on the
// main thread. Here: what makes a check stale, one check at a time, jobs that are dropped or kept for ever, the process killed in
// between, a real worker thread, and unavailableCode(). That both ways to check a PIN give the same answers and the same file is
// proven by test_security_secrets_store_two_step, which runs the whole SecretsStore matrix through the two halves.
#include <QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QThread>

#include <functional>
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
const QString kLastGood = QStringLiteral("/data/secrets.json.last-good");
const QString kPin = QStringLiteral("4321");
const QString kOther = QStringLiteral("1111");
constexpr std::int64_t kT0 = 1767225600000LL;

/// A disk with a PIN on it and a running store.
struct Rig {
    MemoryFileOps fs;
    common::FakeClock clock{common::UtcMs{kT0}};
    test::SeededRandom rnd{"pin-check"};
    storage::DurableFiles files{fs};
    std::unique_ptr<SecretsStore> store;

    Rig() {
        start();
        store->setPin(kPin, QString());
    }
    void start() {
        SecretsOptions o;
        o.pinIterations = 50;
        store = std::make_unique<SecretsStore>(files, kPath, clock, rnd, o);
        store->load();
    }
    PinCheckJob begin() {
        PinCheckStart s = store->beginPinCheck();
        if (!s.job || s.immediate) qFatal("beginPinCheck gave no job");
        return *s.job;
    }
    PinChangeJob beginSet(const QString& newPin) {
        PinChangeStart s = store->beginSetPin(newPin);
        if (!s.job || s.immediate) qFatal("beginSetPin gave no job");
        return *s.job;
    }
    PinChangeJob beginClear() {
        PinChangeStart s = store->beginClearPin();
        if (!s.job || s.immediate) qFatal("beginClearPin gave no job");
        return *s.job;
    }
    QByteArray beginSalt() { return rnd.bytes(kPinSaltBytes); }
    QByteArray disk() { return fs.exists(kPath) ? fs.readAll(kPath).value() : QByteArray(); }
    int failures() { return QJsonDocument::fromJson(disk()).object().value(QStringLiteral("pinFailuresUtcMs")).toArray().size(); }
};

bool wrote(const MemoryFileOps& fs) {
    return fs.log().contains(Op::Create) || fs.log().contains(Op::Replace) || fs.log().contains(Op::Remove);
}

struct StaleCause {
    const char* name;
    std::function<void(Rig&)> happen;
    PinState after;
};

const QVector<StaleCause>& staleCauses() {
    static const QVector<StaleCause> causes = {
        {"the PIN was changed", [](Rig& r) { QVERIFY(r.store->setPin(QStringLiteral("8642"), kPin).granted()); }, PinState::Set},
        {"the PIN was set to the same digits", [](Rig& r) { QVERIFY(r.store->setPin(kPin, kPin).granted()); }, PinState::Set},
        {"the PIN was cleared", [](Rig& r) { QVERIFY(r.store->clearPin(kPin).granted()); }, PinState::NotSet},
        {"cleared and set again", [](Rig& r) {
             QVERIFY(r.store->clearPin(kPin).granted());
             QVERIFY(r.store->setPin(kPin, QString()).granted());
         }, PinState::Set},
        {"USB reset: the files are removed and the store loaded", [](Rig& r) {
             QVERIFY(r.fs.remove(kPath).ok());
             QVERIFY(r.fs.remove(kLastGood).ok());
             QVERIFY(r.store->load().ok());
         }, PinState::NotSet},
        {"locked out by another check", [](Rig& r) {
             for (int i = 0; i < kPinMaxFailures; ++i) QCOMPARE(r.store->authorize(kOther).outcome, PinOutcome::Wrong);
             QVERIFY(r.store->pinLockedForMs() > 0);
         }, PinState::Set},
        {"that lockout is over again", [](Rig& r) {
             for (int i = 0; i < kPinMaxFailures; ++i) QCOMPARE(r.store->authorize(kOther).outcome, PinOutcome::Wrong);
             r.clock.advanceMs(kPinFailureWindowMs);
             QCOMPARE(r.store->pinLockedForMs(), std::int64_t(0));
         }, PinState::Set},
        {"the store was loaded again", [](Rig& r) { QVERIFY(r.store->load().ok()); }, PinState::Set},
        {"the store was loaded again and the file was locked", [](Rig& r) {
             r.fs.injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 1);
             QVERIFY(!r.store->load().ok());
         }, PinState::Set},
        {"another check took over", [](Rig& r) {
             r.clock.advanceMs(SecretsStore::kPinCheckMaxMs);
             (void)r.begin();
         }, PinState::Set},
    };
    return causes;
}

}  // namespace

class TestSecurityPinCheck : public QObject {
    Q_OBJECT
private slots:
    void rightAndWrong() {
        Rig r;
        r.fs.resetCounters();
        PinCheckJob job = r.begin();
        QVERIFY(pinMatches(kPin, job.hash));
        const PinResult ok = r.store->finishPinCheck(job, true);
        QVERIFY(ok.granted());
        QCOMPARE(ok.attemptsLeft, kPinMaxFailures);
        QVERIFY(r.fs.log().isEmpty());  // a right PIN with no failures before it touches no file (ruling 32)

        for (int i = 1; i <= kPinMaxFailures; ++i) {
            job = r.begin();
            QCOMPARE(r.failures(), i - 1);  // begin counts nothing
            QVERIFY(!pinMatches(kOther, job.hash));
            const PinResult wrong = r.store->finishPinCheck(job, false);
            QCOMPARE(wrong.outcome, PinOutcome::Wrong);
            QCOMPARE(wrong.code, std::string(kErrPinWrong));
            QCOMPARE(wrong.attemptsLeft, kPinMaxFailures - i);
            QCOMPARE(r.failures(), i);
        }
        const PinCheckStart locked = r.store->beginPinCheck();
        QVERIFY(!locked.job);
        QCOMPARE(locked.immediate->outcome, PinOutcome::Locked);
        QCOMPARE(locked.immediate->retryAfterMs, kPinFailureWindowMs);
        r.clock.advanceMs(kPinFailureWindowMs);
        QVERIFY(r.store->finishPinCheck(r.begin(), true).granted());
        QCOMPARE(r.failures(), 0);
    }

    // --- ruling 108: set, change and clear in two halves ---------------------------------------------------------------------------

    void changeRightWrongAndClear() {
        Rig r;
        const QString next = QStringLiteral("8642");
        PinChangeJob job = r.beginSet(next);
        QVERIFY(job.current && pinMatches(kPin, *job.current));
        QCOMPARE(job.iterations, 50);
        QCOMPARE(r.failures(), 0);  // begin counts nothing
        const PinResult wrong = r.store->commitPin(job, false, makePinHash(next, job.salt, job.iterations));
        QCOMPARE(wrong.outcome, PinOutcome::Wrong);
        QCOMPARE(r.failures(), 1);
        QVERIFY(r.store->authorize(kPin).granted());  // the PIN stays
        job = r.beginSet(next);
        QVERIFY(r.store->commitPin(job, true, makePinHash(next, job.salt, job.iterations)).granted());
        QCOMPARE(r.store->authorize(kPin).outcome, PinOutcome::Wrong);
        QVERIFY(r.store->authorize(next).granted());
        QCOMPARE(r.store->commitPin(job, true, makePinHash(next, job.salt, job.iterations)).outcome, PinOutcome::TryAgain);  // once only

        job = r.beginClear();
        QVERIFY(job.clear && job.salt.isEmpty());
        QCOMPARE(r.store->commitClearPin(job, false).outcome, PinOutcome::Wrong);
        QCOMPARE(r.store->pinState(), PinState::Set);
        job = r.beginClear();
        QSignalSpy cleared(r.store.get(), &SecretsStore::pinStateChanged);
        QVERIFY(r.store->commitClearPin(job, true).granted());
        QCOMPARE(r.store->pinState(), PinState::NotSet);
        QCOMPARE(cleared.count(), 1);
        QCOMPARE(r.failures(), 0);

        // the first PIN: nothing to check, `currentMatched` does not matter
        job = r.beginSet(kPin);
        QVERIFY(!job.current);
        QSignalSpy set(r.store.get(), &SecretsStore::pinStateChanged);
        QVERIFY(r.store->commitPin(job, false, makePinHash(kPin, job.salt, job.iterations)).granted());
        QCOMPARE(set.count(), 1);
        QVERIFY(r.store->authorize(kPin).granted());
    }

    void changeStaleCommitsNothing_data() { staleCheckGrantsAndCountsNothing_data(); }
    void changeStaleCommitsNothing() {
        QFETCH(int, cause);
        QFETCH(bool, matched);
        for (const bool clear : {false, true}) {
            Rig r;
            const QString next = QStringLiteral("8642");
            const PinChangeJob job = clear ? r.beginClear() : r.beginSet(next);
            staleCauses().at(cause).happen(r);
            if (QTest::currentTestFailed()) return;
            const QByteArray before = r.disk();
            r.fs.resetCounters();
            const PinResult result = clear ? r.store->commitClearPin(job, matched)
                                           : r.store->commitPin(job, matched, makePinHash(next, job.salt, job.iterations));
            QCOMPARE(result.outcome, PinOutcome::TryAgain);
            QCOMPARE(result.code, std::string(kErrPinCheckStale));
            QVERIFY(!wrote(r.fs));
            QCOMPARE(r.disk(), before);
            QCOMPARE(r.store->pinState(), staleCauses().at(cause).after);
        }
    }

    // Set while no PIN was there, and a PIN came meanwhile: the new one must not go over it unasked.
    void firstSetIsStaleWhenAPinAppeared() {
        Rig r;
        QVERIFY(r.store->clearPin(kPin).granted());
        const PinChangeJob job = r.beginSet(QStringLiteral("8642"));
        QVERIFY(r.store->setPin(QStringLiteral("1357"), QString()).granted());
        QCOMPARE(r.store->commitPin(job, false, makePinHash(QStringLiteral("8642"), job.salt, job.iterations)).outcome, PinOutcome::TryAgain);
        QVERIFY(r.store->authorize(QStringLiteral("1357")).granted());
    }

    void changeAnswersWithoutAJob() {
        Rig r;
        r.fs.resetCounters();
        PinChangeStart s = r.store->beginSetPin(QStringLiteral("12"));
        QVERIFY(!s.job);
        QCOMPARE(s.immediate->outcome, PinOutcome::BadFormat);
        s = r.store->beginSetPin(QStringLiteral("١٢٣٤"));  // Arabic-Indic digits
        QCOMPARE(s.immediate->outcome, PinOutcome::BadFormat);
        QVERIFY(r.fs.log().isEmpty());
        QCOMPARE(r.failures(), 0);
        for (int i = 0; i < kPinMaxFailures; ++i) QCOMPARE(r.store->authorize(kOther).outcome, PinOutcome::Wrong);
        for (const bool clear : {false, true}) {
            s = clear ? r.store->beginClearPin() : r.store->beginSetPin(QStringLiteral("8642"));
            QVERIFY(!s.job);  // a lockout costs no PBKDF2
            QCOMPARE(s.immediate->outcome, PinOutcome::Locked);
        }
        QCOMPARE(r.failures(), kPinMaxFailures);
        r.clock.advanceMs(kPinFailureWindowMs);
        QVERIFY(r.store->clearPin(kPin).granted());
        s = r.store->beginClearPin();
        QCOMPARE(s.immediate->outcome, PinOutcome::NotSet);
        r.fs.putDurable(kPath, QByteArray("{\"schema\":2}"));
        r.start();
        s = r.store->beginSetPin(QStringLiteral("8642"));
        QCOMPARE(s.immediate->outcome, PinOutcome::Unavailable);
    }

    // A hash that was not made for this job is refused before anything is counted or changed; a new PIN of the wrong format costs no attempt.
    void onlyTheJobsOwnHashIsTaken() {
        Rig r;
        const QString next = QStringLiteral("8642");
        PinChangeJob job = r.beginSet(next);
        const QByteArray before = r.disk();
        QByteArray otherSalt = job.salt;
        otherSalt[0] = char(otherSalt[0] ^ 1);
        QCOMPARE(r.store->commitPin(job, false, makePinHash(next, otherSalt, job.iterations)).code, std::string(kErrInternal));
        job = r.beginSet(next);
        QCOMPARE(r.store->commitPin(job, true, makePinHash(next, job.salt, job.iterations + 1)).code, std::string(kErrInternal));
        job = r.beginSet(next);
        QCOMPARE(r.store->commitPin(job, true, common::Error{kErrInternal, "no hash"}).code, std::string(kErrInternal));
        job = r.beginSet(next);
        const PinResult format = r.store->commitPin(job, false, makePinHash(QStringLiteral("12"), job.salt, job.iterations));
        QCOMPARE(format.outcome, PinOutcome::BadFormat);
        QCOMPARE(r.disk(), before);
        QCOMPARE(r.failures(), 0);
        // a set job is no clear job and the other way round
        job = r.beginSet(next);
        QCOMPARE(r.store->commitClearPin(job, true).code, std::string(kErrInternal));
        job = r.beginClear();
        QCOMPARE(r.store->commitPin(job, true, makePinHash(next, r.beginSalt(), 50)).code, std::string(kErrInternal));
        QCOMPARE(r.disk(), before);
        QVERIFY(r.store->authorize(kPin).granted());
    }

    // Checks and changes share the one place; the synchronous calls do not take it, and a change made by them ends the running one.
    void oneCheckOrChangeAtATime() {
        Rig r;
        const PinCheckJob check = r.begin();
        QCOMPARE(r.store->beginSetPin(QStringLiteral("8642")).immediate->outcome, PinOutcome::Busy);
        QCOMPARE(r.store->beginClearPin().immediate->outcome, PinOutcome::Busy);
        QVERIFY(r.store->finishPinCheck(check, true).granted());
        const PinChangeJob change = r.beginClear();
        QCOMPARE(r.store->beginPinCheck().immediate->outcome, PinOutcome::Busy);
        QCOMPARE(r.store->beginSetPin(QStringLiteral("8642")).immediate->outcome, PinOutcome::Busy);
        QVERIFY(r.store->setPin(QStringLiteral("8642"), kPin).granted());
        QCOMPARE(r.store->commitClearPin(change, true).outcome, PinOutcome::TryAgain);
        QCOMPARE(r.store->pinState(), PinState::Set);
        {  // a dropped job frees the place at once
            const PinChangeStart dropped = r.store->beginSetPin(kPin);
            QVERIFY(dropped.job.has_value());
        }
        QVERIFY(r.begin().ticket);
    }

    // As in finishPinCheck: what happened between begin and commit is looked at again before the current PIN is counted.
    void commitLooksAtTheLogAgain() {
        {  // another check left a failure that is not on the disk: nothing is checked before it is saved
            Rig r;
            const PinChangeJob job = r.beginClear();
            r.fs.injectFailure(Op::Create, QString(), storage::kErrNoSpace, 1000000);
            QCOMPARE(r.store->authorize(kOther).outcome, PinOutcome::StorageError);
            const PinResult denied = r.store->commitClearPin(job, true);
            QCOMPARE(denied.outcome, PinOutcome::StorageError);
            r.fs.clearFailures();
            QCOMPARE(r.store->pinState(), PinState::Set);
        }
        {  // the clock went back and brought a lockout back: not a guess, not counted, nothing changed
            Rig r;
            for (int i = 0; i < kPinMaxFailures; ++i) QCOMPARE(r.store->authorize(kOther).outcome, PinOutcome::Wrong);
            r.clock.advanceMs(kPinFailureWindowMs);
            const QString next = QStringLiteral("8642");
            const PinChangeJob job = r.beginSet(next);
            r.clock.advanceMs(-kPinFailureWindowMs);
            QCOMPARE(r.store->commitPin(job, true, makePinHash(next, job.salt, job.iterations)).outcome, PinOutcome::TryAgain);
            QCOMPARE(r.failures(), kPinMaxFailures);
            r.clock.advanceMs(kPinFailureWindowMs);
            QVERIFY(r.store->authorize(kPin).granted());
        }
    }

    void changeOnAWorkerThread() {
        Rig r;
        const QString next = QStringLiteral("8642");
        const PinChangeJob job = r.beginSet(next);
        bool matched = false;
        common::Result<PinHash> hash = common::Error{kErrInternal, "not yet"};
        std::unique_ptr<QThread> worker(QThread::create([current = *job.current, salt = job.salt, iterations = job.iterations, next, &matched, &hash] {
            matched = pinMatches(kPin, current);
            hash = makePinHash(next, salt, iterations);
        }));
        worker->start();
        for (int i = 0; i < 20; ++i) (void)r.store->addDevice(QStringLiteral("هاتف"));
        QVERIFY(worker->wait(30000));
        QVERIFY(r.store->commitPin(job, matched, hash).granted());
        QVERIFY(r.store->authorize(next).granted());
    }

    void answersWithoutAJob() {
        Rig r;
        QVERIFY(r.store->clearPin(kPin).granted());
        PinCheckStart s = r.store->beginPinCheck();
        QVERIFY(!s.job && s.immediate->granted());  // no PIN is set: open, as authorize() says

        r.fs.putDurable(kPath, QByteArray("{\"schema\":2}"));
        r.start();
        s = r.store->beginPinCheck();
        QVERIFY(!s.job);
        QCOMPARE(s.immediate->outcome, PinOutcome::Unavailable);
        QCOMPARE(s.immediate->code, std::string(kErrReadOnly));
    }

    void staleCheckGrantsAndCountsNothing_data() {
        QTest::addColumn<int>("cause");
        QTest::addColumn<bool>("matched");
        for (int i = 0; i < staleCauses().size(); ++i) {
            QTest::newRow(QByteArray(staleCauses().at(i).name).append(", wrong PIN").constData()) << i << false;
            QTest::newRow(QByteArray(staleCauses().at(i).name).append(", right PIN").constData()) << i << true;
        }
    }
    void staleCheckGrantsAndCountsNothing() {
        QFETCH(int, cause);
        QFETCH(bool, matched);
        Rig r;
        const PinCheckJob job = r.begin();
        staleCauses().at(cause).happen(r);
        if (QTest::currentTestFailed()) return;
        const QByteArray before = r.disk();
        r.fs.resetCounters();
        const PinResult result = r.store->finishPinCheck(job, matched);
        QCOMPARE(result.outcome, PinOutcome::TryAgain);
        QCOMPARE(result.code, std::string(kErrPinCheckStale));
        QVERIFY(!result.granted());
        QVERIFY(!wrote(r.fs));
        QCOMPARE(r.disk(), before);
        QCOMPARE(r.store->pinState(), staleCauses().at(cause).after);
    }

    // A lockout whose last failure could not be saved ends the running check as well; saving that failure later is not a new count.
    void lockoutThatCouldNotBeSavedMakesItStale() {
        Rig r;
        for (int i = 1; i < kPinMaxFailures; ++i) QCOMPARE(r.store->authorize(kOther).outcome, PinOutcome::Wrong);
        const PinCheckJob job = r.begin();
        r.fs.injectFailure(Op::Create, QString(), storage::kErrNoSpace, 1000000);
        QCOMPARE(r.store->authorize(kOther).outcome, PinOutcome::StorageError);
        r.fs.clearFailures();
        QCOMPARE(r.store->finishPinCheck(job, true).outcome, PinOutcome::TryAgain);
        QCOMPARE(r.store->beginPinCheck().immediate->outcome, PinOutcome::Locked);
        QCOMPARE(r.failures(), kPinMaxFailures);
    }

    // Every way a check can be over already, or never was one.
    void jobsThatAreNotTheRunningCheck() {
        Rig r;
        const PinCheckJob job = r.begin();
        QVERIFY(r.store->finishPinCheck(job, true).granted());
        QCOMPARE(r.store->finishPinCheck(job, true).outcome, PinOutcome::TryAgain);
        QCOMPARE(r.store->finishPinCheck(job, false).outcome, PinOutcome::TryAgain);
        QCOMPARE(r.store->finishPinCheck(PinCheckJob(), true).outcome, PinOutcome::TryAgain);
        Rig other;
        const PinCheckJob running = r.begin();
        QCOMPARE(r.store->finishPinCheck(other.begin(), true).outcome, PinOutcome::TryAgain);
        QCOMPARE(r.store->finishPinCheck(running, false).outcome, PinOutcome::Wrong);  // the running one is not disturbed
        QCOMPARE(r.failures(), 1);
    }

    // The clock goes back between the halves: failures that had expired count again and the gate is locked. Not a guess, not counted.
    void lockoutBroughtBackByTheClock() {
        Rig r;
        for (int i = 0; i < kPinMaxFailures; ++i) QCOMPARE(r.store->authorize(kOther).outcome, PinOutcome::Wrong);
        r.clock.advanceMs(kPinFailureWindowMs);
        const PinCheckJob job = r.begin();
        r.clock.advanceMs(-kPinFailureWindowMs);
        QCOMPARE(r.store->finishPinCheck(job, true).outcome, PinOutcome::TryAgain);
        QCOMPARE(r.failures(), kPinMaxFailures);
        QCOMPARE(r.store->beginPinCheck().immediate->outcome, PinOutcome::Locked);
    }

    // What leaves the PIN as it is does not disturb a check.
    void otherWorkDoesNotMakeItStale() {
        Rig r;
        PinCheckJob job = r.begin();
        const PairedDevice phone = r.store->addDevice(QStringLiteral("هاتف")).value();
        QVERIFY(r.store->resumeDevice(phone.token).ok());
        QCOMPARE(r.store->pinState(), PinState::Set);
        QVERIFY(!r.store->retryIfDue());
        QCOMPARE(r.store->setPin(QStringLiteral("12"), kPin).outcome, PinOutcome::BadFormat);
        QCOMPARE(r.store->setPin(QStringLiteral("9999"), kOther).outcome, PinOutcome::Wrong);  // counted, the PIN stays
        QCOMPARE(r.store->finishPinCheck(job, false).attemptsLeft, kPinMaxFailures - 2);        // both are counted
        QCOMPARE(r.failures(), 2);
        job = r.begin();
        QVERIFY(r.store->revokeDevice(phone.info.id).ok());
        QVERIFY(r.store->finishPinCheck(job, true).granted());
        QCOMPARE(r.failures(), 0);
    }

    // authorize() looks at no PIN while a failure is not on the disk; the second half must not either.
    void unsavedFailureOfAnotherCheckComesFirst() {
        Rig r;
        const PinCheckJob job = r.begin();
        r.fs.injectFailure(Op::Create, QString(), storage::kErrNoSpace, 1000000);
        QCOMPARE(r.store->authorize(kOther).outcome, PinOutcome::StorageError);
        const PinResult denied = r.store->finishPinCheck(job, true);
        QCOMPARE(denied.outcome, PinOutcome::StorageError);
        QCOMPARE(denied.code, std::string(kErrStorage));
        QCOMPARE(r.store->beginPinCheck().immediate->outcome, PinOutcome::StorageError);
        r.fs.clearFailures();
        QCOMPARE(r.store->finishPinCheck(r.begin(), false).attemptsLeft, kPinMaxFailures - 2);
    }

    void killedBetweenBeginAndFinish() {
        Rig r;
        QCOMPARE(r.store->authorize(kOther).outcome, PinOutcome::Wrong);
        const QByteArray before = r.disk();
        r.fs.resetCounters();
        {
            const PinCheckJob job = r.begin();
            r.store.reset();
        }
        QVERIFY(!wrote(r.fs));
        QCOMPARE(r.disk(), before);
        r.start();
        QCOMPARE(r.store->finishPinCheck(r.begin(), false).attemptsLeft, kPinMaxFailures - 2);  // not counted, and nothing forgotten
    }

    void oneCheckAtATime() {
        Rig r;
        const PinCheckJob job = r.begin();
        for (int i = 0; i < 10; ++i) {
            r.fs.resetCounters();
            const PinCheckStart second = r.store->beginPinCheck();
            QVERIFY(!second.job);
            QCOMPARE(second.immediate->outcome, PinOutcome::Busy);
            QCOMPARE(second.immediate->code, std::string(kErrPinCheckBusy));
            QVERIFY(r.fs.log().isEmpty());
        }
        QCOMPARE(r.store->finishPinCheck(job, false).attemptsLeft, kPinMaxFailures - 1);  // Busy made nothing stale and counted nothing
        QVERIFY(r.store->finishPinCheck(r.begin(), true).granted());
        // A check that went stale keeps nobody out.
        const PinCheckJob old = r.begin();
        QVERIFY(r.store->setPin(kPin, kPin).granted());
        QVERIFY(r.store->finishPinCheck(r.begin(), true).granted());
        QCOMPARE(r.store->finishPinCheck(old, true).outcome, PinOutcome::TryAgain);
    }

    void droppedJobFreesThePlaceAtOnce() {
        Rig r;
        for (int i = 0; i < 3; ++i) {
            const PinCheckStart dropped = r.store->beginPinCheck();
            QVERIFY(dropped.job.has_value());
        }
        QCOMPARE(r.failures(), 0);
        QVERIFY(r.store->finishPinCheck(r.begin(), true).granted());
    }

    void jobKeptForEverIsTakenOver() {
        for (const std::int64_t at : {SecretsStore::kPinCheckMaxMs + 0, std::int64_t(-1)}) {  // the time passes, or the clock is set back
            Rig r;
            const PinCheckJob kept = r.begin();
            r.clock.advanceMs(SecretsStore::kPinCheckMaxMs - 1);
            QCOMPARE(r.store->beginPinCheck().immediate->outcome, PinOutcome::Busy);
            r.clock.setUtc(common::UtcMs{kT0 + at});
            const PinCheckJob next = r.begin();
            QCOMPARE(r.store->finishPinCheck(kept, true).outcome, PinOutcome::TryAgain);
            QCOMPARE(r.store->finishPinCheck(next, false).outcome, PinOutcome::Wrong);
        }
        // Slow, but nobody else asked: the answer still counts.
        Rig r;
        const PinCheckJob slow = r.begin();
        r.clock.advanceMs(10 * SecretsStore::kPinCheckMaxMs);
        QVERIFY(r.store->finishPinCheck(slow, true).granted());
    }

    // The real thing: the worker has a copy of the hash while the main thread goes on using (and then deleting) the store.
    void onAWorkerThread() {
        Rig r;
        for (const bool right : {true, false}) {
            const PinCheckJob job = r.begin();
            bool matched = !right;
            std::unique_ptr<QThread> worker(
                QThread::create([hash = job.hash, pin = right ? kPin : kOther, &matched] { matched = pinMatches(pin, hash); }));
            worker->start();
            for (int i = 0; i < 20; ++i) (void)r.store->addDevice(QStringLiteral("هاتف"));
            QVERIFY(worker->wait(30000));
            QCOMPARE(r.store->finishPinCheck(job, matched).outcome, right ? PinOutcome::Granted : PinOutcome::Wrong);
        }
        const PinHash hash = r.begin().hash;
        bool matched = false;
        std::unique_ptr<QThread> worker(QThread::create([hash, &matched] { matched = pinMatches(kPin, hash); }));
        worker->start();
        r.store.reset();
        QVERIFY(worker->wait(30000));
        QVERIFY(matched);
    }

    void unavailableCodeNamesTheReason() {
        Rig r;
        QCOMPARE(r.store->unavailableCode(), std::string());
        r.fs.injectFailure(Op::ReadAll, kPath, storage::kErrIo, 1000);
        r.start();
        r.fs.resetCounters();
        QCOMPARE(r.store->unavailableCode(), std::string(storage::kErrTransient));
        QVERIFY(r.fs.log().isEmpty());  // a question, not a read
        r.fs.clearFailures();
        QCOMPARE(r.store->pinState(), PinState::Set);
        QCOMPARE(r.store->unavailableCode(), std::string());  // the old reason is gone

        r.fs.putDurable(kPath, QByteArray("{\"schema\":2}"));
        r.start();
        QCOMPARE(r.store->unavailableCode(), std::string(kErrReadOnly));
        r.fs.putDurable(kPath, QByteArray("{torn"));
        r.fs.putDurable(kLastGood, QByteArray("{torn"));
        r.start();
        QCOMPARE(r.store->unavailableCode(), std::string(kErrUnavailable));
        SecretsStore never(r.files, kPath, r.clock, r.rnd);
        QCOMPARE(never.unavailableCode(), std::string(kErrUnavailable));
    }
};

QTEST_APPLESS_MAIN(TestSecurityPinCheck)
#include "test_security_pin_check.moc"
