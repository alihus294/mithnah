// app/shell/power_events (M-J plan Phase 2): what Windows says of sleep, turned into the time source's two power events. The native message is
// Windows only; the translation and the Resume that a cancelled or failed sleep never sends are checked here on every platform.
#include <QtTest>

#include <vector>

#include "shell/power_events.h"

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
};

QTEST_GUILESS_MAIN(TestPowerEvents)
#include "test_power_events.moc"
