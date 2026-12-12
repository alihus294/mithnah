/* Force-included into every fdlibm translation unit (see CMakeLists.txt). Not part of upstream fdlibm 5.3.
 *
 * Renames every external symbol the vendored files define, so the static library never interposes the C library's own sin, cos,
 * floor, ... for Qt or anything else linked into the same executable. The upstream sources stay byte-identical to netlib (their
 * SHA-256 values are recorded in README.md). Our code calls the renamed functions through fdlibm_api.h. */
#ifndef MITHNAH_FDLIBM_PREFIX_H
#define MITHNAH_FDLIBM_PREFIX_H

#define sin mithnah_fdlibm_sin
#define cos mithnah_fdlibm_cos
#define tan mithnah_fdlibm_tan
#define atan mithnah_fdlibm_atan
#define fabs mithnah_fdlibm_fabs
#define floor mithnah_fdlibm_floor
#define scalbn mithnah_fdlibm_scalbn
#define copysign mithnah_fdlibm_copysign
#define __ieee754_acos mithnah_fdlibm_acos
#define __ieee754_asin mithnah_fdlibm_asin
#define __ieee754_atan2 mithnah_fdlibm_atan2
#define __ieee754_fmod mithnah_fdlibm_fmod
#define __ieee754_pow mithnah_fdlibm_pow
#define __ieee754_sqrt mithnah_fdlibm_sqrt
#define sqrt mithnah_fdlibm_sqrt
#define __ieee754_rem_pio2 mithnah_fdlibm_rem_pio2
#define __kernel_sin mithnah_fdlibm_kernel_sin
#define __kernel_cos mithnah_fdlibm_kernel_cos
#define __kernel_tan mithnah_fdlibm_kernel_tan
#define __kernel_rem_pio2 mithnah_fdlibm_kernel_rem_pio2

#endif
