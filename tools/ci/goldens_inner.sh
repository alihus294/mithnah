#!/bin/sh
# Runs INSIDE the repo's docker image (tools/env/Dockerfile, mithnah-qt-dev): builds the golden-image suites and runs them with MITHNAH_GOLDENS=1.
#   docker run --rm -v "$PWD":/src:ro -v "$OUT":/out mithnah-qt-dev sh /src/tools/ci/goldens_inner.sh [/src] [/tmp/goldens-build] [/out]
# (tools/ci/goldens.sh is the host side.) The suites are the tests/visual/*/ targets named test_*_golden; their list is read from the
# CMakeLists, so a new golden suite is picked up and a deleted one is noticed (MIN_SUITES). A skip fails the step (goldens_check_logs.sh).
set -eu
src="${1:-/src}"
build="${2:-/tmp/goldens-build}"
out="${3:-}"
MIN_SUITES=10   # pairing, slideshow, onboarding, wall, settings, tracker, help, library, place_confirm, usb_prompt
export MITHNAH_GOLDENS=1
names="$(grep -ho 'mithnah_add_unit_test(test_[a-z0-9_]*_golden' "$src"/tests/visual/*/CMakeLists.txt | sed 's/.*(//' | sort -u)"
n="$(echo "$names" | grep -c . || true)"
echo "golden suites ($n): $(echo $names)"
if [ "$n" -lt "$MIN_SUITES" ]; then echo "GOLDENS FAIL: found $n golden suites, expected at least $MIN_SUITES (a suite was removed or renamed)"; exit 1; fi
cmake -S "$src" -B "$build" -G Ninja
# shellcheck disable=SC2086
cmake --build "$build" -j "${GOLDENS_JOBS:-4}" --target $names
re="^($(echo $names | tr ' ' '|'))\$"
rc=0
ctest --test-dir "$build" -R "$re" --output-on-failure || rc=$?
sh "$src/tools/ci/goldens_check_logs.sh" "$build/test-logs" $names || rc=1
if [ -n "$out" ] && [ -d "$out" ]; then
  cp -r "$build/test-logs" "$out/" 2>/dev/null || true
  # the image of a failed comparison, when a suite wrote one next to its golden, is the evidence
  find "$build" -name '*actual*.png' -o -name '*diff*.png' 2>/dev/null | head -50 | while read -r f; do cp "$f" "$out/" 2>/dev/null || true; done
fi
if [ -n "$out" ] && [ -n "${HOST_UID:-}" ]; then chown -R "$HOST_UID:${HOST_GID:-$HOST_UID}" "$out" 2>/dev/null || true; fi
exit "$rc"
