/* The fdlibm 5.3 functions Mithnah uses, under their renamed symbols (mithnah_fdlibm_prefix.h). Not part of upstream fdlibm.
 *
 * Why: the prayer-time port must reproduce adhan-js running on V8 bit for bit. V8's Math.sin/cos/tan/asin/acos/atan/atan2 are ports of
 * fdlibm, while the platform C library (glibc, Windows msvcrt) gives different last bits. Calling these functions instead of <cmath>
 * makes the results identical on every platform. asin/acos/atan2/pow/sqrt are the __ieee754_* cores (no SVID/errno wrappers). */
#ifndef MITHNAH_FDLIBM_API_H
#define MITHNAH_FDLIBM_API_H

#ifdef __cplusplus
extern "C" {
#endif

double mithnah_fdlibm_sin(double x);
double mithnah_fdlibm_cos(double x);
double mithnah_fdlibm_tan(double x);
double mithnah_fdlibm_atan(double x);
double mithnah_fdlibm_asin(double x);
double mithnah_fdlibm_acos(double x);
double mithnah_fdlibm_atan2(double y, double x);
double mithnah_fdlibm_pow(double x, double y);
double mithnah_fdlibm_sqrt(double x);
double mithnah_fdlibm_floor(double x);
double mithnah_fdlibm_fabs(double x);
/* C fmod (exact remainder, sign of x): fdlibm's __ieee754_fmod, vendored by phase 4-6 ruling 11 so a remainder never has to come
 * from the platform libm. Equals JavaScript's `%` (ECMA-262 Number::remainder) for every input; core/prayer's jsRemainder is
 * checked against it in tests/unit/fdlibm. */
double mithnah_fdlibm_fmod(double x, double y);

#ifdef __cplusplus
}
#endif

#endif
