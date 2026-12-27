#include "update/quiet_time.h"

namespace mithnah::update {

QuietDecision decideQuiet(const QuietInputs& in, const ActivityView& activity) {
    if (activity.slideshowOpen()) return {QuietVerdict::Wait, "slideshow_open"};
    if (activity.trackerOpen()) return {QuietVerdict::Wait, "tracker_open"};
    if (in.trigger == ApplyTrigger::Scheduled && in.clock != ClockHold::None)
        return {QuietVerdict::Wait, in.clock == ClockHold::Unset ? "clock_unset" : "clock_lost_at_restart"};
    if (nearPrayer(in.now, in.prayers)) return {QuietVerdict::Wait, "near_prayer"};
    if (in.trigger == ApplyTrigger::OperatorRequest) return {QuietVerdict::ApplyNow, "operator"};
    const int minute = in.localNow.hour * 60 + in.localNow.minute;
    if (minute >= kWindowStartMinute && minute < kWindowEndMinute) return {QuietVerdict::ApplyNow, "window"};
    if (in.stagedAt && in.now.ms - in.stagedAt->ms >= kPreferredWindowGraceMs) return {QuietVerdict::ApplyNow, "grace"};
    return {QuietVerdict::Wait, "outside_window"};
}

bool nearPrayer(common::UtcMs now, const std::vector<common::UtcMs>& prayers) {
    for (const common::UtcMs p : prayers)
        if (now.ms >= p.ms - kBeforePrayerMs && now.ms <= p.ms + kAfterPrayerMs) return true;
    return false;
}

bool withinQuestionHour(common::UtcMs now, const std::vector<common::UtcMs>& prayers) {
    for (const common::UtcMs p : prayers)
        if (now.ms >= p.ms - kQuestionHourMs && now.ms <= p.ms + kQuestionHourMs) return true;
    return false;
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
