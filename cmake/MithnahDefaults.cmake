# Shared build settings. Every own target calls mithnah_target_defaults(<target>).
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# The Windows build is ONE 32-bit MinGW 8.1 build (Win7 SP1 x86 .. Win11). A 64-bit toolchain is a configuration error.
if(WIN32 AND NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "Mithnah ships one 32-bit build: use the 32-bit MinGW 8.1 toolchain (Qt win32_mingw81), not a 64-bit one.")
endif()

# Floating-point determinism: the prayer-time port must match the layer-1/2 golden fixtures bit for bit on every platform, so every
# own target (and the third-party C it links, fdlibm) is compiled with SSE2 math and without fused multiply-add contraction.
# 32-bit x87 would compute in 80-bit registers and differ in the last bit; -mfpmath=sse also holds on x86-64 (the default there).
set(MITHNAH_IS_X86 FALSE)
if(WIN32 OR CMAKE_SYSTEM_PROCESSOR MATCHES "^([xX]86|[xX]86_64|AMD64|amd64|i[3-6]86)$")
  set(MITHNAH_IS_X86 TRUE)
endif()

# Flags shared by own code and third-party code (no warning policy here).
function(mithnah_apply_platform_flags target)
  target_compile_options(${target} PRIVATE -ffp-contract=off)
  if(MITHNAH_IS_X86)
    target_compile_options(${target} PRIVATE -msse2 -mfpmath=sse)
  endif()
  if(WIN32)
    # W2: Windows 7 SP1 API floor (headers expose nothing newer than 0x0601); i686 + SSE2 baseline.
    target_compile_definitions(${target} PRIVATE _WIN32_WINNT=0x0601 WINVER=0x0601 NTDDI_VERSION=0x06010000 UNICODE _UNICODE)
    target_compile_options(${target} PRIVATE -march=i686)
    # PE header states OS/subsystem 6.1 explicitly; DEP + ASLR on.
    get_target_property(_type ${target} TYPE)
    if(_type STREQUAL "EXECUTABLE")
      target_link_options(${target} PRIVATE
        -Wl,--major-subsystem-version,6 -Wl,--minor-subsystem-version,1
        -Wl,--major-os-version,6 -Wl,--minor-os-version,1
        -Wl,--nxcompat -Wl,--dynamicbase)
    endif()
  endif()
  if(MITHNAH_SANITIZE)
    if(WIN32)
      message(FATAL_ERROR "MITHNAH_SANITIZE is Linux-only (MinGW 8.1 has no sanitizers)")
    endif()
    target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -g)
    target_link_options(${target} PRIVATE -fsanitize=address,undefined)
  endif()
endfunction()

# Own code: warnings are errors on every platform (W2) plus the platform flags above.
function(mithnah_target_defaults target)
  target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
  mithnah_apply_platform_flags(${target})
endfunction()

# Third-party code we vendor (core/third_party/*): same platform and floating-point flags, but the upstream's own warning level; the
# vendored sources stay byte-identical to upstream. Add targeted -Wno-* only when a vendored file needs it, with a comment saying which.
function(mithnah_third_party_defaults target)
  mithnah_apply_platform_flags(${target})
endfunction()
