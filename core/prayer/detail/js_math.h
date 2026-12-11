// JavaScript number and Date semantics that adhan-js 4.4.3 relies on, reproduced exactly (ECMA-262 operations named per function).
// Internal to core/prayer: other modules must not include this file.
//
// Why a separate layer: the port must equal adhan running on V8 to the millisecond. V8's Math.sin/cos/tan/asin/acos/atan/atan2 are
// fdlibm (verified bit for bit, see core/prayer/README.md), so they go to the vendored fdlibm and never to <cmath>, whose last bits
// differ between glibc and the Windows msvcrt. Math.floor/trunc/abs and + - * / are exact IEEE operations on every platform once
// x87 is off (-msse2 -mfpmath=sse -ffp-contract=off, cmake/MithnahDefaults.cmake). Math.round is NOT C round(): it rounds .5 up
// toward +infinity (-2.5 -> -2).
#pragma once

#include <cmath>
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
/// to, so a last-bit difference is absorbed; tests/unit/prayer proves the sums identical for every day 1900..2100.
inline double pow(double x, double y) { return mithnah_fdlibm_pow(x, y); }

inline bool isNaN(double x) { return x != x; }
/// Math.floor / Math.trunc / Math.abs (exact).
inline double floor(double x) { return std::floor(x); }
inline double trunc(double x) { return std::trunc(x); }
inline double abs(double x) { return std::fabs(x); }
/// Math.ceil (exact).
inline double ceil(double x) { return std::ceil(x); }

/// Math.round (ECMA-262 21.3.2.28): the integer closest to x, ties toward +infinity; NaN, infinities, +-0 unchanged; -0.5 <= x < 0
/// gives -0.
inline double round(double x) {
    if (isNaN(x) || std::isinf(x)) return x;
    if (x < 0 && x >= -0.5) return -0.0;
    const double r = std::floor(x);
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
    if (!std::isfinite(t) || std::fabs(t) > 8.64e15) return kNaN;
    const double r = std::trunc(t);
    return r == 0.0 ? 0.0 : r;
}

/// MakeDay (21.4.1.28) for integral year/month/date; NaN for non-finite input. Years outside what CivilDate arithmetic handles give NaN.
inline double makeDay(double year, double month, double date) {
    if (!std::isfinite(year) || !std::isfinite(month) || !std::isfinite(date)) return kNaN;
    const double y = std::trunc(year), m = std::trunc(month), dt = std::trunc(date);
    const double ym = y + std::floor(m / 12.0);
    if (std::fabs(ym) > 400000.0) return kNaN;  // beyond the Date range anyway (TimeClip would reject it)
    const double mn = m - 12.0 * std::floor(m / 12.0);  // R modulo: 0..11
    const auto day = common::daysFromCivil(common::CivilDate{static_cast<int>(ym), static_cast<int>(mn) + 1, 1});
    return static_cast<double>(day) + dt - 1.0;
}

/// MakeTime (21.4.1.27) for hour/minute/second/ms, with the IEEE operation order the specification prescribes.
inline double makeTime(double h, double m, double s, double ms) {
    if (!std::isfinite(h) || !std::isfinite(m) || !std::isfinite(s) || !std::isfinite(ms)) return kNaN;
    return ((std::trunc(h) * 3600000.0 + std::trunc(m) * 60000.0) + std::trunc(s) * 1000.0) + std::trunc(ms);
}

/// MakeDate (21.4.1.29).
inline double makeDate(double day, double time) {
    if (!std::isfinite(day) || !std::isfinite(time)) return kNaN;
    const double tv = day * kMsPerDay + time;
    return std::isfinite(tv) ? tv : kNaN;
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
    const double s = std::floor(t / 1000.0);
    return s - 60.0 * std::floor(s / 60.0);
}

}  // namespace mithnah::prayer::js
