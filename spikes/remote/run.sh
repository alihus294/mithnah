#!/usr/bin/env bash
# Spike 0c full check: build with ASan+UBSan in mithnah-qt, start under supervisor, run Playwright e2e (Chromium+WebKit mobile
# emulation) in the official Playwright image, run raw.py, stop gracefully, assert there is no sanitizer report.
# Requires docker, images mithnah-qt (spikes/env) and mcr.microsoft.com/playwright:v1.66.0-jammy. Evidence goes to out/remote/.
set -u
cd "$(dirname "$0")/../.."
REPO="$PWD"
OUT="$REPO/out/remote"
PW_IMAGE=mcr.microsoft.com/playwright:v1.66.0-jammy
mkdir -p "$OUT"
: > "$OUT/server.log"
rc=0

echo "== build (ASan+UBSan, -Wall -Wextra -Werror)"
docker run --rm --user "$(id -u):$(id -g)" -v "$REPO":/src mithnah-qt bash -c \
  "cmake -S /src/spikes/remote -B /src/out/remote/build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DMITHNAH_SANITIZE=address,undefined >/dev/null && cmake --build /src/out/remote/build -j4 2>&1 | tail -3" || exit 1

echo "== start server under supervisor"
python3 spikes/remote/test/supervisor.py --repo "$REPO" --log "$OUT/server.log" > "$OUT/supervisor.out" 2>&1 &
SUP=$!
for i in $(seq 1 60); do grep -q "SUPERVISOR READY" "$OUT/supervisor.out" 2>/dev/null && break; sleep 1; done
grep -q "SUPERVISOR READY" "$OUT/supervisor.out" || { echo "supervisor failed"; cat "$OUT/supervisor.out"; kill $SUP; exit 1; }

echo "== e2e (Playwright, Chromium + WebKit, mobile emulation)"
docker run --rm --network host --ipc=host --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$REPO/spikes/remote/test":/work -v "$OUT":/out -w /work "$PW_IMAGE" \
  bash -c "npm install --no-audit --no-fund --loglevel=error >/dev/null 2>&1; node e2e.mjs" | tee "$OUT/e2e.txt"
[ "${PIPESTATUS[0]}" -eq 0 ] || rc=1

echo "== raw.py (malformed / oversized / slow / half-open / invalid upgrade)"
python3 spikes/remote/test/raw.py | tee "$OUT/raw.txt"
[ "${PIPESTATUS[0]}" -eq 0 ] || rc=1

echo "== graceful stop + sanitizer log check"
curl -s -X POST http://127.0.0.1:9100/stop; echo
wait $SUP 2>/dev/null
docker rm -f mithnah-remote-srv >/dev/null 2>&1
if grep -E "ERROR: (Address|Leak)Sanitizer|runtime error:|SUMMARY: (Address|Leak|Undefined)" "$OUT/server.log"; then
  echo "SANITIZER REPORT FOUND"; rc=1
else
  echo "no ASan/LSan/UBSan report in server.log"
fi
grep -E "STATS|=== (start|stopped)" "$OUT/server.log"
[ "$rc" -eq 0 ] && echo "0c RESULT: PASS" || echo "0c RESULT: FAIL"
exit $rc
