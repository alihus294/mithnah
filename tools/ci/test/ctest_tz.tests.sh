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
exit "$fail"
