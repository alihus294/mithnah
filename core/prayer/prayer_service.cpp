#include "prayer/prayer_service.h"

#include <QString>

#include <cmath>
#include <cstdint>

#include "prayer/detail/js_math.h"
#include "prayer/methods.h"

namespace mithnah::prayer {

namespace {

using common::Error;
using common::Result;
using common::UtcMs;

std::string num(double v) { return QString::number(v, 'g', 17).toStdString(); }

Error fail(const char* code, const std::string& message) { return Error{code, message}; }

// calculator.js POLAR_SAFE_METHODS
bool isPolarSafe(const std::string& method) { return method == "MoonsightingCommittee"; }

// calculator.js assertValidLocation (same order of checks).
std::optional<Error> checkLocation(double lat, double lng, const std::string& method) {
    if (js::isNaN(lat) || js::isNaN(lng)) return fail(errors::kBadLocation, "lat and lng must be finite numbers");
    if (lat < -90 || lat > 90) return fail(errors::kBadLocation, "lat out of range: " + num(lat));
    if (lng < -180 || lng > 180) return fail(errors::kBadLocation, "lng out of range: " + num(lng));
    if (js::abs(lat) > 65 && !isPolarSafe(method)) {
        return fail(errors::kPolarLatitude,
                    "polar/near-polar latitude " + num(lat) + " not supported by method " + method + "; MoonsightingCommittee only");
    }
    return std::nullopt;
}

const char* const kKeys[6] = {"fajr", "sunrise", "dhuhr", "asr", "maghrib", "isha"};

void sixTimes(const adhan::PrayerTimes& pt, adhan::JsDate out[6]) {
    out[0] = pt.fajr;
    out[1] = pt.sunrise;
    out[2] = pt.dhuhr;
    out[3] = pt.asr;
    out[4] = pt.maghrib;
    out[5] = pt.isha;
}

bool hasUserAdjustment(const adhan::PrayerAdjustments& a) {
    return js::orZero(a.fajr) != 0 || js::orZero(a.sunrise) != 0 || js::orZero(a.dhuhr) != 0 || js::orZero(a.asr) != 0 ||
           js::orZero(a.maghrib) != 0 || js::orZero(a.isha) != 0;
}

// Ruling 7: the method's own times must be strictly increasing. NaN never passes (it is reported as kInvalidResult earlier).
std::optional<Error> checkOrder(const adhan::PrayerTimes& pt, const std::string& where) {
    adhan::JsDate t[6];
    sixTimes(pt, t);
    for (int i = 0; i < 5; ++i) {
        if (!(t[i].t < t[i + 1].t)) {
            return fail(errors::kOutOfOrder, std::string(kKeys[i]) + " is not before " + kKeys[i + 1] + " at " + where);
        }
    }
    return std::nullopt;
}

std::string describe(const DayRequest& r) {
    return num(r.latitude) + "," + num(r.longitude) + " on " + std::to_string(r.date.y) + "-" + std::to_string(r.date.m) + "-" +
           std::to_string(r.date.d);
}

}  // namespace

bool isUnavailableAtLocation(const Error& error) {
    return error.code == errors::kPolarLatitude || error.code == errors::kInvalidResult || error.code == errors::kOutOfOrder;
}

std::string resolveMethod(const std::string& method, double latitude, double longitude, const RegionTable& regions) {
    if (method != kAutoMethodId) return method;
    return regions.defaultMethodFor(latitude, longitude);
}

int clampMaghribDelayMinutes(double raw) {
    if (!std::isfinite(raw)) return 0;
    const double r = js::round(raw);
    if (r < 0) return 0;
    if (r > 60) return 60;
    return static_cast<int>(r);
}

Result<PrayerDay> calculateDay(const DayRequest& request, const RegionTable& regions) {
    const std::string method = resolveMethod(request.method, request.latitude, request.longitude, regions);
    if (const auto bad = checkLocation(request.latitude, request.longitude, method)) return *bad;
    std::optional<adhan::CalculationParameters> params = methodParameters(method);
    if (!params) return fail(errors::kBadMethod, "unknown method: " + method);
    if (!common::isValid(request.date)) return fail(errors::kBadDate, "date is not a valid civil date");

    // calculator.js buildParameters: madhab and (when given) the user adjustments, `x || 0` each.
    params->madhab = request.madhab;
    params->adjustments.fajr = js::orZero(request.adjustments.fajr);
    params->adjustments.sunrise = js::orZero(request.adjustments.sunrise);
    params->adjustments.dhuhr = js::orZero(request.adjustments.dhuhr);
    params->adjustments.asr = js::orZero(request.adjustments.asr);
    params->adjustments.maghrib = js::orZero(request.adjustments.maghrib);
    params->adjustments.isha = js::orZero(request.adjustments.isha);

    const adhan::Coordinates coords{request.latitude, request.longitude};
    const adhan::PrayerTimes pt(coords, request.date, *params);

    adhan::JsDate times[6];
    sixTimes(pt, times);
    for (int i = 0; i < 6; ++i) {
        if (!times[i].valid()) {
            return fail(errors::kInvalidResult, std::string("calculation produced invalid ") + kKeys[i] + " at " + describe(request));
        }
    }

    // Ruling-7 guard on the method's own times (without the user's adjustments, which may legitimately reorder them).
    if (hasUserAdjustment(params->adjustments)) {
        adhan::CalculationParameters plain = *params;
        plain.adjustments = adhan::PrayerAdjustments{};
        const adhan::PrayerTimes base(coords, request.date, plain);
        adhan::JsDate b[6];
        sixTimes(base, b);
        for (int i = 0; i < 6; ++i) {
            if (!b[i].valid()) {
                return fail(errors::kInvalidResult, std::string("calculation produced invalid ") + kKeys[i] + " at " + describe(request));
            }
        }
        if (const auto bad = checkOrder(base, describe(request))) return *bad;
    } else if (const auto bad = checkOrder(pt, describe(request))) {
        return *bad;
    }

    PrayerDay day;
    day.date = request.date;
    day.method = method;
    day.madhab = request.madhab;
    day.fajr = *times[0].utc();
    day.sunrise = *times[1].utc();
    day.dhuhr = *times[2].utc();
    day.asr = *times[3].utc();
    double maghrib = times[4].t;
    day.isha = *times[5].utc();

    // Shar'i midnight: (maghrib + next civil day's fajr) / 2, before the delay. JavaScript keeps the .5 ms and `new Date` truncates it.
    const adhan::PrayerTimes nextDay(coords, common::addDays(request.date, 1), *params);
    if (nextDay.fajr.valid()) {
        const double midnightMs = (maghrib + nextDay.fajr.t) / 2;
        day.midnight = adhan::JsDate{js::newDate(midnightMs)}.utc();
    }

    const double delay = request.maghribDelayMinutes;
    if (js::truthy(delay) && std::isfinite(delay) && delay > 0) {
        const double r = js::round(delay);
        const double shift = (r > 0 ? r : 0) * 60 * 1000;
        maghrib = js::newDate(maghrib + shift);
    }
    const std::optional<UtcMs> m = adhan::JsDate{maghrib}.utc();
    if (!m) return fail(errors::kInvalidResult, "maghrib delay left the representable date range at " + describe(request));
    day.maghrib = *m;
    return day;
}

std::optional<NextPrayer> nextPrayerWithinDay(const PrayerDay& today, UtcMs now) {
    const struct {
        NextPrayerName name;
        std::optional<UtcMs> at;
    } sequence[] = {
        {NextPrayerName::Fajr, today.fajr},       {NextPrayerName::Sunrise, today.sunrise}, {NextPrayerName::Dhuhr, today.dhuhr},
        {NextPrayerName::Maghrib, today.maghrib}, {NextPrayerName::Midnight, today.midnight},
    };
    for (const auto& s : sequence) {
        if (s.at && *s.at >= now) return NextPrayer{s.name, *s.at, false};
    }
    return std::nullopt;
}

Result<NextPrayer> nextPrayer(const DayRequest& request, UtcMs now, const RegionTable& regions) {
    const Result<PrayerDay> today = calculateDay(request, regions);
    if (!today) return today.error();
    if (const auto next = nextPrayerWithinDay(today.value(), now)) return *next;
    DayRequest tomorrowRequest = request;
    tomorrowRequest.date = common::addDays(request.date, 1);
    const Result<PrayerDay> tomorrow = calculateDay(tomorrowRequest, regions);
    if (!tomorrow) return tomorrow.error();
    return NextPrayer{NextPrayerName::Fajr, tomorrow.value().fajr, true};
}

}  // namespace mithnah::prayer
