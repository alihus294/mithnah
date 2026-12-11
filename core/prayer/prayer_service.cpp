#include "prayer/prayer_service.h"

#include <QString>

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

// Validity guard (Phase 3 ruling 1), on the method's own UNROUNDED times: flag only a missing value, asr before dhuhr, or asr
// after sunset. Non-strict: equal instants pass. NaN fails every comparison, so it is reported before the order is looked at.
std::optional<Error> checkValidity(const adhan::PrayerTimes& pt, const std::string& where) {
    adhan::JsDate t[6];
    sixTimes(pt, t);
    for (int i = 0; i < 6; ++i) {
        if (!t[i].valid()) return fail(errors::kInvalidResult, std::string("calculation produced invalid ") + kKeys[i] + " at " + where);
    }
    if (!pt.sunset.valid()) return fail(errors::kInvalidResult, "calculation produced invalid sunset at " + where);
    if (pt.asr.t < pt.dhuhr.t) return fail(errors::kOutOfOrder, "asr is before dhuhr at " + where);
    if (pt.asr.t > pt.sunset.t) return fail(errors::kOutOfOrder, "asr is after sunset at " + where);
    return std::nullopt;
}

std::string describe(const DayRequest& r) {
    return num(r.latitude) + "," + num(r.longitude) + " on " + std::to_string(r.date.y) + "-" + std::to_string(r.date.m) + "-" +
           std::to_string(r.date.d);
}

}  // namespace

bool inSupportedRange(const common::CivilDate& date) {
    if (!common::isValid(date)) return false;
    const std::int64_t day = common::daysFromCivil(date);
    return day >= common::daysFromCivil(kMinDate) && day <= common::daysFromCivil(kMaxDate);
}

bool isUnavailableAtLocation(const Error& error) {
    return error.code == errors::kPolarLatitude || error.code == errors::kInvalidResult || error.code == errors::kOutOfOrder;
}

std::string resolveMethod(const std::string& method, double latitude, double longitude, const RegionTable& regions) {
    if (method != kAutoMethodId) return method;
    return regions.defaultMethodFor(latitude, longitude);
}

int clampMaghribDelayMinutes(double raw) {
    if (!js::isFinite(raw)) return 0;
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
    if (!inSupportedRange(request.date)) return fail(errors::kBadDate, "date outside 1900-01-01 .. 2200-12-31 at " + describe(request));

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

    // Validity guard on the method's own times, unrounded: without the user's adjustments (which may legitimately reorder them)
    // and with Rounding::None (minute rounding can make two ordered instants equal; Phase 2 review F1).
    {
        adhan::CalculationParameters plain = *params;
        plain.adjustments = adhan::PrayerAdjustments{};
        plain.rounding = adhan::Rounding::None;
        const adhan::PrayerTimes base(coords, request.date, plain);
        if (const auto bad = checkValidity(base, describe(request))) return *bad;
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
    if (js::truthy(delay) && js::isFinite(delay) && delay > 0) {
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

Result<NextPrayerState> nextPrayer(const DayRequest& request, UtcMs now, const RegionTable& regions) {
    const auto unavailable = [](const Error& e) {
        NextPrayerState s;
        s.unavailableCode = e.code;
        return s;
    };
    const Result<PrayerDay> today = calculateDay(request, regions);
    if (!today) {
        if (isUnavailableAtLocation(today.error())) return unavailable(today.error());
        return today.error();
    }
    if (const auto next = nextPrayerWithinDay(today.value(), now)) return NextPrayerState{*next, {}};
    DayRequest tomorrowRequest = request;
    tomorrowRequest.date = common::addDays(request.date, 1);
    const Result<PrayerDay> tomorrow = calculateDay(tomorrowRequest, regions);
    if (!tomorrow) {
        // Today computed, so location and method are fine: a failing tomorrow is unavailable there, or past kMaxDate.
        if (isUnavailableAtLocation(tomorrow.error()) || tomorrow.error().code == errors::kBadDate) return unavailable(tomorrow.error());
        return tomorrow.error();
    }
    return NextPrayerState{NextPrayer{NextPrayerName::Fajr, tomorrow.value().fajr, true}, {}};
}

}  // namespace mithnah::prayer
