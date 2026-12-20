#!/bin/sh
# Verdict on the golden-image suites after a ctest run: a skipped golden is a failure, not a pass.
#   tools/ci/goldens_check_logs.sh [--update] <test-logs dir> <test name>...
# The per-test logs (<build>/test-logs/<name>.txt, cmake/MithnahModules.cmake) are QtTest's text output. ctest counts a QSKIP as a pass, and the
# golden suites skip silently when the pixels are not reproducible (not in the pinned Linux image, or MITHNAH_GOLDENS unset): on the bare CI
# runner that is how they ran for a whole phase without comparing anything. Per suite this requires: the log exists, a "Totals:" line, at least
# one pass, 0 failed, 0 skipped, no "SKIP" line.
# --update (MITHNAH_UPDATE_GOLDENS=1 runs, tools/ci/goldens.sh --update): the wall suite deliberately QSKIPs every scene it has just written
# ("golden written"); those skips alone are allowed. Any other skip still fails, and nothing else is relaxed.
set -u
update=0
if [ "${1:-}" = "--update" ]; then update=1; shift; fi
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
  written=0
  if [ "$update" = 1 ]; then written="$(grep -c '^SKIP.*golden written' "$log")"; fi
  passed="$(echo "$totals" | sed -n 's/^Totals: \([0-9]*\) passed.*/\1/p')"
  failed="$(echo "$totals" | sed -n 's/.* \([0-9]*\) failed.*/\1/p')"
  skipped="$(echo "$totals" | sed -n 's/.* \([0-9]*\) skipped.*/\1/p')"
  if [ "$((skips - written))" != 0 ] || [ "$(( ${skipped:-1} - written ))" != 0 ]; then
    if [ "$update" = 1 ]; then
      echo "GOLDENS FAIL: $name: skipped (${skips} SKIP lines, ${written} of them 'golden written'; $totals)"
      grep '^SKIP' "$log" | grep -v 'golden written' | head -3 | cut -c1-240
    else
      echo "GOLDENS FAIL: $name: skipped (${skips} SKIP lines; $totals)"; grep '^SKIP' "$log" | head -3 | cut -c1-240
    fi
    bad=1; continue
  fi
  if [ "${failed:-x}" != 0 ] || [ "${passed:-0}" -lt 1 ] 2>/dev/null; then echo "GOLDENS FAIL: $name: $totals"; bad=1; continue; fi
  echo "GOLDENS ok:   $name: $totals"
done
exit "$bad"
