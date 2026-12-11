#include "clock.h"

#include <QDateTime>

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
};

}  // namespace

const Clock& systemClock() {
    static const SystemClock kClock;
    return kClock;
}

}  // namespace mithnah::common
