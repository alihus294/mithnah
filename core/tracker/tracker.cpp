#include "tracker/tracker.h"

namespace mithnah::tracker {

const char* prayerKey(Prayer prayer) {
    switch (prayer) {
        case Prayer::Fajr: return "fajr";
        case Prayer::Dhuhr: return "dhuhr";
        case Prayer::Jumuah: return "jumuah";
        case Prayer::Asr: return "asr";
        case Prayer::Maghrib: return "maghrib";
        case Prayer::Isha: return "isha";
    }
    return "dhuhr";
}

std::optional<Prayer> parsePrayer(const QString& key) {
    const Prayer all[] = {Prayer::Fajr, Prayer::Dhuhr, Prayer::Jumuah, Prayer::Asr, Prayer::Maghrib, Prayer::Isha};
    for (Prayer p : all) {
        if (key == QLatin1String(prayerKey(p))) return p;
    }
    return std::nullopt;
}

int defaultRakahs(Prayer prayer) {
    switch (prayer) {
        case Prayer::Fajr:
        case Prayer::Jumuah: return 2;
        case Prayer::Maghrib: return 3;
        case Prayer::Dhuhr:
        case Prayer::Asr:
        case Prayer::Isha: return 4;
    }
    return 4;
}

bool validRakahs(int rakahs) { return rakahs >= 2 && rakahs <= 4; }

bool operator==(const TrackerSnapshot& a, const TrackerSnapshot& b) {
    return a.open == b.open && a.rakahs == b.rakahs && a.phase == b.phase && a.rakah == b.rakah && a.displayOnly == b.displayOnly &&
           a.prayer == b.prayer;
}

bool Tracker::open(std::optional<Prayer> prayer, std::optional<int> rakahs) {
    const TrackerSnapshot before = snap_;
    if (!snap_.open) {
        snap_.open = true;
        restart();
    }
    snap_.displayOnly = false;
    if (prayer) selectPrayer(*prayer);
    if (rakahs) setRakahs(*rakahs);
    return snap_ != before;
}

bool Tracker::openUnchosen(std::optional<int> rakahs) {
    const TrackerSnapshot before = snap_;
    if (!snap_.open) snap_.prayer = std::nullopt;
    open(std::nullopt, rakahs);
    return snap_ != before;
}

bool Tracker::close() {
    if (!snap_.open) return false;
    snap_.open = false;
    snap_.displayOnly = false;
    restart();
    return true;
}

bool Tracker::next() {
    if (stepsLocked() || snap_.phase == Phase::Tasbih) return false;
    if (snap_.rakah < snap_.rakahs) {
        ++snap_.rakah;
    } else {
        snap_.phase = Phase::Tasbih;
    }
    return true;
}

bool Tracker::prev() {
    if (stepsLocked()) return false;
    if (snap_.phase == Phase::Tasbih) {
        snap_.phase = Phase::Rakah;
        return true;
    }
    if (snap_.rakah <= 1) return false;
    --snap_.rakah;
    return true;
}

bool Tracker::reset() {
    if (stepsLocked() || (snap_.phase == Phase::Rakah && snap_.rakah == 1)) return false;
    restart();
    return true;
}

bool Tracker::last() {
    if (stepsLocked() || snap_.phase == Phase::Tasbih) return false;
    snap_.phase = Phase::Tasbih;
    snap_.rakah = snap_.rakahs;
    return true;
}

bool Tracker::setRakahs(int rakahs) {
    if (!validRakahs(rakahs) || rakahs == snap_.rakahs) return false;
    snap_.rakahs = rakahs;
    restart();
    if (snap_.prayer && defaultRakahs(*snap_.prayer) != rakahs) snap_.prayer = std::nullopt;
    return true;
}

bool Tracker::selectPrayer(Prayer prayer) {
    const TrackerSnapshot before = snap_;
    snap_.prayer = prayer;
    snap_.rakahs = defaultRakahs(prayer);
    restart();
    return snap_ != before;
}

bool Tracker::setDisplayOnly(bool on) {
    if (!snap_.open || snap_.displayOnly == on) return false;
    snap_.displayOnly = on;
    return true;
}

}  // namespace mithnah::tracker
