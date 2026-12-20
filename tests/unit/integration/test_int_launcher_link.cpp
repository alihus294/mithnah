// The launcher link: beats come from the event loop and stop when it hangs, healthy once, the quit event once, nothing without a launcher;
// and the health monitor's rule "only when nothing is missing, once".
#include <QtTest>

#include <QThread>

#include "fake_launcher.h"
#include "integration/health_monitor.h"
#include "launcher/client/heartbeat_client.h"

using namespace mithnah::integration;
using testutil::FakeLauncher;
using testutil::LauncherLog;

class TestIntLauncherLink : public QObject {
    Q_OBJECT
private slots:
    void beatsOnlyWhileTheEventLoopRuns() {
        auto log = std::make_shared<LauncherLog>();
        LauncherLink link(std::make_unique<FakeLauncher>(log));
        link.start(20);
        QCOMPARE(log->beats, 0);   // not from start() itself: an app that hangs before its event loop runs must not look alive
        QTRY_VERIFY(log->beats >= 3);
        const int before = log->beats;
        QThread::msleep(200);      // the UI thread hangs
        QCOMPARE(log->beats, before);
        QTRY_VERIFY(log->beats > before);
    }

    void theIntervalKeepsTheContract() {
        QVERIFY(LauncherLink::kBeatIntervalMs <= 10000);   // launcher/README.md section 4: at least every 10 s
        QCOMPARE(mithnah::launcher::kExitQuit, 0);                  // the values the launcher acts on (README section 4): pinned here, once
        QCOMPARE(mithnah::launcher::kExitApplyUpdate, 75);
        QCOMPARE(mithnah::launcher::kExitRestart, 76);
        QCOMPARE(mithnah::launcher::kExitFatal, 70);                // the app only; the launcher treats both as a crash
        QCOMPARE(mithnah::launcher::kExitBadCommandLine, 2);
    }

    void theQuitEventIsHeardAtOnceAndOnce() {
        auto log = std::make_shared<LauncherLog>();
        LauncherLink link(std::make_unique<FakeLauncher>(log));
        QSignalSpy quit(&link, &LauncherLink::quitRequested);
        link.start(50);
        QVERIFY(log->onQuit != nullptr);
        log->onQuit();
        QCOMPARE(quit.count(), 1);
        log->quitSet = true;
        QTest::qWait(150);
        QCOMPARE(quit.count(), 1);
    }

    void aMissedQuitEventIsPolled() {
        auto log = std::make_shared<LauncherLog>();
        LauncherLink link(std::make_unique<FakeLauncher>(log));
        QSignalSpy quit(&link, &LauncherLink::quitRequested);
        link.start(20);
        log->quitSet = true;
        QTRY_COMPARE(quit.count(), 1);
    }

    void withoutALauncherNothingRuns() {
        auto log = std::make_shared<LauncherLog>();
        log->present = false;
        LauncherLink link(std::make_unique<FakeLauncher>(log));
        link.start(10);
        QTest::qWait(60);
        QCOMPARE(log->beats, 0);
        QVERIFY(log->onQuit == nullptr);
        LauncherLink real(systemLauncherSignals());   // no MITHNAH_* variables here
        QVERIFY(!real.underLauncher());
        real.start();
        real.reportHealthy();
    }

    void healthyIsReportedOnceAndOnlyWhenNothingIsMissing() {
        auto log = std::make_shared<LauncherLog>();
        LauncherLink link(std::make_unique<FakeLauncher>(log));
        QStringList missing{QStringLiteral("first_paint"), QStringLiteral("config")};
        HealthMonitor monitor([&missing] { return missing; });
        connect(&monitor, &HealthMonitor::healthy, &link, &LauncherLink::reportHealthy);
        monitor.recheck();
        missing.removeFirst();
        monitor.recheck();
        QCOMPARE(log->healthy, 0);
        missing.clear();
        monitor.recheck();
        monitor.recheck();
        link.reportHealthy();
        QCOMPARE(log->healthy, 1);
        QVERIFY(monitor.isHealthy());
    }
};

QTEST_GUILESS_MAIN(TestIntLauncherLink)
#include "test_int_launcher_link.moc"
