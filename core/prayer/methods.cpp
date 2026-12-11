#include "prayer/methods.h"

namespace mithnah::prayer {

const char* const kAutoMethodId = "Auto";

namespace {

using adhan::CalculationParameters;

CalculationParameters make(const char* method, double fajrAngle, double ishaAngle, double ishaInterval = 0,
                           double maghribAngle = 0) {
    CalculationParameters p;
    p.method = method;
    p.fajrAngle = fajrAngle;
    p.ishaAngle = ishaAngle;
    p.ishaInterval = ishaInterval;
    p.maghribAngle = maghribAngle;
    return p;
}

// ---- adhan 4.4.3 CalculationMethod.js ---------------------------------------------------------------------------------------
CalculationParameters muslimWorldLeague() {
    CalculationParameters p = make("MuslimWorldLeague", 18, 17);
    p.methodAdjustments.dhuhr = 1;
    return p;
}
CalculationParameters egyptian() {
    CalculationParameters p = make("Egyptian", 19.5, 17.5);
    p.methodAdjustments.dhuhr = 1;
    return p;
}
CalculationParameters karachi() {
    CalculationParameters p = make("Karachi", 18, 18);
    p.methodAdjustments.dhuhr = 1;
    return p;
}
CalculationParameters ummAlQura() { return make("UmmAlQura", 18.5, 0, 90); }
CalculationParameters dubai() {
    CalculationParameters p = make("Dubai", 18.2, 18.2);
    p.methodAdjustments.sunrise = -3;
    p.methodAdjustments.dhuhr = 3;
    p.methodAdjustments.asr = 3;
    p.methodAdjustments.maghrib = 3;
    return p;
}
CalculationParameters moonsightingCommittee() {
    CalculationParameters p = make("MoonsightingCommittee", 18, 18);
    p.methodAdjustments.dhuhr = 5;
    p.methodAdjustments.maghrib = 3;
    return p;
}
CalculationParameters northAmerica() {
    CalculationParameters p = make("NorthAmerica", 15, 15);
    p.methodAdjustments.dhuhr = 1;
    return p;
}
CalculationParameters kuwait() { return make("Kuwait", 18, 17.5); }
CalculationParameters qatar() { return make("Qatar", 18, 0, 90); }
CalculationParameters singapore() {
    CalculationParameters p = make("Singapore", 20, 18);
    p.methodAdjustments.dhuhr = 1;
    p.rounding = adhan::Rounding::Up;
    return p;
}
CalculationParameters tehran() { return make("Tehran", 17.7, 14, 0, 4.5); }
CalculationParameters turkey() {
    CalculationParameters p = make("Turkey", 18, 17);
    p.methodAdjustments.sunrise = -7;
    p.methodAdjustments.dhuhr = 5;
    p.methodAdjustments.asr = 4;
    p.methodAdjustments.maghrib = 7;
    return p;
}

// ---- the old app's own factories (src/main/prayer-times/methods.js) ---------------------------------------------------------
// Jafari (Leva Institute, Qom): fajr 16, isha 14, maghrib 4 degrees.
CalculationParameters jafariLeva() { return make("Jafari", 16, 14, 0, 4); }
// Jafari with the astronomical 18 degree fajr. adhan's method string is "Jafari" as in the old factory.
CalculationParameters jafariWide() { return make("Jafari", 18, 14, 0, 4); }
// Qatif Astronomy Society: fajr 15.5, maghrib 4 degrees, isha 90 minutes. adhan counts the 90 minutes from SUNSET (not from the
// angle-based maghrib, as the old comment claims); reproduced, flagged for scholarly review (tests/golden/NOTES.md, item 1).
CalculationParameters qatifShia() { return make("QatifShia", 15.5, 0, 90, 4); }

struct Entry {
    const char* id;
    CalculationParameters (*factory)();
};

// Display order of the old METHODS array.
const Entry kMethods[] = {
    {"Jafari", jafariLeva},
    {"JafariWide", jafariWide},
    {"QatifShia", qatifShia},
    {"Tehran", tehran},
    {"UmmAlQura", ummAlQura},
    {"MuslimWorldLeague", muslimWorldLeague},
    {"Egyptian", egyptian},
    {"Karachi", karachi},
    {"Dubai", dubai},
    {"Qatar", qatar},
    {"Kuwait", kuwait},
    {"Singapore", singapore},
    {"Turkey", turkey},
    {"NorthAmerica", northAmerica},
    {"MoonsightingCommittee", moonsightingCommittee},
};

}  // namespace

const std::vector<std::string>& concreteMethodIds() {
    static const std::vector<std::string> ids = [] {
        std::vector<std::string> v;
        for (const Entry& e : kMethods) v.emplace_back(e.id);
        return v;
    }();
    return ids;
}

bool isValidMethodId(const std::string& id) { return id == kAutoMethodId || methodParameters(id).has_value(); }

std::optional<adhan::CalculationParameters> methodParameters(const std::string& id) {
    for (const Entry& e : kMethods) {
        if (id == e.id) return e.factory();
    }
    return std::nullopt;
}

}  // namespace mithnah::prayer
