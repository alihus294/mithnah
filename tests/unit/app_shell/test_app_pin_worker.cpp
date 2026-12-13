// shell::PinCheck (rulings 67 and 68): the PIN check in two halves around a worker thread. The worker is held with a latch so each case
// can act while PBKDF2 "is running": the UI thread keeps ticking, a cancel or a deleted checker frees the store's one place at once,
// a deleted store and a stale or busy check end without a grant, and nothing is counted for a result that goes nowhere.
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSemaphore>
#include <QTest>
#include <QThread>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <memory>
#include <optional>

#include "common/clock.h"
#include "security/pin.h"
#include "security/secrets_store.h"
#include "shell/pin_check.h"
#include "storage/atomic_file.h"
#include "storage/memory_file_ops.h"

using namespace mithnah;
using namespace mithnah::shell;

namespace {

const QString kPath = QStringLiteral("/data/secrets.json");

/// The worker blocks on `release` after saying it arrived; the destructor lets it go so no test leaves a stuck pool thread behind.
struct Gate {
    QSemaphore entered;
    QSemaphore release;
    std::atomic<QThread*> workerThread{nullptr};
    std::atomic<int> calls{0};
    ~Gate() { release.release(1000); }
    PinCheck::Matcher matcher() {
        return [this](const QString& pin, const security::PinHash& hash) {
            workerThread = QThread::currentThread();
            ++calls;
            entered.release();
            release.acquire();
            return security::pinMatches(pin, hash);
        };
    }
    bool waitEntered() { return entered.tryAcquire(1, 10000); }
};

struct Rig {
    std::unique_ptr<storage::MemoryFileOps> fs = std::make_unique<storage::MemoryFileOps>();
    common::FakeClock clock{common::UtcMs{1767225600000LL}};
    std::unique_ptr<storage::DurableFiles> df = std::make_unique<storage::DurableFiles>(*fs);
    std::unique_ptr<security::SecretsStore> s;
    Rig() {
        security::SecretsOptions o;
        o.pinIterations = 50;
        s = std::make_unique<security::SecretsStore>(*df, kPath, clock, security::systemRandom(), o);
        QVERIFY(s->load().ok());
        QVERIFY(s->setPin(QStringLiteral("2468"), QString()).granted());
    }
    int failuresOnDisk() {
        const auto bytes = fs->readAll(kPath);
        if (!bytes) return -1;
        return QJsonDocument::fromJson(bytes.value()).object().value(QStringLiteral("pinFailuresUtcMs")).toArray().size();
    }
};

/// Collects what `done` was called with.
struct Answers {
    std::vector<security::PinResult> got;
    PinCheck::Done sink() {
        return [this](const security::PinResult& r) { got.push_back(r); };
    }
};

void settle() {
    QThreadPool::globalInstance()->waitForDone();
    QTest::qWait(30);   // queued completions of workers that finished
}

}  // namespace

class TestAppPinWorker : public QObject {
    Q_OBJECT
private slots:
    void rightAndWrongPinsAnswerAsAuthorizeWould() {
        Rig r;
        PinCheck check(r.s.get());
        Answers a;
        check.start(QStringLiteral("1357"), a.sink());
        QVERIFY(check.running());
        QTRY_COMPARE_WITH_TIMEOUT(int(a.got.size()), 1, 10000);
        QCOMPARE(a.got[0].outcome, security::PinOutcome::Wrong);
        QCOMPARE(a.got[0].attemptsLeft, 4);
        QCOMPARE(a.got[0].code, std::string(security::kErrPinWrong));
        QCOMPARE(r.failuresOnDisk(), 1);
        QVERIFY(!check.running());
        check.start(QStringLiteral("2468"), a.sink());
        QTRY_COMPARE_WITH_TIMEOUT(int(a.got.size()), 2, 10000);
        QVERIFY(a.got[1].granted());
        QCOMPARE(r.failuresOnDisk(), 0);   // a right PIN after failures clears them, as authorize() does
    }

    void theWorkerIsAnotherThreadAndTheUiThreadKeepsTicking() {
        Rig r;
        Gate gate;
        PinCheck check(r.s.get());
        check.setMatcher(gate.matcher());
        int ticks = 0;
        QTimer timer;
        timer.setInterval(5);
        connect(&timer, &QTimer::timeout, [&] { ++ticks; });
        timer.start();
        Answers a;
        check.start(QStringLiteral("2468"), a.sink());
        QVERIFY(gate.waitEntered());
        QVERIFY(gate.workerThread.load() != QThread::currentThread());
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 150) QTest::qWait(5);   // the worker is held for these 150 ms
        QVERIFY2(ticks >= 8, qPrintable(QString::number(ticks)));
        QVERIFY(a.got.empty());
        QVERIFY(check.running());
        gate.release.release();
        QTRY_COMPARE_WITH_TIMEOUT(int(a.got.size()), 1, 10000);
        QVERIFY(a.got[0].granted());
        QCOMPARE(gate.calls.load(), 1);
    }

    void cancelFreesTheStoreAtOnceAndTheLateResultGoesNowhere() {
        Rig r;
        Gate gate;
        PinCheck check(r.s.get());
        check.setMatcher(gate.matcher());
        Answers a;
        check.start(QStringLiteral("2468"), a.sink());
        QVERIFY(gate.waitEntered());
        // another gate meanwhile would be told Busy
        QVERIFY(r.s->beginPinCheck().immediate.has_value());
        check.cancel();
        QVERIFY(!check.running());
        {
            security::PinCheckStart next = r.s->beginPinCheck();
            QVERIFY2(next.job.has_value(), "a cancelled check left the store busy");
        }
        gate.release.release();
        settle();
        QVERIFY(a.got.empty());
        QCOMPARE(r.failuresOnDisk(), 0);
        QCOMPARE(r.s->pinLockedForMs(), std::int64_t(0));
    }

    void aDeletedCheckerFreesTheStoreAndNothingIsCalled() {
        Rig r;
        Gate gate;
        Answers a;
        {
            auto check = std::make_unique<PinCheck>(r.s.get());
            check->setMatcher(gate.matcher());
            check->start(QStringLiteral("1357"), a.sink());   // a WRONG pin: its late answer must not be counted either
            QVERIFY(gate.waitEntered());
        }
        QVERIFY2(r.s->beginPinCheck().job.has_value(), "a deleted checker left the store busy");
        gate.release.release();
        settle();
        QVERIFY(a.got.empty());
        QCOMPARE(r.failuresOnDisk(), 0);
    }

    void aDeletedStoreEndsTheCheckUnavailableWithoutACrash() {
        auto r = std::make_unique<Rig>();
        Gate gate;
        PinCheck check(r->s.get());
        check.setMatcher(gate.matcher());
        Answers a;
        check.start(QStringLiteral("2468"), a.sink());
        QVERIFY(gate.waitEntered());
        r.reset();   // the store (and its files) are gone while the worker runs
        gate.release.release();
        QTRY_COMPARE_WITH_TIMEOUT(int(a.got.size()), 1, 10000);
        QCOMPARE(a.got[0].outcome, security::PinOutcome::Unavailable);
        QVERIFY(!a.got[0].granted());
        // and a checker with no store at all is the same
        PinCheck none(nullptr);
        Answers b;
        none.start(QStringLiteral("2468"), b.sink());
        QCOMPARE(int(b.got.size()), 1);
        QCOMPARE(b.got[0].outcome, security::PinOutcome::Unavailable);
    }

    void aStaleCheckAsksToTryAgainWhateverTheWorkerSaid() {
        Rig r;
        Gate gate;
        PinCheck check(r.s.get());
        check.setMatcher(gate.matcher());
        Answers a;
        check.start(QStringLiteral("2468"), a.sink());
        QVERIFY(gate.waitEntered());
        QVERIFY(r.s->load().ok());   // load() makes every running check stale
        gate.release.release();
        QTRY_COMPARE_WITH_TIMEOUT(int(a.got.size()), 1, 10000);
        QCOMPARE(a.got[0].outcome, security::PinOutcome::TryAgain);
        QVERIFY(!a.got[0].granted());
        QCOMPARE(r.failuresOnDisk(), 0);
        // a wrong PIN that went stale is not counted either
        Gate gate2;
        check.setMatcher(gate2.matcher());
        check.start(QStringLiteral("1357"), a.sink());
        QVERIFY(gate2.waitEntered());
        QVERIFY(r.s->load().ok());
        gate2.release.release();
        QTRY_COMPARE_WITH_TIMEOUT(int(a.got.size()), 2, 10000);
        QCOMPARE(a.got[1].outcome, security::PinOutcome::TryAgain);
        QCOMPARE(r.failuresOnDisk(), 0);
    }

    void aSecondCheckWhileOneRunsIsBusyAndAnsweredAtOnce() {
        Rig r;
        Gate gate;
        PinCheck first(r.s.get());
        first.setMatcher(gate.matcher());
        Answers a;
        first.start(QStringLiteral("2468"), a.sink());
        QVERIFY(gate.waitEntered());
        PinCheck second(r.s.get());
        Answers b;
        second.start(QStringLiteral("2468"), b.sink());
        QCOMPARE(int(b.got.size()), 1);   // no worker needed for a refusal: answered before start() returned
        QCOMPARE(b.got[0].outcome, security::PinOutcome::Busy);
        QVERIFY(!second.running());
        QCOMPARE(gate.calls.load(), 1);
        gate.release.release();
        QTRY_COMPARE_WITH_TIMEOUT(int(a.got.size()), 1, 10000);
        QVERIFY(a.got[0].granted());   // the first one is not harmed by the refusal
        QCOMPARE(r.failuresOnDisk(), 0);
    }

    void startingAgainCancelsTheRunningCheck() {
        Rig r;
        Gate gate;
        PinCheck check(r.s.get());
        check.setMatcher(gate.matcher());
        Answers first, second;
        check.start(QStringLiteral("1357"), first.sink());
        QVERIFY(gate.waitEntered());
        check.start(QStringLiteral("2468"), second.sink());   // the first is dropped, the place is taken over by the new check
        gate.release.release(2);
        QTRY_COMPARE_WITH_TIMEOUT(int(second.got.size()), 1, 10000);
        QVERIFY(second.got[0].granted());
        settle();
        QVERIFY(first.got.empty());
        QCOMPARE(r.failuresOnDisk(), 0);
    }

    void doneMayStartTheNextCheck() {
        Rig r;
        PinCheck check(r.s.get());
        Answers a;
        bool again = true;
        check.start(QStringLiteral("1357"), [&](const security::PinResult& res) {
            a.got.push_back(res);
            if (again) {
                again = false;
                check.start(QStringLiteral("2468"), a.sink());   // the job of the finished check is already gone: not Busy
            }
        });
        QTRY_COMPARE_WITH_TIMEOUT(int(a.got.size()), 2, 10000);
        QCOMPARE(a.got[0].outcome, security::PinOutcome::Wrong);
        QVERIFY(a.got[1].granted());
    }

    void noPinSetAnswersAtOnceWithoutAWorker() {
        Rig r;
        QVERIFY(r.s->clearPin(QStringLiteral("2468")).granted());
        Gate gate;
        PinCheck check(r.s.get());
        check.setMatcher(gate.matcher());
        Answers a;
        check.start(QString(), a.sink());
        QCOMPARE(int(a.got.size()), 1);
        QVERIFY(a.got[0].granted());
        QCOMPARE(gate.calls.load(), 0);
    }
};

QTEST_MAIN(TestAppPinWorker)
#include "test_app_pin_worker.moc"
