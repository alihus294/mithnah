#!/usr/bin/env bash
# Ruling 160: the REAL installer, the REAL installed pair (launcher.exe + the real app\ tree) under Wine in Windows 7 mode for 10 minutes: the only run-time evidence
# for Windows 7 we have. mithnah-wine style: the same image and prefix as tools/ci/wine_installer_test.sh (docker build -f spikes/env/Dockerfile.wine -t mithnah-wine spikes/env).
#
#   tools/ci/wine_ten_minutes.sh --installer Mithnah-setup.exe --tools <folder with launcher_fake_app.exe and launcher_stop_helper.exe> [--minutes 10] [--outdir out/wine-ten]
#
# It installs silently (winver=win7), then runs the acceptance stage `ten-minutes` (tests/acceptance/acceptance.py --wine) on the installed tree: the launcher
# starts the real app, which stays up for the whole time with 0 kills, 0 restarts (launcher.log), a clean stop request at the end (launcher exit 0) and the app's own
# tick log (first paint reached, clean quit). The phone row is not driven here (nobody can click the pairing screen open under Wine); the Windows job runs it.
# Afterwards, whatever the stage said, one picture of the splash (row 62): splash-WINE-not-windows7.png. A picture under WINE in Windows 7 mode, which says
# nothing about the taskbar, the compositor or the foreground of a real Windows 7. A missing or wrong picture is said (a ::warning) and never changes the result.
# The timing of the whole run is printed (install, the ten minutes, the stop) so the owner can see it fits the runner's hour.
set -uo pipefail
if [ "${1:-}" != "--inner" ]; then
  inst=""; tools=""; minutes=10; outdir="out/wine-ten"
  while [ $# -gt 0 ]; do
    case "$1" in
      --installer) inst="$(readlink -f "$2")"; shift 2;;
      --tools) tools="$(readlink -f "$2")"; shift 2;;
      --minutes) minutes="$2"; shift 2;;
      --outdir) outdir="$2"; shift 2;;
      *) echo "unknown argument $1" >&2; exit 2;;
    esac
  done
  [ -f "$inst" ] && [ -d "$tools" ] || { echo "usage: $0 --installer <setup.exe> --tools <dir> [--minutes N] [--outdir dir]" >&2; exit 2; }
  mkdir -p "$outdir"; outdir="$(readlink -f "$outdir")"
  repo="$(cd "$(dirname "$0")/../.." && pwd)"
  exec docker run --rm -e MINUTES="$minutes" -e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)" -v "$repo":/repo:ro -v "$inst":/in/setup.exe:ro -v "$tools":/in/tools:ro -v "$outdir":/out mithnah-wine \
    bash -c 'mkdir -p /tmp/fb; xvfb-run -a -s "-screen 0 1280x800x24 -fbdir /tmp/fb" bash /repo/tools/ci/wine_ten_minutes.sh --inner; rc=$?; chown -R "$HOST_UID:$HOST_GID" /out; exit $rc'
fi

export WINEDEBUG=-all WINEARCH=win32 PYTHONDONTWRITEBYTECODE=1
t_start=$(date +%s)
wine --version
wine reg add 'HKCU\Software\Wine' /v Version /t REG_SZ /d win7 /f >/dev/null 2>&1
echo "Wine Windows version: $(wine reg query 'HKCU\Software\Wine' /v Version 2>/dev/null | tr -d '\r' | grep -i Version)"
LOCALAPPDATA_WIN="$(wine cmd /c 'echo %LOCALAPPDATA%' 2>/dev/null | tr -d '\r\n')"
INST="$(winepath -u "$LOCALAPPDATA_WIN")/Programs/Mithnah"
timeout 300 wine cmd /c "start /wait Z:\\in\\setup.exe /S" >/out/install.log 2>&1
t_inst=$(date +%s)
for f in launcher.exe app/mithnah.exe; do
  [ -f "$INST/$f" ] || { echo "FAIL  the installer did not put $f into $INST"; exit 1; }
done
echo "PASS  installed under Wine (win7): $(ls "$INST/app" | wc -l) entries in app\\, install took $((t_inst - t_start)) s"
rc=0
python3 -I /repo/tests/acceptance/acceptance.py --wine --install-dir "$INST" --app-dir "$INST/app" \
  --fake-app /in/tools/launcher_fake_app.exe --stopper /in/tools/launcher_stop_helper.exe \
  --work /tmp/acc --out /out/acc --only ten-minutes --minutes "${MINUTES:-10}" --skip-phone || rc=$?
t_end=$(date +%s)
cp "$INST/update/launcher.log" /out/launcher.log 2>/dev/null || true
echo "TIMING  install $((t_inst - t_start)) s, ten-minutes stage $((t_end - t_inst)) s, total $((t_end - t_start)) s (runner hour = 3600 s)"

# The picture: the installed launcher over the fake app that crashes at every start, so the splash stays up. Taken in its fourth wait (10 s, the second text).
wine_splash_picture() {
  local sp=/tmp/splash-wine pid=
  mkdir -p "$sp/app" "$sp/update" "$sp/data"
  cp "$INST/launcher.exe" "$sp/launcher.exe" && cp /in/tools/launcher_fake_app.exe "$sp/app/mithnah.exe" || return 1
  printf 'version=1.0.0\nmode=crash\n' >"$sp/app/fakeapp.ini"
  wine "$sp/launcher.exe" "--launcher-data-dir=$(winepath -w "$sp/data")" >/dev/null 2>&1 &
  pid=$!
  for _ in $(seq 120); do
    grep -q 'failures=4' "$sp/update/launcher.log" 2>/dev/null && break
    kill -0 "$pid" 2>/dev/null || break
    sleep 0.5
  done
  if grep -q 'failures=4' "$sp/update/launcher.log" 2>/dev/null; then
    sleep 2
    python3 -I /repo/tests/acceptance/wine_splash.py /tmp/fb/Xvfb_screen0 /out/splash-WINE-not-windows7.png
  else
    echo "WINE: the launcher never reached its fourth wait: $(tail -n 3 "$sp/update/launcher.log" 2>/dev/null | tr '\r\n' '  ')"
    false
  fi
  local shown=$?
  kill "$pid" 2>/dev/null
  return "$shown"
}
wine_splash_picture || echo "::warning title=wine splash picture::no picture of the splash under WINE in this run (row 62 stays as it is)"
wineserver -k 2>/dev/null || true
exit $rc
