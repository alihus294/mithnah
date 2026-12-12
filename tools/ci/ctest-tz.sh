#!/bin/sh
# Run the whole ctest suite once per time zone: UTC, Asia/Baghdad (no DST, +3), America/New_York (DST, -5/-4).
# Every test must be green under all three (docs/rebuild/CONVENTIONS.md section 8). Usage: tools/ci/ctest-tz.sh <build-dir> [extra ctest args]
# Linux only: Windows ignores TZ (Qt reads the OS zone there). Needs the zone database (/usr/share/zoneinfo; in a bare docker image mount
# the host's: -v /usr/share/zoneinfo:/usr/share/zoneinfo:ro). A missing database would silently turn every zone into UTC, so it is
# checked first, and test_clock's tzEnvironmentIsEffective fails (MITHNAH_REQUIRE_TZ=1) if the zone did not really change.
set -u
build="${1:?usage: ctest-tz.sh <build-dir> [ctest args]}"
shift
fail=0
for tz in UTC Asia/Baghdad America/New_York; do
  off="$(TZ="$tz" date -d '2026-07-15 12:00:00 UTC' +%z)"
  case "$tz:$off" in
    UTC:+0000 | Asia/Baghdad:+0300 | America/New_York:-0400) ;;
    *) echo "ctest-tz: TZ=$tz gives offset $off here: the zone database is missing or wrong; refusing to run a vacuous matrix" >&2; exit 2 ;;
  esac
done
# CTEST_TZ_ZONES limits the run to some of the three (CI runs the slow sanitizer suite as one job per zone).
for tz in ${CTEST_TZ_ZONES:-UTC Asia/Baghdad America/New_York}; do
  echo "=== ctest under TZ=$tz ==="
  if ! TZ="$tz" MITHNAH_REQUIRE_TZ=1 ctest --test-dir "$build" --output-on-failure "$@"; then
    echo "=== FAILED under TZ=$tz ===" >&2
    fail=1
  fi
done
exit "$fail"
