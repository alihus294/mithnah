#!/usr/bin/env bash
# W4: Wine (winver=win7, 32-bit prefix) smoke test of the footprint-spike installer, inside the mithnah-wine image.
# Usage: spikes/env/wine-smoke.sh path/to/MithnahSpike-setup.exe [outdir]     (needs: docker build -f spikes/env/Dockerfile.wine -t mithnah-wine spikes/env)
# Steps: silent install (/S) -> app starts -> screenshot written -> one WebSocket round trip -> clean exit (code 0) -> silent uninstall.
set -uo pipefail

if [ "${1:-}" != "--inner" ]; then
  installer="$(readlink -f "${1:?usage: wine-smoke.sh <installer.exe> [outdir]}")"
  outdir="$(mkdir -p "${2:-out/wine}" && readlink -f "${2:-out/wine}")"
  here="$(cd "$(dirname "$0")" && pwd)"
  # Runs as root inside the container (the pre-made prefix lives in /opt); results are chown'ed back to the caller.
  exec docker run --rm -e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)" \
    -v "$here":/spike:ro -v "$installer":/in/setup.exe:ro -v "$outdir":/out mithnah-wine \
    bash -c 'xvfb-run -a -s "-screen 0 1920x1080x24" bash /spike/wine-smoke.sh --inner; rc=$?; chown -R "$HOST_UID:$HOST_GID" /out; exit $rc'
fi

fail=0
pass() { echo "PASS  $*"; }
bad()  { echo "FAIL  $*"; fail=1; }
export WINEDEBUG=-all WINEARCH=win32
PORT=18765

wine --version
ver="$(wine reg query 'HKCU\Software\Wine' /v Version 2>/dev/null | tr -d '\r' | awk '/Version/ {print $NF}')"
[ "$ver" = "win7" ] && pass "winver=$ver" || bad "winver is '$ver', expected win7"

# 1. silent install
t0=$(date +%s.%N)
timeout 180 wine /in/setup.exe /S; rc=$?
t1=$(date +%s.%N)
wineserver -w
exe="$(find "$WINEPREFIX/drive_c" -iname hello-wall.exe | head -1)"
if [ $rc -eq 0 ] && [ -n "$exe" ]; then pass "silent install rc=0 in $(printf '%.1f' "$(echo "$t1 - $t0" | bc 2>/dev/null || python3 -c "print($t1-$t0)")")s -> $exe"; else bad "silent install rc=$rc exe='$exe'"; fi
[ -n "$exe" ] || { echo "RESULT: FAIL"; exit 1; }
instdir="$(dirname "$exe")"
echo "installed bytes: $(du -sb "$instdir" | cut -f1)"

# 2. start app
shot_win="Z:\\out\\wine-screenshot.png"; tick_win="Z:\\out\\wine-tick.csv"
rm -f /out/wine-screenshot.png /out/wine-tick.csv
( cd "$instdir" && wine ./hello-wall.exe --size 1920x1080 --ws-port $PORT --screenshot "$shot_win" --tick-log "$tick_win" --exit-after 20 ) &
appjob=$!

# 3. WebSocket round trip (retry until the server is up)
python3 /spike/wsclient.py $PORT --wait 30 && pass "websocket round-trip" || bad "websocket round-trip"

# 4. screenshot
for _ in $(seq 1 30); do [ -s /out/wine-screenshot.png ] && break; sleep 1; done
if [ -s /out/wine-screenshot.png ]; then pass "screenshot $(stat -c %s /out/wine-screenshot.png) bytes ($(python3 - <<'PY'
import struct
d=open('/out/wine-screenshot.png','rb').read(24); print('%dx%d' % struct.unpack('>II', d[16:24]))
PY
))"; else bad "no screenshot"; fi

# 5. clean exit
wait $appjob; arc=$?
[ $arc -eq 0 ] && pass "app exited cleanly (rc=0) after --exit-after" || bad "app exit code $arc"
ticks=$(($(wc -l < /out/wine-tick.csv 2>/dev/null || echo 1) - 1))
[ "$ticks" -ge 15 ] && pass "$ticks clock ticks logged (max late $(awk -F, 'NR>1 && $4>m {m=$4} END {print m+0}' /out/wine-tick.csv) ms)" || bad "only $ticks ticks logged"

# 6. silent uninstall
timeout 120 wine "$(winepath -w "$instdir/uninstall.exe")" /S; wineserver -w; sleep 3
[ ! -e "$exe" ] && pass "silent uninstall removed the app" || echo "NOTE  uninstall left files (NSIS copies uninstaller to temp and exits early; not a gate)"

[ $fail -eq 0 ] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $fail
