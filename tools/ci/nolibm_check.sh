#!/usr/bin/env bash
# No platform libm in core/prayer (PHASE4-6-ORDERS ruling 11: "no-libm check on MinGW objects too"; Phase 3 ruling 4).
#   tools/ci/nolibm_check.sh <build dir>
# Needs a configured+built tree (targets mithnah_prayer and fdlibm). Uses the toolchain the tree was configured with (CMAKE_NM, CMAKE_CXX_COMPILER,
# CMAKE_AR from CMakeCache.txt), so on the Windows runner it is MinGW 8.1's nm on the COFF archives, on Linux GNU nm on ELF.
#   1. the same check ctest runs (tests/unit/prayer/check_no_libm.cmake) on the real archives, with its verdict printed
#   2. a negative control: an object that DOES call libm's sin() next to a mithnah_fdlibm_ symbol must be refused by that same script.
#      A check that cannot fail proves nothing; this proves it can, on this toolchain.
# Runs under bash (Git for Windows on the runner, or Linux). Exit 1 on any problem.
set -uo pipefail
bd="${1:?usage: nolibm_check.sh <build dir>}"
here="$(cd "$(dirname "$0")" && pwd)"
# Git Bash on the runner: native Windows tools (cmake, nm, g++) get C:/... paths, never /tmp/... or /d/... (MSYS only converts some arguments).
native() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf '%s' "$1"; fi; }
script="$(native "$here/../../tests/unit/prayer/check_no_libm.cmake")"
cache() { sed -n "s/^$1:[A-Z]*=//p" "$bd/CMakeCache.txt" | head -1 | tr -d '\r'; }
NM="$(cache CMAKE_NM)"; CXX="$(cache CMAKE_CXX_COMPILER)"; AR="$(cache CMAKE_AR)"
for v in NM CXX AR; do [ -n "${!v}" ] || { echo "FAIL: $v not found in $bd/CMakeCache.txt"; exit 1; }; done
find_archive() { find "$bd" -name "$1" -type f | head -1; }
PRAYER="$(find_archive 'libmithnah_prayer.a')"; [ -n "$PRAYER" ] || PRAYER="$(find_archive 'mithnah_prayer.lib')"
FDLIBM="$(find_archive 'libfdlibm.a')"; [ -n "$FDLIBM" ] || FDLIBM="$(find_archive 'fdlibm.lib')"
PRAYER="$(native "$PRAYER")"; FDLIBM="$(native "$FDLIBM")"
[ -n "$PRAYER" ] && [ -n "$FDLIBM" ] || { echo "FAIL: archives not found under $bd (prayer='$PRAYER' fdlibm='$FDLIBM')"; exit 1; }
echo "nm      = $NM"; echo "prayer  = $PRAYER"; echo "fdlibm  = $FDLIBM"
"$NM" --version | head -1
echo "target of the objects: $("$CXX" -dumpmachine)"
echo "undefined symbols of core/prayer that name fdlibm: $("$NM" -g "$PRAYER" 2>/dev/null | grep -c ' U _*mithnah_fdlibm_')"

echo "--- 1. the real archives"
if cmake -DNM="$NM" -DPRAYER="$PRAYER" -DFDLIBM="$FDLIBM" -P "$script"; then echo "PASS: real archives import nothing from the platform libm"
else echo "FAIL: the real archives are refused"; exit 1; fi

echo "--- 2. negative control (must be refused)"
tmp="$(native "$(mktemp -d)")"; trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/bad.cpp" <<'CPP'
#include <cmath>
extern "C" double mithnah_fdlibm_sin(double);
double touches_libm(volatile double x) { return std::sin(x) + mithnah_fdlibm_sin(x); }
CPP
"$CXX" -O0 -c "$tmp/bad.cpp" -o "$tmp/bad.o" || { echo "FAIL: cannot compile the control object"; exit 1; }
"$AR" rcs "$tmp/libbad.a" "$tmp/bad.o"
out="$(cmake -DNM="$NM" -DPRAYER="$tmp/libbad.a" -DFDLIBM="$FDLIBM" -P "$script" 2>&1)"; rc=$?
echo "$out" | head -5
if [ $rc -ne 0 ] && echo "$out" | grep -q 'platform libm'; then echo "PASS: the control object (std::sin) was refused"
else echo "FAIL: the control object was NOT refused (rc=$rc): the check cannot fail"; exit 1; fi
echo "RESULT: PASS (no-libm check on $("$CXX" -dumpmachine) objects)"
