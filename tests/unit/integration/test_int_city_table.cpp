// The phone's city list is read on a thread of its own (plan 3 of 1.0.2, ruling 126: 1078 ms on the wall's thread). These tests inject the
// reader, so they assert which thread it ran on and what happens when the table goes away mid-read, never how long anything took. Run under
// ASan/LSan in CI: a use after free, a leaked result or a leaked thread object is a failure there.
#include <QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QPointer>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QThread>

#include <memory>

#include "common/clock.h"
#include "integration/city_table.h"
#include "log/logger.h"

using namespace mithnah;
using namespace mithnah::integration;

namespace {

/// What the reader (on the worker) and the test (on the main thread) tell each other; the reader owns a copy of the pointer, so it outlives
/// the test's locals.
struct Probe {
    QThread* ui = nullptr;
    QAtomicInt runs{0};
    QAtomicInt started{0};
    QAtomicInt ended{0};
    QAtomicInt offUi{0};
    QAtomicInt hold{0};   // 1: the reader waits here (a read that is still going on)
    QAtomicPointer<QThread> thread;
};

common::Result<remote::JsonCityDirectory> tinyList() {
    const QJsonArray rows{QJsonArray{101, QStringLiteral("Najaf"), QStringLiteral("النجف"), QStringLiteral("IQ"), 32.0, 44.33, 0, 1000000},
                          QJsonArray{102, QStringLiteral("Karbala"), QStringLiteral("كربلاء"), QStringLiteral("IQ"), 32.61, 44.02, 0, 700000}};
    const QJsonObject file{{QStringLiteral("schema"), QStringLiteral("mithnah-cities/1")},
                           {QStringLiteral("zones"), QJsonArray{QStringLiteral("Asia/Baghdad")}},
                           {QStringLiteral("shortcuts"), QJsonArray()},
                           {QStringLiteral("cities"), rows}};
    return remote::JsonCityDirectory::fromJson(QJsonDocument(file).toJson());
}

CityTable::Loader reader(std::shared_ptr<Probe> probe, int sleepMs, bool fail = false) {
    return [probe = std::move(probe), sleepMs, fail] {
        probe->thread.storeRelease(QThread::currentThread());
        if (QThread::currentThread() != probe->ui) probe->offUi.ref();
        probe->runs.ref();
        probe->started.storeRelease(1);
        if (sleepMs > 0) QThread::msleep(static_cast<unsigned long>(sleepMs));
        while (probe->hold.loadAcquire() != 0) QThread::msleep(5);
        common::Result<remote::JsonCityDirectory> r = fail ? remote::JsonCityDirectory::fromJson(QByteArrayLiteral("not json")) : tinyList();
        probe->ended.storeRelease(1);
        return r;
    };
}

/// The real file reader, noting which thread object it runs on so that the test can wait until that object is gone.
CityTable::Loader recording(std::shared_ptr<Probe> probe, const QString& file) {
    return [probe = std::move(probe), inner = CityTable::fileLoader(file)] {
        probe->thread.storeRelease(QThread::currentThread());
        probe->started.storeRelease(1);
        return inner();
    };
}

/// Waits for a flag of the reader WITHOUT running the event loop (a result the reader posts must stay undelivered while the test looks).
bool seen(const QAtomicInt& flag, int timeoutMs = 10000) {
    QElapsedTimer t;
    t.start();
    while (flag.loadAcquire() == 0) {
        if (t.elapsed() > timeoutMs) return false;
        QThread::msleep(1);
    }
    return true;
}

log::LoggerOptions quiet() {
    log::LoggerOptions o;
    o.minLevel = log::Level::Critical;
    o.directory = QDir::tempPath() + QStringLiteral("/never-written");
    return o;
}

}  // namespace

class TestIntCityTable : public QObject {
    Q_OBJECT
private slots:
    /// The reader runs on another thread, and until its result has come back through the event loop the table answers nothing and says it is
    /// not ready. Nothing here measures time: the 500 ms sleep only keeps the reader going while the assertions run.
    void loadRunsOffTheUiThread() {
        common::FakeClock clock(common::UtcMs{1797000000000LL}, 0);
        log::Logger logger(clock, quiet());
        auto probe = std::make_shared<Probe>();
        probe->ui = QThread::currentThread();
        CityTable table(reader(probe, 500), logger);
        QVERIFY(!table.ready() && !table.failed() && !table.isLoaded());
        QVERIFY(table.search(QStringLiteral("النجف"), 5).isEmpty());   // before any preload: no file read here, nothing
        QVERIFY(!table.byId(101) && !table.nearest(32.0, 44.33) && !table.cityAt(32.0, 44.33));
        QCOMPARE(probe->runs.loadAcquire(), 0);

        table.preload();
        QVERIFY(seen(probe->started));
        QPointer<QThread> job = probe->thread.loadAcquire();   // taken before the event loop can delete it
        QVERIFY(job);
        table.warm();      // the interface's way in, from the server's handlers
        table.preload();   // once started it does nothing
        QVERIFY(!table.ready());   // the result can only arrive through the event loop, which has not run
        QVERIFY(table.search(QStringLiteral("النجف"), 5).isEmpty());
        QVERIFY(!table.nearest(32.0, 44.33));

        QTRY_VERIFY_WITH_TIMEOUT(table.ready(), 20000);
        QCOMPARE(probe->runs.loadAcquire(), 1);
        QCOMPARE(probe->offUi.loadAcquire(), 1);   // not the table's own thread
        QVERIFY(!table.failed());
        QCOMPARE(table.search(QStringLiteral("النجف"), 5).size(), 1);
        QCOMPARE(table.byId(102)->name, QStringLiteral("Karbala"));
        QCOMPARE(table.nearest(32.6, 44.0)->id, 102);
        QCOMPARE(table.cityAt(32.0, 44.33).value_or(0), 101);
        QVERIFY(!table.cityAt(32.1, 44.33).has_value());
        // the worker's thread object is deleted once it has finished (the event loop runs its deleteLater)
        QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), 10000);
    }

    /// Quitting while the list is being read: the table goes first, the reader finishes later, its result is dropped. No crash and no leak
    /// under ASan, the reader's thread object is still cleaned up, and nothing is posted to the dead table.
    void resultDroppedAfterDestruction() {
        common::FakeClock clock(common::UtcMs{1797000000000LL}, 0);
        log::Logger logger(clock, quiet());
        auto probe = std::make_shared<Probe>();
        probe->ui = QThread::currentThread();
        probe->hold.storeRelease(1);
        auto table = std::make_unique<CityTable>(reader(probe, 0), logger);
        table->preload();
        QVERIFY(seen(probe->started));
        QPointer<QThread> job = probe->thread.loadAcquire();
        QVERIFY(job);
        QVERIFY(!table->ready());
        table.reset();   // the app quits here; the read is still going on
        probe->hold.storeRelease(0);
        QVERIFY(seen(probe->ended));   // it ran to its end after the table was gone
        QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), 10000);
        QCOMPARE(probe->runs.loadAcquire(), 1);
    }

    /// The reader finished and posted its result, and the table goes before the event loop delivers it: the posted call goes with the table
    /// and the result is freed (LSan).
    void resultPostedButNotDeliveredIsFreed() {
        common::FakeClock clock(common::UtcMs{1797000000000LL}, 0);
        log::Logger logger(clock, quiet());
        auto probe = std::make_shared<Probe>();
        probe->ui = QThread::currentThread();
        auto table = std::make_unique<CityTable>(reader(probe, 0), logger);
        table->preload();
        QVERIFY(seen(probe->started));
        QPointer<QThread> job = probe->thread.loadAcquire();
        QVERIFY(job);
        QVERIFY(job->wait(10000));   // finished: the result was posted; no event has been delivered here
        QVERIFY(!table->ready());
        table.reset();
        QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), 10000);
    }

    /// setOnReady: called once, on the table's own thread, with the list already usable; not for a failed read; not after the table is gone.
    void onReadyIsCalledOnceOnTheUiThreadAndOnlyForASuccessfulRead() {
        common::FakeClock clock(common::UtcMs{1797000000000LL}, 0);
        log::Logger logger(clock, quiet());
        {
            auto probe = std::make_shared<Probe>();
            probe->ui = QThread::currentThread();
            CityTable table(reader(probe, 0), logger);
            int calls = 0;
            bool onUi = false, usable = false;
            table.setOnReady([&] {
                ++calls;
                onUi = QThread::currentThread() == probe->ui;
                usable = table.ready() && table.byId(101).has_value();
            });
            table.preload();
            QVERIFY(seen(probe->started));
            QCOMPARE(calls, 0);   // not from the worker
            QTRY_VERIFY_WITH_TIMEOUT(table.ready(), 20000);
            QCOMPARE(calls, 1);
            QVERIFY(onUi && usable);
            table.preload();
            QTest::qWait(100);
            QCOMPARE(calls, 1);
        }
        {
            auto probe = std::make_shared<Probe>();
            probe->ui = QThread::currentThread();
            CityTable table(reader(probe, 0, true), logger);
            int calls = 0;
            table.setOnReady([&] { ++calls; });
            table.preload();
            QTRY_VERIFY_WITH_TIMEOUT(table.failed(), 10000);
            QTest::qWait(100);
            QCOMPARE(calls, 0);
        }
        {
            auto probe = std::make_shared<Probe>();
            probe->ui = QThread::currentThread();
            probe->hold.storeRelease(1);
            int calls = 0;   // outlives the table, so a call after destruction would show here (and as a use after free in the table)
            auto table = std::make_unique<CityTable>(reader(probe, 0), logger);
            table->setOnReady([&calls] { ++calls; });
            table->preload();
            QVERIFY(seen(probe->started));
            QPointer<QThread> job = probe->thread.loadAcquire();
            table.reset();
            probe->hold.storeRelease(0);
            QVERIFY(seen(probe->ended));
            QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), 10000);
            QCOMPARE(calls, 0);
        }
    }

    /// A read that fails is final: failed() is true and ready() stays false (the commands then answer internal, not busy for ever), and
    /// another preload() does not read again.
    void failedLoadIsNotBusyForEver() {
        common::FakeClock clock(common::UtcMs{1797000000000LL}, 0);
        log::Logger logger(clock, quiet());
        auto probe = std::make_shared<Probe>();
        probe->ui = QThread::currentThread();
        CityTable table(reader(probe, 0, true), logger);
        table.preload();
        QVERIFY(seen(probe->started));
        QPointer<QThread> job = probe->thread.loadAcquire();
        QVERIFY(job);
        QTRY_VERIFY_WITH_TIMEOUT(table.failed(), 10000);
        QVERIFY(!table.ready());
        QVERIFY(table.search(QStringLiteral("النجف"), 5).isEmpty());
        table.preload();
        table.warm();
        QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), 10000);
        QTest::qWait(100);   // a second read, had there been one, would have started by now
        QCOMPARE(probe->runs.loadAcquire(), 1);
        QVERIFY(table.failed() && !table.ready());
    }

    /// The real file, through the real reader: ready after the preload, with an answer from the real list.
    void theRealFileIsReadInTheBackground() {
        common::FakeClock clock(common::UtcMs{1797000000000LL}, 0);
        log::Logger logger(clock, quiet());
        auto probe = std::make_shared<Probe>();
        CityTable table(recording(probe, QStringLiteral(MITHNAH_CONTENT_DIR "/data/cities.json")), logger);
        QVERIFY(!table.ready());
        table.preload();
        QVERIFY(seen(probe->started));
        QPointer<QThread> job = probe->thread.loadAcquire();
        QVERIFY(job);
        QVERIFY(!table.ready());
        QTRY_VERIFY_WITH_TIMEOUT(table.ready(), 120000);
        QVERIFY(!table.search(QStringLiteral("النجف"), 5).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), 10000);
    }

    /// The support line of 1.0.2: a successful read logs "event=city.list result=ready ms=<wall clock of the read> cpu_ms=<its CPU time or -1>" once;
    /// a failed one logs no such line. The logger here keeps what the app's keeps (warnings and above, AppRuntime's default logLevel): at INFO the
    /// line was written and never reached the file, and the acceptance run could not find it. Nothing here asserts how long the read took.
    void theReadLogsItsOwnDurationOnce() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        common::FakeClock clock(common::UtcMs{1797000000000LL}, 0);
        log::LoggerOptions o;
        o.directory = dir.path();
        o.minLevel = log::Level::Warning;   // the app's own level
        log::Logger logger(clock, o);
        QVERIFY(logger.open().ok());
        {
            auto probe = std::make_shared<Probe>();
            probe->ui = QThread::currentThread();
            CityTable table(reader(probe, 20), logger);
            table.preload();
            QTRY_VERIFY_WITH_TIMEOUT(table.ready(), 20000);
        }
        {
            auto probe = std::make_shared<Probe>();
            probe->ui = QThread::currentThread();
            CityTable table(reader(probe, 0, true), logger);
            table.preload();
            QTRY_VERIFY_WITH_TIMEOUT(table.failed(), 20000);
        }
        const QString path = logger.currentFilePath();
        logger.close();
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(f.readAll());
        QCOMPARE(text.count(QStringLiteral("event=city.list result=ready")), 1);
        const QRegularExpression line(QStringLiteral("event=city\\.list result=ready ms=(\\d+) cpu_ms=(-?\\d+)"));
        const QRegularExpressionMatch m = line.match(text);
        QVERIFY2(m.hasMatch(), qPrintable(text));
        QVERIFY(m.captured(1).toLongLong() >= 0);
        QVERIFY(m.captured(2).toLongLong() >= -1);
    }

    /// A missing file is a failed read, not a hang.
    void aMissingFileFails() {
        common::FakeClock clock(common::UtcMs{1797000000000LL}, 0);
        log::Logger logger(clock, quiet());
        auto probe = std::make_shared<Probe>();
        CityTable table(recording(probe, QStringLiteral("/no/such/cities.json")), logger);
        table.preload();
        QVERIFY(seen(probe->started));
        QPointer<QThread> job = probe->thread.loadAcquire();
        QVERIFY(job);
        QTRY_VERIFY_WITH_TIMEOUT(table.failed(), 10000);
        QVERIFY(!table.ready());
        QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), 10000);
    }
};

QTEST_GUILESS_MAIN(TestIntCityTable)
#include "test_int_city_table.moc"
