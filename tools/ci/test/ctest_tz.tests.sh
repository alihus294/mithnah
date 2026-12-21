#!/bin/sh
# Self-test of tools/ci/ctest-tz.sh's CTEST_UTC_ONLY (ruling 124) with a stand-in ctest that only prints its arguments.
# Needs the zone database (like ctest-tz.sh itself). Usage: sh tools/ci/test/ctest_tz.tests.sh
set -u
here="$(cd "$(dirname "$0")" && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
printf '#!/bin/sh\necho "TZ=$TZ ctest $*"\n' > "$tmp/ctest"
chmod +x "$tmp/ctest"
fail=0
check() { if [ "$2" = "$3" ]; then echo "PASS  $1"; else echo "FAIL  $1 (got '$2', want '$3')"; fail=1; fi; }

out="$(PATH="$tmp:$PATH" CTEST_UTC_ONLY='test_int_config_guard|test_int_remote' sh "$here/../ctest-tz.sh" build-x 2>&1)"
check "UTC pass runs everything (no -E)" "$(echo "$out" | grep -c '^TZ=UTC ctest .*-E')" "0"
check "Baghdad pass leaves the two heavy tests out" "$(echo "$out" | grep -c '^TZ=Asia/Baghdad ctest .*-E \^(test_int_config_guard|test_int_remote)\$')" "1"
check "New York pass leaves the two heavy tests out" "$(echo "$out" | grep -c '^TZ=America/New_York ctest .*-E \^(test_int_config_guard|test_int_remote)\$')" "1"
check "the skip is announced" "$(echo "$out" | grep -c 'not run in this zone (UTC only here)')" "2"
out="$(PATH="$tmp:$PATH" sh "$here/../ctest-tz.sh" build-x 2>&1)"
check "without CTEST_UTC_ONLY no zone excludes anything" "$(echo "$out" | grep -c ' -E ')" "0"
out="$(PATH="$tmp:$PATH" CTEST_TZ_ZONES=UTC CTEST_UTC_ONLY='x' sh "$here/../ctest-tz.sh" build-x -j2 2>&1)"
check "extra ctest arguments still reach ctest" "$(echo "$out" | grep -c '^TZ=UTC ctest --test-dir build-x --output-on-failure -j2')" "1"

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
