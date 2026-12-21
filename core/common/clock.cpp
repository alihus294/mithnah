#include "clock.h"

#include <QDateTime>
#include <QElapsedTimer>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(Q_OS_LINUX)
#include <time.h>
#endif

namespace mithnah::common {

namespace {

class SystemClock final : public Clock {
public:
    ClockReading read() const override {
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        // The offset comes from the OS (Windows: its own zone setting; Linux: TZ / the system zone), at the same instant as `nowMs`.
        const int offset = QDateTime::fromMSecsSinceEpoch(nowMs, Qt::LocalTime).offsetFromUtc();
        ClockReading r;
        r.utc = UtcMs{nowMs};
        r.osOffsetSeconds = offset;
        r.wall = utcFieldsFromUtcMs(plusMs(r.utc, static_cast<std::int64_t>(offset) * kMsPerSecond));
        return r;
    }
    // Counts the time asleep, which the performance counter behind monotonicMs() may not (M-J plan 2.2; measured by ci's clock-set job and the
    // owner's run, not assumed by anything that decides the time).
    std::int64_t sinceBootMs() const override {
#if defined(Q_OS_WIN)
        return static_cast<std::int64_t>(GetTickCount64());
#elif defined(Q_OS_LINUX)
        timespec t{};
        if (clock_gettime(CLOCK_BOOTTIME, &t) != 0) return monotonicMs();
        return static_cast<std::int64_t>(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
#else
        return monotonicMs();
#endif
    }
};

}  // namespace

std::int64_t Clock::monotonicMs() const {
    static const QElapsedTimer timer = [] {
        QElapsedTimer t;
        t.start();
        return t;
    }();
    return timer.elapsed();
}

const Clock& systemClock() {
    static const SystemClock kClock;
    return kClock;
}

}  // namespace mithnah::common
