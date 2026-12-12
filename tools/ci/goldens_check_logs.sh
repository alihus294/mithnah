#!/bin/sh
# Verdict on the golden-image suites after a ctest run: a skipped golden is a failure, not a pass.
#   tools/ci/goldens_check_logs.sh <test-logs dir> <test name>...
# The per-test logs (<build>/test-logs/<name>.txt, cmake/MithnahModules.cmake) are QtTest's text output. ctest counts a QSKIP as a pass, and the
# golden suites skip silently when the pixels are not reproducible (not in the pinned Linux image, or MITHNAH_GOLDENS unset): on the bare CI
# runner that is how they ran for a whole phase without comparing anything. Per suite this requires: the log exists, a "Totals:" line, at least
# one pass, 0 failed, 0 skipped, no "SKIP" line.
set -u
dir="${1:?usage: goldens_check_logs.sh <test-logs dir> <test name>...}"
shift
[ "$#" -gt 0 ] || { echo "goldens_check_logs: no test names given" >&2; exit 2; }
bad=0
for name in "$@"; do
  log="$dir/$name.txt"
  if [ ! -f "$log" ]; then echo "GOLDENS FAIL: $name: no log at $log (the suite did not run)"; bad=1; continue; fi
  totals="$(grep '^Totals:' "$log" | tail -1)"
  if [ -z "$totals" ]; then echo "GOLDENS FAIL: $name: no 'Totals:' line (the suite crashed or was cut off)"; bad=1; continue; fi
  skips="$(grep -c '^SKIP' "$log")"
  passed="$(echo "$totals" | sed -n 's/^Totals: \([0-9]*\) passed.*/\1/p')"
  failed="$(echo "$totals" | sed -n 's/.* \([0-9]*\) failed.*/\1/p')"
  skipped="$(echo "$totals" | sed -n 's/.* \([0-9]*\) skipped.*/\1/p')"
  if [ "$skips" != 0 ] || [ "${skipped:-x}" != 0 ]; then
    echo "GOLDENS FAIL: $name: skipped (${skips} SKIP lines; $totals)"; grep '^SKIP' "$log" | head -3 | cut -c1-240
    bad=1; continue
  fi
  if [ "${failed:-x}" != 0 ] || [ "${passed:-0}" -lt 1 ] 2>/dev/null; then echo "GOLDENS FAIL: $name: $totals"; bad=1; continue; fi
  echo "GOLDENS ok:   $name: $totals"
done
exit "$bad"
