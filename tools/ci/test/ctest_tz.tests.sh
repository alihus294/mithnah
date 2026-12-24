#!/bin/sh
# Self-test of tools/ci/ctest-tz.sh with a stand-in ctest that only prints its arguments.
# Needs the zone database (like ctest-tz.sh itself). Usage: sh tools/ci/test/ctest_tz.tests.sh
set -u
here="$(cd "$(dirname "$0")" && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
printf '#!/bin/sh\necho "TZ=$TZ ctest $*"\n' > "$tmp/ctest"
chmod +x "$tmp/ctest"
fail=0
check() { if [ "$2" = "$3" ]; then echo "PASS  $1"; else echo "FAIL  $1 (got '$2', want '$3')"; fail=1; fi; }

out="$(PATH="$tmp:$PATH" sh "$here/../ctest-tz.sh" build-x 2>&1)"
check "one pass per zone" "$(echo "$out" | grep -c '^TZ=.* ctest --test-dir build-x')" "3"
out="$(PATH="$tmp:$PATH" CTEST_TZ_ZONES=UTC sh "$here/../ctest-tz.sh" build-x -j2 2>&1)"
check "CTEST_TZ_ZONES limits the zones and extra ctest arguments reach ctest" "$(echo "$out" | grep -c '^TZ=UTC ctest --test-dir build-x --output-on-failure -j2')" "1"

# Row 65 of 1.0.4: a failing zone prints the failed tests' FAIL!/XPASS/QFATAL/Loc: lines (stand-in ctest that writes one failing log and exits 1)
mkdir -p "$tmp/fb/test-logs"
cat > "$tmp/fctest" <<'EOF2'
#!/bin/sh
printf 'PASS   : T::a()\nFAIL!  : T::b() boom\n   Loc: [t.cpp(9)]\nTotals: 1 passed, 1 failed, 0 skipped, 0 blacklisted, 1ms\n' > "$TESTLOGS/test_t.txt"
printf 'PASS   : U::a()\nTotals: 1 passed, 0 failed, 0 skipped, 0 blacklisted, 1ms\n' > "$TESTLOGS/test_u.txt"
exit 1
EOF2
mkdir -p "$tmp/fbin"
cp "$tmp/fctest" "$tmp/fbin/ctest"
chmod +x "$tmp/fbin/ctest"
out="$(TESTLOGS="$tmp/fb/test-logs" PATH="$tmp/fbin:$PATH" CTEST_TZ_ZONES=UTC sh "$here/../ctest-tz.sh" "$tmp/fb" 2>&1)"
rc=$?
check "a failing zone keeps the failing exit code" "$rc" "1"
check "the failed test has a header" "$(echo "$out" | grep -c '^===== FAILED test_t ')" "1"
check "its FAIL! line is printed" "$(echo "$out" | grep -c '^FAIL!  : T::b() boom')" "1"
check "its Loc: line is printed" "$(echo "$out" | grep -c 'Loc: \[t.cpp(9)\]')" "1"
check "a passing test is not printed" "$(echo "$out" | grep -c 'test_u')" "0"
out="$(PATH="$tmp:$PATH" CTEST_TZ_ZONES=UTC sh "$here/../ctest-tz.sh" build-x 2>&1)"
check "a green zone prints no failure summary" "$(echo "$out" | grep -c 'failed tests under')" "0"
exit "$fail"
