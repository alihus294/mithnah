#include "update/quiet_time.h"

namespace mithnah::update {

QuietDecision decideQuiet(const QuietInputs& in, const ActivityView& activity) {
    if (activity.slideshowOpen()) return {QuietVerdict::Wait, "slideshow_open"};
    if (activity.trackerOpen()) return {QuietVerdict::Wait, "tracker_open"};
    for (const common::UtcMs p : in.prayers) {
        if (in.now.ms >= p.ms - kBeforePrayerMs && in.now.ms <= p.ms + kAfterPrayerMs) return {QuietVerdict::Wait, "near_prayer"};
    }
    if (in.trigger == ApplyTrigger::AtStartup) return {QuietVerdict::ApplyNow, "startup"};
    if (in.trigger == ApplyTrigger::OperatorRequest) return {QuietVerdict::ApplyNow, "operator"};
    const int minute = in.localNow.hour * 60 + in.localNow.minute;
    if (minute >= kWindowStartMinute && minute < kWindowEndMinute) return {QuietVerdict::ApplyNow, "window"};
    if (in.stagedAt && in.now.ms - in.stagedAt->ms >= kPreferredWindowGraceMs) return {QuietVerdict::ApplyNow, "grace"};
    return {QuietVerdict::Wait, "outside_window"};
}

std::vector<common::UtcMs> prayerInstantsAround(const prayer::DayRequest& request, const prayer::RegionTable& regions) {
    std::vector<common::UtcMs> out;
    const std::int64_t today = common::daysFromCivil(request.date);
    for (std::int64_t delta = -1; delta <= 1; ++delta) {
        prayer::DayRequest r = request;
        r.date = common::civilFromDays(today + delta);
        const auto day = prayer::calculateDay(r, regions);
        if (!day) continue;
        const prayer::PrayerDay& d = day.value();
        for (const common::UtcMs t : {d.fajr, d.dhuhr, d.asr, d.maghrib, d.isha}) out.push_back(t);
    }
    return out;
}

}  // namespace mithnah::update
