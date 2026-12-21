#include "shell/power_events.h"

#include <utility>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace mithnah::shell {

PowerEvents::PowerEvents(std::function<void(Event)> sink, int resumeAfterMs, QObject* parent) : QObject(parent), sink_(std::move(sink)) {
    resumeAfter_.setSingleShot(true);
    resumeAfter_.setInterval(resumeAfterMs);
    connect(&resumeAfter_, &QTimer::timeout, this, [this] { deliver(Event::Resume); });
}

void PowerEvents::onPowerBroadcast(unsigned long pbt) {
    switch (pbt) {
        case kApmSuspend:
            deliver(Event::Suspend);
            resumeAfter_.start();
            return;
        case kApmResumeAutomatic:
        case kApmResumeSuspend:
        case kApmResumeCritical:
        case kApmQuerySuspendFailed:
            resumeAfter_.stop();
            deliver(Event::Resume);
            return;
        default:
            return;
    }
}

void PowerEvents::deliver(Event e) {
    if (sink_) sink_(e);
}

bool PowerEvents::nativeEventFilter(const QByteArray& eventType, void* message, long* result) {
    (void)result;
#ifdef Q_OS_WIN
    // "windows_generic_MSG" only: the message is sent to the window procedure (a broadcast), and a posted one would be seen a second time as
    // "windows_dispatcher_MSG". Each top-level window gets the broadcast: a second Suspend or Resume of one sleep only sets the flag again.
    if (message && eventType == "windows_generic_MSG") {
        const MSG* msg = static_cast<const MSG*>(message);
        if (msg->message == WM_POWERBROADCAST) onPowerBroadcast(static_cast<unsigned long>(msg->wParam));
    }
#else
    (void)eventType;
    (void)message;
#endif
    return false;   // never eaten: Windows and Qt see the message as before
}

}  // namespace mithnah::shell
