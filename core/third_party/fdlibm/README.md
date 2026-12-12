# fdlibm 5.3 (vendored)

- **What:** FDLIBM 5.3, "Freely Distributable LIBM", developed at Sun Microsystems. Only the files the prayer-time port needs:
  sin, cos, tan, asin, acos, atan, atan2, pow and their kernels (argument reduction, sqrt, floor, scalbn, copysign, fabs), and
  fmod (`e_fmod.c`, phase 4-6 ruling 11).
- **Source:** https://www.netlib.org/fdlibm/ (official netlib distribution), each file fetched individually as
  `https://www.netlib.org/fdlibm/<name>` on 2026-12-11. Version from the upstream `readme`: "Announcing FDLIBM Version 5.3".
  `e_fmod.c` was fetched on 2026-12-12 from `https://netlib.org/fdlibm/e_fmod.c` (the `www.` address now answers with a 301 to it);
  the same fetch of `e_acos.c` reproduced the SHA-256 recorded below, so it is the same distribution.
- **Licence:** every file carries Sun's notice: "Permission to use, copy, modify, and distribute this software is freely granted,
  provided that this notice is preserved." The notices are kept unmodified in each file.
- **Unmodified:** the upstream files below are byte-identical to netlib. Our additions are only `CMakeLists.txt`,
  `mithnah_fdlibm_prefix.h` (force-included; renames the exported symbols to `mithnah_fdlibm_*` so the C library's own `sin`,
  `floor`, ... are never interposed), `fdlibm_api.h` (declarations for our code) and this file.
- **Build flags** (`CMakeLists.txt`): `-D__LITTLE_ENDIAN` (fdlibm.h only auto-detects old i386 macros), `-fno-strict-aliasing`
  (fdlibm accesses the words of a double through `int*`; its readme warns GCC miscompiles this under optimisation), `-fwrapv`
  (fdlibm assumes two's complement wrap-around; e.g. `e_atan2.c` overflows `hx-0x3ff00000` for negative x, which UBSan reports
  as undefined otherwise), `-fno-builtin`,
  plus the project-wide `-msse2 -mfpmath=sse -ffp-contract=off` via `mithnah_third_party_defaults`. Under `MITHNAH_SANITIZE`
  only `-fno-sanitize=shift-base` is added (fdlibm left-shifts negative ints, which GCC defines but UBSan reports).

## Why fdlibm
adhan-js runs on V8, whose `Math.sin/cos/tan/asin/acos/atan/atan2` are ports of fdlibm. Measured (core/prayer/README.md): these
functions here equal V8 bit for bit on all 2,316,793 recorded arguments (twice, see tests/unit/prayer/v8_math_probe); glibc's
libm differed on about 112,000 of them. `Math.pow` in V8 is
the C library's pow (`--use-std-math-pow`); see core/prayer/README.md for why fdlibm's pow is still used.

## SHA-256 of the upstream files
```
bc9fbb24c214030604c0df4c811370f37d511e0c72580767d8c81bd68b0c3a5a  e_acos.c
4ec96c4c7747df94911404b1577e404e13efc51e104f1934e72b536b61adc911  e_asin.c
61dbf9edc927468280ccde872ecfb7cb1ea7cbaf6e1b28e7021c968abe5f7c6e  e_atan2.c
2657de1a6c8ab69116449769e0c9e7bb4f71dae3233b35be65421cba635f5809  e_fmod.c
763b86baa63eb3518b43f7f3e44e5ed10992b62650f4a45c3a2ea6015e6d5122  e_pow.c
3a08dd4a38f9f9fc9478a33ca05cb81a6566f1010ab14412e97cae091bede16b  e_rem_pio2.c
2a6e784d1089eb6351df7e59037de4240d11a5c61967611732f81ad96fe869ce  e_sqrt.c
64113c472c2676499288bc35a821b0867916552930bc52c7445d2c50dddf0e71  fdlibm.h
841086c75288f3f9fef03bae2a9dc24e99c3cdb2035e170c69452013a7b5befc  k_cos.c
5796209ea3fe1af88e22badeaed0f6a6aa923914e097e227c410527cb5815740  k_rem_pio2.c
75d391f3c124806ce14893cd038ae5dd10663e40430ffa174d5fddcb33012167  k_sin.c
9dfd4c84f7930da3184a6c425ce7901979c84088cf231c33a7edefc3e0f487c0  k_tan.c
c6f96d4eea94d45a47d5852ac96d3ec55fc1a04cff25d909c4264c7a8c5c11b9  readme
8583c253aed6318dee2a48135e3f3b1328d838a390372a69414ac41eb5ce5ce1  s_atan.c
459c18858c944a4e7062d38ab4dfb596edbe76706d24029c2dac766dcd2be3fd  s_copysign.c
bdcbea3c83b2d4aa521b9a5341f3e58b8cb9c8d326fcc4abb715f3704cf17799  s_cos.c
c6389f3e0472ec0157d648b3e4e80b405038acfaf3e85b961363ea483e3259f1  s_fabs.c
fbe8779a58d46879222ba6b390931b13118037c5123b8e89a73cf0231f643b4a  s_floor.c
9ad1bb374fc2951ec086474c82373b45bccfdecd34d631974dccf8633f40d99e  s_scalbn.c
4d5edb75368e4f8e0ac18682d3ae4b6944ba06801637cf0df6f378d6211f4c81  s_sin.c
f86caed50cf19150e0be229469785ce937d8d9b37046541408bce146180ba685  s_tan.c
```
