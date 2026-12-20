#!/bin/sh
# Self-test of tools/ci/goldens_check_logs.sh:  sh tools/ci/test/goldens_check_logs.tests.sh
here="$(cd "$(dirname "$0")" && pwd)"
check="$here/../goldens_check_logs.sh"
t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
fails=0
expect() {  # expect <0|1> <what> <names...>
  want="$1"; what="$2"; shift 2
  out="$(sh "$check" "$t" "$@" 2>&1)"; rc=$?
  if [ "$rc" = "$want" ]; then echo "  ok   $what"; else echo "  FAIL $what (rc=$rc, wanted $want)"; echo "$out" | sed 's/^/       /'; fails=$((fails + 1)); fi
}
printf 'Config: Using QtTest library 5.15.2\nPASS   : T::init()\nPASS   : T::one()\nTotals: 2 passed, 0 failed, 0 skipped, 0 blowups in 5ms\n' > "$t/ok.txt"
printf 'PASS   : T::init()\nSKIP   : T::one() goldens are compared only in the pinned Linux environment (/.dockerenv) or with MITHNAH_GOLDENS=1\nTotals: 1 passed, 0 failed, 1 skipped, 0 blowups in 5ms\n' > "$t/skip.txt"
printf 'PASS   : T::init()\nFAIL!  : T::one() pixels differ\nTotals: 1 passed, 1 failed, 0 skipped, 0 blowups in 5ms\n' > "$t/fail.txt"
printf 'PASS   : T::init()\n' > "$t/cut.txt"
printf 'Totals: 0 passed, 0 failed, 0 skipped, 0 blowups in 1ms\n' > "$t/none.txt"
printf 'PASS   : T::init()\nSKIP   : T::one() golden written\nTotals: 1 passed, 0 failed, 1 skipped, 0 blowups in 5ms\n' > "$t/written.txt"
expect 0 'a suite that compared everything passes' ok
expect 1 'a skipped suite fails (ctest would call it a pass)' skip
expect 1 'a golden written outside update mode fails' written
expect 1 'a failing suite fails' fail
expect 1 'a log without Totals (crash) fails' cut
expect 1 'a suite with no test fails' none
expect 1 'a missing log fails' nolog
expect 1 'one bad suite among good ones fails' ok skip ok
expect 0 'several good suites pass' ok ok
# --update (tools/ci/goldens.sh --update): only the wall's deliberate "golden written" skips are allowed
expectu() {  # expectu <0|1> <what> <names...>   (same as expect, with --update)
  want="$1"; what="$2"; shift 2
  out="$(sh "$check" --update "$t" "$@" 2>&1)"; rc=$?
  if [ "$rc" = "$want" ]; then echo "  ok   $what"; else echo "  FAIL $what (rc=$rc, wanted $want)"; echo "$out" | sed 's/^/       /'; fails=$((fails + 1)); fi
}
printf 'PASS   : T::init()\nSKIP   : T::one(a) golden written\n   Loc: [x.cpp(1)]\nSKIP   : T::one(b) golden written\n   Loc: [x.cpp(1)]\nTotals: 1 passed, 0 failed, 2 skipped, 0 blowups in 5ms\n' > "$t/written2.txt"
printf 'PASS   : T::init()\nSKIP   : T::one(a) golden written\nSKIP   : T::two() goldens are compared only in the pinned Linux environment\nTotals: 1 passed, 0 failed, 2 skipped, 0 blowups in 5ms\n' > "$t/mixed.txt"
expectu 0 'update mode: golden-written skips pass' written written2
expectu 0 'update mode: a suite that wrote nothing and skipped nothing passes' ok
expectu 1 'update mode: any other skip still fails' skip
expectu 1 'update mode: a golden-written skip next to another skip fails' mixed
expectu 1 'update mode: a failing suite still fails' fail
expectu 1 'update mode: a crash still fails' cut
expectu 1 'update mode: one bad suite among good ones fails' written skip
expect 2 'no names is a usage error'
echo
[ "$fails" = 0 ] && { echo "goldens_check_logs self-test: all assertions passed"; exit 0; }
echo "$fails assertion(s) FAILED"; exit 1
