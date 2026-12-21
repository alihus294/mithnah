// app/shell/power_events (M-J plan Phase 2): what Windows says of sleep, turned into the time source's two power events. The native message is
// Windows only; the translation and the Resume that a cancelled or failed sleep never sends are checked here on every platform.
#include <QtTest>

#include <vector>

#include "shell/power_events.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

using namespace mithnah::shell;

class TestPowerEvents : public QObject {
    Q_OBJECT

private slots:
    void windowsPowerMessagesBecomeSuspendAndResume() {
        std::vector<PowerEvents::Event> got;
        PowerEvents p([&got](PowerEvents::Event e) { got.push_back(e); });
        p.onPowerBroadcast(PowerEvents::kApmSuspend);
        p.onPowerBroadcast(PowerEvents::kApmResumeAutomatic);
        p.onPowerBroadcast(PowerEvents::kApmResumeSuspend);   // the second resume message of one wake (a person at the PC): harmless, S is up anyway
        p.onPowerBroadcast(PowerEvents::kApmResumeCritical);
        p.onPowerBroadcast(PowerEvents::kApmQuerySuspendFailed);
        p.onPowerBroadcast(PowerEvents::kApmQuerySuspend);     // a question, not a sleep: nothing
        p.onPowerBroadcast(PowerEvents::kPowerSettingChange);  // nothing
        p.onPowerBroadcast(0x000A);                            // PBT_APMBATTERYLOW and the like: nothing
        QCOMPARE(got, (std::vector<PowerEvents::Event>{PowerEvents::Event::Suspend, PowerEvents::Event::Resume, PowerEvents::Event::Resume,
                                                       PowerEvents::Event::Resume, PowerEvents::Event::Resume}));
    }

    // Phase 2 condition (ruling 859, review of Phase 1): a sleep that was cancelled or failed after PBT_APMSUSPEND may send no resume message. The
    // filter then delivers a Resume by itself, so the suspend flag does not stay up for the rest of the run (no forward set judged until the next sleep).
    void aSuspendWithoutAResumeGetsOneAfterAWhile() {
        std::vector<PowerEvents::Event> got;
        PowerEvents p([&got](PowerEvents::Event e) { got.push_back(e); }, 200);
        p.onPowerBroadcast(PowerEvents::kApmSuspend);
        QCOMPARE(int(got.size()), 1);
        QTRY_COMPARE_WITH_TIMEOUT(int(got.size()), 2, 5000);
        QVERIFY(got[1] == PowerEvents::Event::Resume);
        QTest::qWait(400);
        QCOMPARE(int(got.size()), 2);   // one, not one every while
    }

    void aResumeInTimeCancelsTheOwnOne() {
        std::vector<PowerEvents::Event> got;
        PowerEvents p([&got](PowerEvents::Event e) { got.push_back(e); }, 200);
        p.onPowerBroadcast(PowerEvents::kApmSuspend);
        p.onPowerBroadcast(PowerEvents::kApmResumeAutomatic);
        QTest::qWait(500);
        QCOMPARE(got, (std::vector<PowerEvents::Event>{PowerEvents::Event::Suspend, PowerEvents::Event::Resume}));
    }

    void theWaitIsTwoMinutesByDefault() { QCOMPARE(PowerEvents::kResumeAfterMs, 2 * 60 * 1000); }

    // The native half on Windows: a WM_POWERBROADCAST reaches the filter as Qt hands it over from a window procedure ("windows_generic_MSG"),
    // the posted copy seen by the dispatcher is not counted twice, nothing is eaten, and the constants are winuser.h's. Whether Windows really
    // sends the message to the app's window on sleep is not measured by a unit test (offscreen): the owner's real PC (handover, O1).
    void theWindowsMessageIsReadOnceFromTheWindowProcedure() {
#ifdef Q_OS_WIN
        QCOMPARE(PowerEvents::kApmSuspend, static_cast<unsigned long>(PBT_APMSUSPEND));
        QCOMPARE(PowerEvents::kApmResumeAutomatic, static_cast<unsigned long>(PBT_APMRESUMEAUTOMATIC));
        QCOMPARE(PowerEvents::kApmResumeSuspend, static_cast<unsigned long>(PBT_APMRESUMESUSPEND));
        std::vector<PowerEvents::Event> got;
        PowerEvents p([&got](PowerEvents::Event e) { got.push_back(e); });
        MSG msg{};
        msg.message = WM_POWERBROADCAST;
        msg.wParam = PBT_APMSUSPEND;
        long result = 0;
        QVERIFY(!p.nativeEventFilter(QByteArrayLiteral("windows_dispatcher_MSG"), &msg, &result));
        QCOMPARE(int(got.size()), 0);
        QVERIFY(!p.nativeEventFilter(QByteArrayLiteral("windows_generic_MSG"), &msg, &result));
        QCOMPARE(got, (std::vector<PowerEvents::Event>{PowerEvents::Event::Suspend}));
        msg.message = WM_TIMER;   // another message with the same wParam: nothing
        QVERIFY(!p.nativeEventFilter(QByteArrayLiteral("windows_generic_MSG"), &msg, &result));
        QCOMPARE(int(got.size()), 1);
        msg.message = WM_POWERBROADCAST;
        msg.wParam = PBT_APMRESUMEAUTOMATIC;
        QVERIFY(!p.nativeEventFilter(QByteArrayLiteral("windows_generic_MSG"), &msg, &result));
        QCOMPARE(got, (std::vector<PowerEvents::Event>{PowerEvents::Event::Suspend, PowerEvents::Event::Resume}));
#else
        QSKIP("the native message exists on Windows only");
#endif
    }
};

QTEST_GUILESS_MAIN(TestPowerEvents)
#include "test_power_events.moc"
