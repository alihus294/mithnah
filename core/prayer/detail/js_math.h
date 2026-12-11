// JavaScript number and Date semantics that adhan-js 4.4.3 relies on, reproduced exactly (ECMA-262 operations named per function).
// Internal to core/prayer: other modules must not include this file.
//
// Why a separate layer: the port must equal adhan running on V8 to the millisecond. V8's Math.sin/cos/tan/asin/acos/atan/atan2 are
// fdlibm (verified bit for bit, see core/prayer/README.md), so they go to the vendored fdlibm and never to <cmath>, whose last bits
// differ between glibc and the Windows msvcrt. Math.floor/trunc/abs and + - * / are exact IEEE operations on every platform once
// x87 is off (-msse2 -mfpmath=sse -ffp-contract=off, cmake/MithnahDefaults.cmake). Math.round is NOT C round(): it rounds .5 up
// toward +infinity (-2.5 -> -2).
//
// Phase 3 ruling 4: nothing in core/prayer may import a function from the platform's libm (checked by the ctest
// prayer_no_platform_libm with nm). floor/ceil/trunc/fabs are therefore routed to the vendored fdlibm too (an unoptimised build
// otherwise calls the C library's floor/ceil/trunc), and JavaScript's `%` is an exact remainder written here (jsRemainder).
#pragma once

#include <cstdint>
#include <limits>

#include "fdlibm_api.h"

#include "common/civil_date.h"

namespace mithnah::prayer::js {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
/// Math.PI.
constexpr double kPi = 3.141592653589793;

inline double sin(double x) { return mithnah_fdlibm_sin(x); }
inline double cos(double x) { return mithnah_fdlibm_cos(x); }
inline double tan(double x) { return mithnah_fdlibm_tan(x); }
inline double asin(double x) { return mithnah_fdlibm_asin(x); }
inline double acos(double x) { return mithnah_fdlibm_acos(x); }
inline double atan(double x) { return mithnah_fdlibm_atan(x); }
inline double atan2(double y, double x) { return mithnah_fdlibm_atan2(y, x); }
/// Math.pow. V8 uses the C library's pow here (flag --use-std-math-pow); we use fdlibm for a platform-independent result. Its only
/// callers are Math.pow(T, 2) (fdlibm returns T*T, identical to V8) and Math.pow(T, 3) terms that are 1e-8 of the sum they are added
/// to, so a last-bit difference is absorbed; tests/unit/prayer proves the sums identical for every day 1900..2200 (the service's range).
inline double pow(double x, double y) { return mithnah_fdlibm_pow(x, y); }

inline bool isNaN(double x) { return x != x; }
inline bool isInf(double x) { return x == std::numeric_limits<double>::infinity() || x == -std::numeric_limits<double>::infinity(); }
inline bool isFinite(double x) { return !isNaN(x) && !isInf(x); }
/// Math.floor / Math.abs (exact; fdlibm's floor and fabs, which keep -0 and NaN as IEEE requires).
inline double floor(double x) { return mithnah_fdlibm_floor(x); }
inline double abs(double x) { return mithnah_fdlibm_fabs(x); }
/// Math.ceil (exact): ceil(x) = -floor(-x), so ceil(-0.5) = -0 and ceil(-0) = -0 as in JavaScript.
inline double ceil(double x) { return -mithnah_fdlibm_floor(-x); }
/// Math.trunc (exact): toward zero, keeping the sign of zero (trunc(-0.5) = -0).
inline double trunc(double x) { return x < 0 ? -mithnah_fdlibm_floor(-x) : mithnah_fdlibm_floor(x); }

/// JavaScript `n % d` (ECMA-262 Number::remainder), exact: the result is n - d * q for the integer q with the sign of n / d and the
/// largest magnitude for which the result keeps the sign of n; this equals C fmod. NaN if n or d is NaN, n is infinite or d is
/// zero; n if d is infinite or n is zero. Long division on doubles: t runs through |d| * 2^k, and every subtraction r - t has
/// t <= r < 2t, so it is exact (Sterbenz lemma). At most ~2100 steps (the exponent range).
inline double jsRemainder(double n, double d) {
    if (isNaN(n) || isNaN(d) || isInf(n) || d == 0.0) return std::numeric_limits<double>::quiet_NaN();
    if (isInf(d) || n == 0.0) return n;
    const double ad = abs(d);
    double r = abs(n);
    if (r < ad) return n;
    double t = ad;
    int k = 0;
    while (t <= r * 0.5) {  // largest t = |d| * 2^k with t <= r (r < 2t afterwards)
        t *= 2.0;
        ++k;
    }
    for (; k >= 0; --k) {
        if (r >= t) r -= t;  // invariant r < 2t, so this is exact and leaves r < t
        t *= 0.5;            // exact: t stays |d| * 2^(k-1) >= |d| while k >= 1
    }
    return n < 0 ? -r : r;  // the sign of n (also for a zero result: -8 % 4 is -0)
}

/// Math.round (ECMA-262 21.3.2.28): the integer closest to x, ties toward +infinity; NaN, infinities, +-0 unchanged; -0.5 <= x < 0
/// gives -0.
inline double round(double x) {
    if (isNaN(x) || isInf(x)) return x;
    if (x < 0 && x >= -0.5) return -0.0;
    const double r = floor(x);
    return (x - r >= 0.5) ? r + 1.0 : r;
}

/// Math.sign: NaN -> NaN, +0/-0 -> itself, otherwise +1/-1.
inline double sign(double x) {
    if (isNaN(x) || x == 0.0) return x;
    return x > 0.0 ? 1.0 : -1.0;
}

/// ToBoolean of a number (`if (x)`, `x || 0`): false for +0, -0 and NaN.
inline bool truthy(double x) { return !(x == 0.0 || isNaN(x)); }
/// `x || 0` for a number.
inline double orZero(double x) { return truthy(x) ? x : 0.0; }

// ---- Date (a Date is its time value: integer-valued ms since the epoch, or NaN for an Invalid Date) -------------------------

constexpr double kMsPerDay = 86400000.0;

/// TimeClip (ECMA-262 21.4.1.31): NaN unless finite and |t| <= 8.64e15, then ToIntegerOrInfinity (toward zero), -0 -> +0.
inline double timeClip(double t) {
    if (!isFinite(t) || abs(t) > 8.64e15) return kNaN;
    const double r = trunc(t);
    return r == 0.0 ? 0.0 : r;
}

/// MakeDay (21.4.1.28) for integral year/month/date; NaN for non-finite input. Years outside what CivilDate arithmetic handles give NaN.
inline double makeDay(double year, double month, double date) {
    if (!isFinite(year) || !isFinite(month) || !isFinite(date)) return kNaN;
    const double y = trunc(year), m = trunc(month), dt = trunc(date);
    const double ym = y + floor(m / 12.0);
    if (abs(ym) > 400000.0) return kNaN;  // beyond the Date range anyway (TimeClip would reject it)
    const double mn = m - 12.0 * floor(m / 12.0);  // R modulo: 0..11
    const auto day = common::daysFromCivil(common::CivilDate{static_cast<int>(ym), static_cast<int>(mn) + 1, 1});
    return static_cast<double>(day) + dt - 1.0;
}

/// MakeTime (21.4.1.27) for hour/minute/second/ms, with the IEEE operation order the specification prescribes.
inline double makeTime(double h, double m, double s, double ms) {
    if (!isFinite(h) || !isFinite(m) || !isFinite(s) || !isFinite(ms)) return kNaN;
    return ((trunc(h) * 3600000.0 + trunc(m) * 60000.0) + trunc(s) * 1000.0) + trunc(ms);
}

/// MakeDate (21.4.1.29).
inline double makeDate(double day, double time) {
    if (!isFinite(day) || !isFinite(time)) return kNaN;
    const double tv = day * kMsPerDay + time;
    return isFinite(tv) ? tv : kNaN;
}

/// `new Date(Date.UTC(year, month0, date, h, mi, s))`: month0 is 0-based like JavaScript.
inline double dateUtc(double year, double month0, double date, double h, double mi, double s) {
    return timeClip(timeClip(makeDate(makeDay(year, month0, date), makeTime(h, mi, s, 0.0))));
}

/// `new Date(number)`.
inline double newDate(double t) { return timeClip(t); }

/// Date.prototype.getUTCSeconds: SecFromTime(t) = floor(t / 1000) modulo 60; NaN for an Invalid Date.
inline double getUtcSeconds(double t) {
    if (isNaN(t)) return kNaN;
    const double s = floor(t / 1000.0);
    return s - 60.0 * floor(s / 60.0);
}

}  // namespace mithnah::prayer::js
