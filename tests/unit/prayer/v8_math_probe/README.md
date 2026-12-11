# V8 Math vs fdlibm probe (evidence for core/prayer, not built or run by ctest)

Reproduces the measurement behind the "fdlibm" choice (core/prayer/README.md). Run on a Linux host with Node 24.22.1 and gcc:

```bash
cd tests/unit/prayer/v8_math_probe
TZ=UTC node record.mjs            # writes cases.bin: every distinct Math.sin/cos/tan/asin/acos/atan/atan2/pow call adhan makes for
                                  # 4 methods x 74 cities x 156 dates x 2 madhabs + qibla, plus 200,000 random arguments per function
F=../../../../core/third_party/fdlibm
for s in $F/*.c; do gcc -O2 -msse2 -mfpmath=sse -ffp-contract=off -fno-strict-aliasing -fno-builtin -fwrapv -D__LITTLE_ENDIAN \
  -include $F/mithnah_fdlibm_prefix.h -c $s -o $(basename $s .c).o; done
gcc -O2 -ffp-contract=off -I$F compare.c *.o -lm -o compare && ./compare        # fdlibm vs V8 and glibc vs V8, bit for bit
gcc -O2 -ffp-contract=off -I$F pow_variants.c *.o -lm -o pow_variants && ./pow_variants
```

Result on 2026-12-11 (Node 24.22.1, glibc 2.39, gcc 13.3). The glibc and pow counts vary a little between runs because part of
the arguments is random (a second run: sin 13861, pow 21469 ...); the fdlibm trig columns were 0 in both runs:
```
sin    n=522007 fdlibm_vs_v8_diff=0 glibc_vs_v8_diff=13775
cos    n=497718 fdlibm_vs_v8_diff=0 glibc_vs_v8_diff=13059
tan    n=211545 fdlibm_vs_v8_diff=0 glibc_vs_v8_diff=8246
asin   n=346842 fdlibm_vs_v8_diff=0 glibc_vs_v8_diff=13879
acos   n=314922 fdlibm_vs_v8_diff=0 glibc_vs_v8_diff=24210
atan   n=223088 fdlibm_vs_v8_diff=0 glibc_vs_v8_diff=10097
atan2  n=200671 fdlibm_vs_v8_diff=0 glibc_vs_v8_diff=28999
pow    n=401194 fdlibm_vs_v8_diff=21471 glibc_vs_v8_diff=170
y=2 n=200597  ... glibc:170 fdlibm:0
y=3 n=200597  ... glibc:0 fdlibm:21471   (max difference 1 ulp)
```
`node --v8-options` shows `--use-std-math-pow` (default on): V8's Math.pow is the C library's pow, while Math.pow(T, 2) matched T*T
(fdlibm's result) in every recorded call. The 1-ulp cube differences cannot reach a result: test_prayer_units
`powDifferencesAreAbsorbed` proves every sum containing a cube unchanged under a 1-ulp move, for every day 1900..2100.
