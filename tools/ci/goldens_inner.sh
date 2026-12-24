#!/bin/sh
# Runs INSIDE the repo's docker image (tools/env/Dockerfile, mithnah-qt-dev): builds the golden-image suites and runs them with MITHNAH_GOLDENS=1.
#   docker run --rm -v "$PWD":/src:ro -v "$OUT":/out mithnah-qt-dev sh /src/tools/ci/goldens_inner.sh [/src] [/tmp/goldens-build] [/out]
# (tools/ci/goldens.sh is the host side.) The suites are the tests/visual/*/ targets named test_*_golden; their list is read from the
# CMakeLists, so a new golden suite is picked up and a deleted one is noticed (MIN_SUITES). A skip fails the step (goldens_check_logs.sh).
# With MITHNAH_UPDATE_GOLDENS=1 in the environment (tools/ci/goldens.sh --update) it regenerates: the suites write their PNGs into the source
# tree, so the build runs on a writable copy of /src, and every changed or new golden is copied to <out>/goldens-regenerated/<repo path>.
# The only skips tolerated then are the wall's own "golden written" ones; any other skip still fails.
set -eu
src="${1:-/src}"
orig="$src"
build="${2:-/tmp/goldens-build}"
out="${3:-}"
MIN_SUITES=13   # pairing, slideshow, onboarding, wall, settings, tracker, help, library, place_confirm, usb_prompt, usb_message, error_toast, splash
export MITHNAH_GOLDENS=1
update=0
if [ "${MITHNAH_UPDATE_GOLDENS:-}" = 1 ]; then update=1; else unset MITHNAH_UPDATE_GOLDENS; fi
names="$(grep -ho 'mithnah_add_unit_test(test_[a-z0-9_]*_golden' "$src"/tests/visual/*/CMakeLists.txt | sed 's/.*(//' | sort -u)"
n="$(echo "$names" | grep -c . || true)"
echo "golden suites ($n): $(echo $names)"
if [ "$n" -lt "$MIN_SUITES" ]; then echo "GOLDENS FAIL: found $n golden suites, expected at least $MIN_SUITES (a suite was removed or renamed)"; exit 1; fi
if [ "$update" = 1 ]; then
  echo "UPDATE MODE: regenerating the goldens in a writable copy of $orig (nothing is compared)"
  src=/tmp/goldens-src-rw
  rm -rf "$src"
  mkdir -p "$src"
  (cd "$orig" && tar cf - --anchored --exclude=./.git --exclude=./build --exclude=./out-goldens .) | (cd "$src" && tar xf -)
fi
cmake -S "$src" -B "$build" -G Ninja
# shellcheck disable=SC2086
cmake --build "$build" -j "${GOLDENS_JOBS:-4}" --target $names -- -k 0   # every compile error in one run
re="^($(echo $names | tr ' ' '|'))\$"
rc=0
ctest --test-dir "$build" -R "$re" --output-on-failure || rc=$?
if [ "$update" = 1 ]; then
  sh "$orig/tools/ci/goldens_check_logs.sh" --update "$build/test-logs" $names || rc=1
else
  sh "$src/tools/ci/goldens_check_logs.sh" "$build/test-logs" $names || rc=1
fi
if [ "$rc" != 0 ]; then
  # row 65 of 1.0.4: the FAIL!/XPASS/QFATAL/Loc: lines of the failed suites, compactly (only reports; $rc stays the verdict)
  echo "=== failed golden suites (FAIL!/XPASS/QFATAL/Loc: lines of $build/test-logs) ==="
  python3 "$orig/tools/ci/failed_test_lines.py" "$build/test-logs" || true
fi
if [ "$update" = 1 ] && [ -n "$out" ] && [ -d "$out" ]; then
  dest="$out/goldens-regenerated"
  mkdir -p "$dest"
  list=/tmp/goldens-list.txt
  (cd "$src" && find . -path '*/golden/*' -name '*.png' | sort) > "$list"
  count=0
  while read -r f; do
    if [ ! -f "$orig/$f" ] || ! cmp -s "$src/$f" "$orig/$f"; then
      mkdir -p "$dest/$(dirname "$f")"
      cp "$src/$f" "$dest/$f"
      echo "regenerated: $f"
      count=$((count + 1))
    fi
  done < "$list"
  echo "goldens regenerated: $count changed or new PNG(s) of $(grep -c . "$list") in $dest"
fi
if [ "$update" = 1 ] && [ -n "$out" ] && [ -d "$src/tests/visual/wall/pictures" ]; then
  cp -r "$src/tests/visual/wall/pictures" "$out/wall-pictures"   # the wall's scenes on their painted plates: to look at, never committed
fi
if [ -n "$out" ] && [ -d "$out" ]; then
  cp -r "$build/test-logs" "$out/" 2>/dev/null || true
  # the image of a failed comparison, when a suite wrote one next to its golden, is the evidence
  find "$build" -name '*actual*.png' -o -name '*diff*.png' 2>/dev/null | head -50 | while read -r f; do cp "$f" "$out/" 2>/dev/null || true; done
fi
if [ -n "$out" ] && [ -n "${HOST_UID:-}" ]; then chown -R "$HOST_UID:${HOST_GID:-$HOST_UID}" "$out" 2>/dev/null || true; fi
exit "$rc"
