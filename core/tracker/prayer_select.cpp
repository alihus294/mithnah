#include "tracker/prayer_select.h"

namespace mithnah::tracker {

std::optional<Prayer> autoSelectPrayer(const PrayerSchedule& s, common::UtcMs now) {
    struct Candidate {
        std::optional<common::UtcMs> at;
        Prayer prayer;
    };
    const Candidate candidates[] = {
        {s.yesterdayIsha, Prayer::Isha},
        {s.fajr, Prayer::Fajr},
        {s.dhuhr, s.todayIsFriday ? Prayer::Jumuah : Prayer::Dhuhr},
        {s.asr, Prayer::Asr},
        {s.maghrib, Prayer::Maghrib},
        {s.isha, Prayer::Isha},
    };
    std::optional<Prayer> best;
    common::UtcMs bestAt{0};
    for (const Candidate& c : candidates) {
        if (!c.at || *c.at > now) continue;
        if (!best || *c.at >= bestAt) {
            best = c.prayer;
            bestAt = *c.at;
        }
    }
    return best;
}

PrayerSchedule scheduleFromDays(const std::optional<prayer::PrayerDay>& yesterday, const std::optional<prayer::PrayerDay>& today) {
    PrayerSchedule s;
    if (yesterday) s.yesterdayIsha = yesterday->isha;
    if (today) {
        s.fajr = today->fajr;
        s.dhuhr = today->dhuhr;
        s.asr = today->asr;
        s.maghrib = today->maghrib;
        s.isha = today->isha;
        s.todayIsFriday = common::weekday(today->date) == 5;
    }
    return s;
}

}  // namespace mithnah::tracker
