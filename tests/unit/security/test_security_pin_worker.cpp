// PinWorker (core/security/pin_worker.h, phase 7 ruling 108): the app's one way to check, set, change and clear the PIN, with PBKDF2 on a
// worker thread and the answer on the main thread. Here: the three calls with right and wrong PINs, answers that need no worker, the
// worker really runs elsewhere and done really comes back here, cancel and a new call drop the old answer and free the store's place at
// once, and a store or a PinWorker deleted while the worker runs.
#include <QtTest>

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSemaphore>
#include <QThread>
#include <QThreadPool>

#include <atomic>
#include <memory>
#include <optional>

#include "common/clock.h"
#include "security/pin_worker.h"
#include "security/secrets_store.h"
#include "storage/memory_file_ops.h"
#include "test_random.h"

using namespace mithnah;
using namespace mithnah::security;
using storage::MemoryFileOps;

namespace {

const QString kPath = QStringLiteral("/data/secrets.json");
const QString kPin = QStringLiteral("4321");
const QString kOther = QStringLiteral("1111");
const QString kNext = QStringLiteral("8642");
constexpr std::int64_t kT0 = 1767225600000LL;

struct Rig {
    MemoryFileOps fs;
    common::FakeClock clock{common::UtcMs{kT0}};
    test::SeededRandom rnd{"pin-worker"};
    storage::DurableFiles files{fs};
    std::unique_ptr<SecretsStore> store;
    std::unique_ptr<PinWorker> worker;

    explicit Rig(bool withPin = true) {
        SecretsOptions o;
        o.pinIterations = 50;
        store = std::make_unique<SecretsStore>(files, kPath, clock, rnd, o);
        store->load();
        if (withPin && !store->setPin(kPin, QString()).granted()) qFatal("no PIN");
        worker = std::make_unique<PinWorker>(store.get());
    }
    QByteArray disk() { return fs.exists(kPath) ? fs.readAll(kPath).value() : QByteArray(); }
    int failures() { return QJsonDocument::fromJson(disk()).object().value(QStringLiteral("pinFailuresUtcMs")).toArray().size(); }
};

/// What done delivered, and on which thread.
struct Answer {
    std::optional<PinResult> result;
    int calls = 0;
    QThread* thread = nullptr;
    PinWorker::Done done() {
        return [this](const PinResult& r) {
            result = r;
            ++calls;
            thread = QThread::currentThread();
        };
    }
};

/// Holds the worker until released, and records its thread.
struct Gate {
    QSemaphore entered;
    QSemaphore release;
    std::atomic<QThread*> thread{nullptr};
    std::function<void()> hook() {
        return [this] {
            thread = QThread::currentThread();
            entered.release();
            release.acquire();
        };
    }
};

bool waitFor(const Answer& a) {
    QElapsedTimer t;
    t.start();
    while (a.calls == 0 && t.elapsed() < 30000) QTest::qWait(5);
    return a.calls > 0;
}

}  // namespace

class TestSecurityPinWorker : public QObject {
    Q_OBJECT
private slots:
    void cleanup() { QThreadPool::globalInstance()->waitForDone(30000); }

    void checkRightAndWrong() {
        Rig r;
        for (const bool right : {false, true}) {
            Answer a;
            Gate g;
            r.worker->setWorkerHook(g.hook());
            r.worker->checkPin(right ? kPin : kOther, a.done());
            QVERIFY(r.worker->running());
            QVERIFY(g.entered.tryAcquire(1, 30000));
            QCOMPARE(a.calls, 0);  // nothing comes back while the worker works
            g.release.release();
            QVERIFY(waitFor(a));
            QCOMPARE(a.calls, 1);
            QVERIFY(g.thread != QThread::currentThread());  // PBKDF2 ran elsewhere
            QCOMPARE(a.thread, QThread::currentThread());   // the answer came back here
            QCOMPARE(a.result->outcome, right ? PinOutcome::Granted : PinOutcome::Wrong);
            QVERIFY(!r.worker->running());
        }
        QCOMPARE(r.failures(), 0);  // the right PIN cleared the one failure
    }

    void changeAndRemove() {
        Rig r;
        Answer wrong;
        r.worker->changePin(kNext, kOther, wrong.done());
        QVERIFY(waitFor(wrong));
        QCOMPARE(wrong.result->outcome, PinOutcome::Wrong);
        QCOMPARE(r.failures(), 1);
        QVERIFY(r.store->authorize(kPin).granted());

        Answer changed;
        r.worker->changePin(kNext, kPin, changed.done());
        QVERIFY(waitFor(changed));
        QVERIFY(changed.result->granted());
        QCOMPARE(r.store->authorize(kPin).outcome, PinOutcome::Wrong);
        QVERIFY(r.store->authorize(kNext).granted());

        Answer removed;
        r.worker->removePin(kNext, removed.done());
        QVERIFY(waitFor(removed));
        QVERIFY(removed.result->granted());
        QCOMPARE(r.store->pinState(), PinState::NotSet);

        Answer first;  // the first PIN: the current one is not looked at
        r.worker->changePin(kPin, QStringLiteral("garbage"), first.done());
        QVERIFY(waitFor(first));
        QVERIFY(first.result->granted());
        QVERIFY(r.store->authorize(kPin).granted());

        Answer check;
        r.worker->checkPin(kPin, check.done());
        QVERIFY(waitFor(check));
        QVERIFY(check.result->granted());
    }

    // Answers that need no worker come before the call returns, and nothing is counted for them.
    void immediateAnswers() {
        Rig r;
        Answer format;
        r.worker->changePin(QStringLiteral("12"), kPin, format.done());
        QCOMPARE(format.calls, 1);
        QCOMPARE(format.result->outcome, PinOutcome::BadFormat);
        QVERIFY(!r.worker->running());
        QCOMPARE(r.failures(), 0);

        Rig none(false);
        Answer open;
        none.worker->checkPin(QString(), open.done());
        QCOMPARE(open.calls, 1);
        QVERIFY(open.result->granted());
        Answer notSet;
        none.worker->removePin(kPin, notSet.done());
        QCOMPARE(notSet.result->outcome, PinOutcome::NotSet);

        PinWorker orphan(nullptr);
        Answer unavailable;
        orphan.changePin(kNext, kPin, unavailable.done());
        QCOMPARE(unavailable.result->outcome, PinOutcome::Unavailable);
        QCOMPARE(unavailable.result->code, std::string(kErrUnavailable));
    }

    // Closing the dialog: the answer is dropped, nothing is counted or changed, and the next call does not meet Busy.
    void cancelDropsTheAnswerAndFreesThePlace() {
        for (const int kind : {0, 1, 2}) {
            Rig r;
            const QByteArray before = r.disk();
            Gate g;
            Answer a;
            r.worker->setWorkerHook(g.hook());
            if (kind == 0) r.worker->checkPin(kOther, a.done());
            if (kind == 1) r.worker->changePin(kNext, kPin, a.done());
            if (kind == 2) r.worker->removePin(kPin, a.done());
            QVERIFY(g.entered.tryAcquire(1, 30000));
            r.worker->cancel();
            QVERIFY(!r.worker->running());
            const PinCheckStart next = r.store->beginPinCheck();
            QVERIFY(next.job.has_value());  // the place is free at once
            g.release.release();
            QThreadPool::globalInstance()->waitForDone(30000);
            QTest::qWait(50);
            QCOMPARE(a.calls, 0);
            QCOMPARE(r.disk(), before);
            QVERIFY(r.store->finishPinCheck(*next.job, true).granted());
        }
    }

    void aNewCallReplacesTheRunningOne() {
        Rig r;
        Gate g;
        Answer old;
        r.worker->setWorkerHook(g.hook());
        r.worker->changePin(kNext, kPin, old.done());
        QVERIFY(g.entered.tryAcquire(1, 30000));
        r.worker->setWorkerHook(nullptr);
        Answer fresh;
        r.worker->checkPin(kPin, fresh.done());
        QVERIFY(waitFor(fresh));
        QVERIFY(fresh.result->granted());
        g.release.release();
        QThreadPool::globalInstance()->waitForDone(30000);
        QTest::qWait(50);
        QCOMPARE(old.calls, 0);
        QVERIFY(r.store->authorize(kPin).granted());  // the replaced change was never committed
    }

    void storeGoneMeanwhileAnswersUnavailable() {
        Rig r;
        Gate g;
        Answer a;
        r.worker->setWorkerHook(g.hook());
        r.worker->changePin(kNext, kPin, a.done());
        QVERIFY(g.entered.tryAcquire(1, 30000));
        r.store.reset();
        g.release.release();
        QVERIFY(waitFor(a));
        QCOMPARE(a.result->outcome, PinOutcome::Unavailable);
    }

    void workerGoneMeanwhileCallsNothing() {
        Rig r;
        const QByteArray before = r.disk();
        Gate g;
        Answer a;
        r.worker->setWorkerHook(g.hook());
        r.worker->removePin(kPin, a.done());
        QVERIFY(g.entered.tryAcquire(1, 30000));
        r.worker.reset();
        g.release.release();
        QThreadPool::globalInstance()->waitForDone(30000);
        QTest::qWait(50);
        QCOMPARE(a.calls, 0);
        QCOMPARE(r.disk(), before);
        QCOMPARE(r.store->pinState(), PinState::Set);
    }
};

QTEST_GUILESS_MAIN(TestSecurityPinWorker)
#include "test_security_pin_worker.moc"
