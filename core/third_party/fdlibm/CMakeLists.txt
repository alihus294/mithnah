# fdlibm 5.3 (netlib), vendored unmodified; provenance and SHA-256 in README.md. Only the files the prayer port needs.
# Target name `fdlibm` is required by core/CMakeLists.txt.
add_library(fdlibm STATIC
  e_acos.c e_asin.c e_atan2.c e_fmod.c e_pow.c e_rem_pio2.c e_sqrt.c
  k_cos.c k_rem_pio2.c k_sin.c k_tan.c
  s_atan.c s_copysign.c s_cos.c s_fabs.c s_floor.c s_scalbn.c s_sin.c s_tan.c)
target_include_directories(fdlibm PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
# __LITTLE_ENDIAN: fdlibm.h only auto-detects old i386-style macros; every target we build (x86, x86-64) is little-endian.
# -fno-strict-aliasing: fdlibm reads/writes the halves of a double through int pointers (*(1+(int*)&x)); its own readme warns that GCC
#   miscompiles this under optimisation otherwise. -fno-builtin: GCC must not replace these definitions/calls with its own builtins.
# The prefix header renames the exported symbols (see mithnah_fdlibm_prefix.h).
target_compile_definitions(fdlibm PRIVATE __LITTLE_ENDIAN)
# -fwrapv: fdlibm assumes 32-bit two's complement wrap-around (its readme, "ASSUMPTIONS"); e.g. e_atan2.c computes hx-0x3ff00000 with
#   hx negative. Without -fwrapv that is signed overflow (undefined, found by UBSan), with it GCC defines it as fdlibm expects.
target_compile_options(fdlibm PRIVATE -fno-strict-aliasing -fno-builtin -fwrapv
  -include "${CMAKE_CURRENT_SOURCE_DIR}/mithnah_fdlibm_prefix.h")
mithnah_third_party_defaults(fdlibm)
# fdlibm shifts negative ints left (e.g. e_pow.c `n<<20` to build an exponent). GCC defines this (manual, "Integers implementation":
# GCC does not use the latitude C99/C11 give to treat signed << as undefined), but -fsanitize=undefined still reports it. Only that
# one check is switched off, only for this vendored target; ASan and every other UBSan check stay on. Must follow
# mithnah_third_party_defaults so it comes after -fsanitize=undefined on the command line.
if(MITHNAH_SANITIZE)
  target_compile_options(fdlibm PRIVATE -fno-sanitize=shift-base)
endif()
