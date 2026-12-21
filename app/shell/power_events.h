// Sleep and wake, as Windows says them, for the time source's suspend flag (M-J plan 2.3, Phase 2). A native event filter reads
// WM_POWERBROADCAST from the app's top-level windows and calls `sink` with Suspend or Resume; the integration installs it once and passes the
// events to TimeSource::powerEvent. The translation is onPowerBroadcast(), callable on every platform, so the tests need no Windows.
//
// A Resume after a sleep that was cancelled or failed: Windows may send PBT_APMSUSPEND and then no resume message. The filter then delivers a
// Resume by itself kResumeAfterMs after the Suspend (the timer of a PC that did sleep fires at the wake, which is a Resume anyway); a resume message
// in time stops it. Without that, the flag would stay up and no forward set would be judged until the next sleep (review of Phase 1, ruling 859).
//
// Not measured: whether a PC with modern standby (Windows 8 and later, some tablets) sends WM_POWERBROADCAST to a desktop window at all, and
// whether real Windows delivers it to this app's window on sleep (CI is offscreen; the owner's PC, handover). If it does not, the ticks of
// TimeSource (sinceBootMs ahead of the monotonic time) are what still see a sleep; the gap is named in RESIDUAL-RISKS with row 24.
#pragma once

#include <QAbstractNativeEventFilter>
#include <QObject>
#include <QTimer>

#include <functional>

namespace mithnah::shell {

class PowerEvents : public QObject, public QAbstractNativeEventFilter {
    Q_OBJECT
public:
    enum class Event { Suspend, Resume };

    // The PBT_* values of WM_POWERBROADCAST's wParam (winuser.h), here so that the tests compile everywhere.
    static constexpr unsigned long kApmQuerySuspend = 0x0000;
    static constexpr unsigned long kApmQuerySuspendFailed = 0x0002;
    static constexpr unsigned long kApmSuspend = 0x0004;
    static constexpr unsigned long kApmResumeCritical = 0x0006;
    static constexpr unsigned long kApmResumeSuspend = 0x0007;
    static constexpr unsigned long kApmResumeAutomatic = 0x0012;
    static constexpr unsigned long kPowerSettingChange = 0x8013;
    static constexpr int kResumeAfterMs = 2 * 60 * 1000;

    explicit PowerEvents(std::function<void(Event)> sink, int resumeAfterMs = kResumeAfterMs, QObject* parent = nullptr);

    /// One WM_POWERBROADCAST, by its wParam: PBT_APMSUSPEND is a Suspend; PBT_APMRESUMEAUTOMATIC, PBT_APMRESUMESUSPEND, PBT_APMRESUMECRITICAL
    /// and PBT_APMQUERYSUSPENDFAILED are a Resume; anything else is nothing.
    void onPowerBroadcast(unsigned long pbt);

    bool nativeEventFilter(const QByteArray& eventType, void* message, long* result) override;

private:
    void deliver(Event e);

    std::function<void(Event)> sink_;
    QTimer resumeAfter_;
};

}  // namespace mithnah::shell
