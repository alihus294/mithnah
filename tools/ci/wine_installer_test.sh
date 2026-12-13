#!/usr/bin/env bash
# Install / upgrade / uninstall of the real Mithnah installer under Wine (32-bit prefix, Windows 7 mode), inside the mithnah-wine image
# (spikes/env/Dockerfile.wine). The same script runs locally and in the `wine-installer` job of ci.yml.
#
#   tools/ci/wine_installer_test.sh --new Mithnah-setup.exe [--old previous-setup.exe] [--outdir out/wine-installer]
#     --new   the installer under test (CI artifact, or one built with tools/ci/build_installer.ps1 / makensis)
#     --expect-tree   assert that the installed app\ holds the launcher's tree manifest (.mithnah-tree) naming the installed version
#     --old   optional: an installer of a previous version; it is installed first, so the upgrade starts from a REAL older tree
#   Needs: docker build -f spikes/env/Dockerfile.wine -t mithnah-wine spikes/env
#
# What is asserted (every line prints PASS or FAIL; the exit code is 1 when anything failed):
#   1  [old installed] -> new installed over it: launcher.exe + app\mithnah.exe + platforms\qwindows.dll in place, stale files in app\ and the
#      leftovers of an interrupted update (app.old, app.new, app.failed, update\ with journal + staging) gone, Run value "Mithnah" = quoted launcher path (exactly one value),
#      uninstall key says the new version, install-info.ini written, Start Menu shortcut present, %APPDATA%\Mithnah\config.json untouched
#   2  second install over the same version (idempotent), stale files planted again and removed again
#   3  upgrade while the launcher and app are RUNNING: both are stopped, the install completes
#   3c a leftover that cannot be removed (app.old, app.failed, app.new, update): exit code 4 after ~5 s, app\ untouched (ruling 51); then it succeeds
#   4b a plain /S decides firewall= by looking at the rules, never by copying the ini (same answer whatever the earlier value was)
#   4  /S /FIREWALL: the install still succeeds and install-info.ini records an outcome (Wine has no real firewall: the outcome value is
#      reported, not judged; the rule itself is asserted on the Windows runner, see tools/ci/installer_lifecycle.ps1)
#   5  uninstall (silent): files, Run value, shortcut, uninstall key gone; %APPDATA%\Mithnah survives byte for byte
#   6  custom folders (/D=, with a space in the path): a non-empty folder that is not ours (a foreign file; the user's own app\ and update\) is REFUSED with
#      exit code 3 and nothing in it changes; an empty, a new and an earlier-install-of-ours folder are accepted (marker .mithnah-install written);
#      an upgrade there keeps the user's files; uninstall removes only ours (and the marker); an uninstall.exe copied into a foreign folder removes nothing
# Not provable under Wine: the UAC prompt and its decline (ShellExecute "runas"), the real Windows Firewall, the Arabic installer UI.
#   The two firewall rules (app\mithnah.exe and app.old\mithnah.exe, PHASE7-RULINGS-1 ruling 8) are therefore asserted elsewhere: the real rules on
#   the Windows runner (installer_lifecycle.ps1), the netsh command lines of the installer source on every platform (test/test_nsis_firewall.py).
#   Here, sections 4 and 5 only prove that the longer elevated command line (2 deletes + 2 adds; 2 deletes in the uninstaller) does not break
#   the install or the uninstall.
set -uo pipefail

if [ "${1:-}" != "--inner" ]; then
  new=""; old=""; outdir="out/wine-installer"; expect_tree=0; only_custom=0
  while [ $# -gt 0 ]; do
    case "$1" in
      --new) new="$(readlink -f "$2")"; shift 2;;
      --old) old="$(readlink -f "$2")"; shift 2;;
      --outdir) outdir="$2"; shift 2;;
      --expect-tree) expect_tree=1; shift;;
      --only-custom-folder) only_custom=1; shift;;
      *) echo "unknown argument $1" >&2; exit 2;;
    esac
  done
  [ -n "$new" ] && [ -f "$new" ] || { echo "usage: $0 --new <installer.exe> [--old <installer.exe>] [--outdir dir]" >&2; exit 2; }
  mkdir -p "$outdir"; outdir="$(readlink -f "$outdir")"
  mounts=(-v "$new":/in/new.exe:ro)
  [ -n "$old" ] && mounts+=(-v "$old":/in/old.exe:ro)
  here="$(cd "$(dirname "$0")" && pwd)"
  exec docker run --rm -e EXPECT_TREE="$expect_tree" -e ONLY_CUSTOM="$only_custom" -e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)" -v "$here":/ci:ro "${mounts[@]}" -v "$outdir":/out mithnah-wine \
    bash -c 'xvfb-run -a -s "-screen 0 1280x800x24" bash /ci/wine_installer_test.sh --inner; rc=$?; chown -R "$HOST_UID:$HOST_GID" /out; exit $rc'
fi

fail=0
pass() { echo "PASS  $*"; }
bad()  { echo "FAIL  $*"; fail=1; }
check() { local what="$1"; shift; if "$@"; then pass "$what"; else bad "$what"; fi; }
export WINEDEBUG=-all WINEARCH=win32
LOG=/out/wine-installer.log
: > "$LOG"

wine --version
wine reg add 'HKCU\Software\Wine' /v Version /t REG_SZ /d win7 /f >/dev/null 2>&1
LOCALAPPDATA_WIN="$(wine cmd /c 'echo %LOCALAPPDATA%' 2>/dev/null | tr -d '\r\n')"
APPDATA_WIN="$(wine cmd /c 'echo %APPDATA%' 2>/dev/null | tr -d '\r\n')"
LOCALAPPDATA="$(winepath -u "$LOCALAPPDATA_WIN")"
APPDATA="$(winepath -u "$APPDATA_WIN")"
INST="$LOCALAPPDATA/Programs/Mithnah"
INST_WIN="$LOCALAPPDATA_WIN\\Programs\\Mithnah"
DATA="$APPDATA/Mithnah"
RUNKEY='HKCU\Software\Microsoft\Windows\CurrentVersion\Run'
UNKEY='HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\Mithnah'
echo "LOCALAPPDATA=$LOCALAPPDATA_WIN  APPDATA=$APPDATA_WIN  install dir=$INST_WIN"

regval() { wine reg query "$1" /v "$2" 2>/dev/null | tr -d '\r' | awk -v n="$2" '$1==n {sub(/^[ \t]*[^ \t]+[ \t]+[^ \t]+[ \t]+/, ""); print; exit}'; }
regcount() { wine reg query "$1" 2>/dev/null | tr -d '\r' | grep -ciE "^[[:space:]]*$2[[:space:]]+REG_"; }
inifw() { tr -d '\r' < "$1/install-info.ini" 2>/dev/null | awk -F= '$1=="firewall" {print $2}'; }
inistr() { tr -d '\r' < "$1/install-info.ini" 2>/dev/null | awk -F= -v k="$2" '$1==k {print $2}'; }
run_installer() {  # run_installer <exe> <args...>   (the installer exe is copied next to the others so Wine runs it from a plain path)
  local exe="$1"; shift
  timeout 240 wine "$exe" "$@" >>"$LOG" 2>&1; local rc=$?
  return $rc
}
seed_user_data() {
  mkdir -p "$DATA"
  printf '{"sentinel":"keep-me","n":%s}\n' "$RANDOM" > "$DATA/config.json"
  sha256sum "$DATA/config.json" | cut -d' ' -f1 > /tmp/data.sha
}
data_intact() { [ -f "$DATA/config.json" ] && [ "$(sha256sum "$DATA/config.json" | cut -d' ' -f1)" = "$(cat /tmp/data.sha)" ]; }
plant_leftovers() {
  mkdir -p "$INST/app.old" "$INST/app.new" "$INST/app.failed" "$INST/update/staging"
  echo old > "$INST/app/stale-qt-plugin.dll"
  echo old > "$INST/app.old/x"; echo old > "$INST/app.new/x"; echo old > "$INST/app.failed/x"
  printf 'mithnah-journal 1\nphase swap\nversion 9.9.9\nprevious 0.0.1\nattempts 1\nreason -\n' > "$INST/update/journal.txt"; echo old > "$INST/update/staging/x"
}
assert_installed() {  # assert_installed <label> <expected version>
  local l="$1" v="$2"
  check "$l: launcher.exe at the root"            test -f "$INST/launcher.exe"
  check "$l: app/mithnah.exe"                      test -f "$INST/app/mithnah.exe"
  check "$l: app/platforms/qwindows.dll"           test -f "$INST/app/platforms/qwindows.dll"
  check "$l: uninstall.exe"                        test -f "$INST/uninstall.exe"
  check "$l: install marker .mithnah-install"      test -f "$INST/.mithnah-install"
  if [ "${EXPECT_TREE:-0}" = 1 ]; then   # the real staged tree (a stand-in tree has no content)
    check "$l: content next to the exe (pack, data, time zones) and the licence notices are installed" bash -c "[ -s '$INST/app/content/content.pack' ] && [ -s '$INST/app/content/data/regions.json' ] && [ -s '$INST/app/content/data/cities.json' ] && [ -s '$INST/app/content/tz/manifest.json' ] && [ -s '$INST/app/content/tz/Asia/Baghdad' ] && [ -s '$INST/app/licenses/Qt-LGPL-3.0.txt' ] && [ -s '$INST/app/licenses/Source-offer.txt' ] && [ -s '$INST/app/licenses/NOTICES.txt' ]"
  fi
  check "$l: stale file in app/ removed (no overlay)" test ! -e "$INST/app/stale-qt-plugin.dll"
  if [ "${EXPECT_TREE:-0}" = 1 ]; then
    check "$l: app/.mithnah-tree names version $v" bash -c "tr -d '\r' < '$INST/app/.mithnah-tree' | sed -n 1,2p | tr '\n' ' ' | grep -qx 'mithnah-tree 1 version $v '"
    check "$l: every file of app/ is listed in the tree manifest and matches (sha512, size)" python3 - "$INST/app" <<'PY'
import hashlib, os, sys
root = sys.argv[1]
lines = open(os.path.join(root, '.mithnah-tree'), newline='').read().replace('\r', '').split('\n')
want = {}
for l in lines[2:]:
    if not l: continue
    _, sha, size, path = l.split(' ', 3)
    want[path] = (sha, int(size))
have = {}
for d, _, fs in os.walk(root):
    for f in fs:
        rel = os.path.relpath(os.path.join(d, f), root).replace(os.sep, '/')
        if rel != '.mithnah-tree': have[rel] = os.path.join(d, f)
bad = [p for p in set(want) | set(have) if p not in want or p not in have
       or hashlib.sha512(open(have[p], 'rb').read()).hexdigest() != want[p][0] or os.path.getsize(have[p]) != want[p][1]]
print('mismatches:', bad)
sys.exit(1 if bad else 0)
PY
  fi
  check "$l: app.old / app.new / app.failed / update (stale journal, staging) removed" bash -c "! [ -e '$INST/app.old' ] && ! [ -e '$INST/app.new' ] && ! [ -e '$INST/app.failed' ] && ! [ -e '$INST/update' ]"
  local run; run="$(regval "$RUNKEY" Mithnah)"
  check "$l: Run value is the quoted launcher path (got: $run)" test "$run" = "\"$INST_WIN\\launcher.exe\""
  check "$l: exactly one Run value named Mithnah"  test "$(regcount "$RUNKEY" Mithnah)" = 1
  check "$l: uninstall key DisplayVersion=$v"      test "$(regval "$UNKEY" DisplayVersion)" = "$v"
  check "$l: uninstall key InstallLocation"        test "$(regval "$UNKEY" InstallLocation)" = "$INST_WIN"
  check "$l: install-info.ini has the version"     test "$(inistr "$INST" version)" = "$v"
  check "$l: Start Menu shortcut"                  test -n "$(find "$WINEPREFIX/drive_c" -iname Mithnah.lnk | head -1)"
  check "$l: user data untouched"                  data_intact
}

# version of the installer under test, read from its own version resource (the installer is the only source of truth we have here)
NEWVER="$(python3 - <<'PY'
import re
d = open('/in/new.exe','rb').read()
# NSIS stores VIAddVersionKey strings UTF-16LE in the version resource: "ProductVersion" followed by the value
m = re.search('P\0r\0o\0d\0u\0c\0t\0V\0e\0r\0s\0i\0o\0n\0\0\0((?:[0-9.]\0)+)'.encode('latin-1'), d)
print(m.group(1).decode('utf-16le') if m else '')
PY
)"
[ -n "$NEWVER" ] && pass "installer under test reports ProductVersion $NEWVER" || { bad "cannot read ProductVersion from the installer"; NEWVER="?"; }

# ---- 6. custom folders (/D=): refused when somebody else's, accepted when empty / new / ours (defined here, called last; --only-custom-folder calls it alone) -----
section_custom_folders() {
  # /D= must be the LAST argument and must NOT be quoted, even with a space in it: Wine would quote an argv word that holds a space, so the
  # command line is handed over verbatim through cmd (start /wait makes cmd wait for the installer and hands its exit code on).
  custom_install() {  # custom_install <windows path> [extra args before /D=]
    local dir="$1"; shift
    timeout 240 wine cmd /c "start /wait Z:\\in\\new.exe /S $* /D=$dir" >>"$LOG" 2>&1
  }
  custom_uninstall() {  # custom_uninstall <unix folder holding uninstall.exe>
    timeout 120 wine "$1/uninstall.exe" /S >>"$LOG" 2>&1
    for _ in $(seq 1 30); do [ -e "$1/uninstall.exe" ] || break; sleep 1; done
  }
  CUSTOM_WIN='C:\Test Folder\Mithnah'
  CUSTOM="$(winepath -u "$CUSTOM_WIN")"
  rm -rf "$CUSTOM"
  run_before="$(regval "$RUNKEY" Mithnah)"

  # 6z. ruling 163: a folder with a percent sign (cmd.exe would expand %NAME% in the firewall lines) is refused with exit code 5 before anything is touched.
  # Not through custom_install (cmd would expand the sign itself): wine hands the argument over as it is.
  PCT_WIN='C:\Test%Folder%Mithnah'
  PCT="$(winepath -u 'C:\')/Test%Folder%Mithnah"
  rm -rf "$PCT"
  timeout 120 wine /in/new.exe /S "/D=$PCT_WIN" >>"$LOG" 2>&1; rc=$?
  check "custom folder with a percent sign: installer refuses (rc=$rc, want 5)" test $rc -eq 5
  check "custom folder with a percent sign: nothing was created" test ! -e "$PCT"

  # 6a. a non-empty folder that is not ours (a foreign file): refused, nothing changed
  mkdir -p "$CUSTOM"; echo mine > "$CUSTOM/not-ours.txt"
  custom_install "$CUSTOM_WIN"; rc=$?
  check "custom folder with a foreign file: installer refuses (rc=$rc, want 3)" test $rc -eq 3
  check "custom folder refused: nothing installed (no launcher.exe, app, uninstall.exe, marker)" bash -c "[ ! -e '$CUSTOM/launcher.exe' ] && [ ! -e '$CUSTOM/app' ] && [ ! -e '$CUSTOM/uninstall.exe' ] && [ ! -e '$CUSTOM/.mithnah-install' ] && [ ! -e '$CUSTOM/install-info.ini' ]"
  check "custom folder refused: the foreign file is untouched" test "$(cat "$CUSTOM/not-ours.txt")" = mine
  check "custom folder refused: Run value not changed" test "$(regval "$RUNKEY" Mithnah)" = "$run_before"
  check "custom folder refused: no uninstall key written for it" bash -c "[ \"\$(wine reg query '$UNKEY' /v InstallLocation 2>/dev/null | tr -d '\r' | grep -c 'Test Folder')\" = 0 ]"

  # 6b. the user's own folder called app\ (the installer removes app\ on an upgrade): refused, and the user's file in it survives
  rm -rf "$CUSTOM"; mkdir -p "$CUSTOM/app" "$CUSTOM/update"; echo precious > "$CUSTOM/app/thesis.docx"; echo precious > "$CUSTOM/update/notes.txt"
  custom_install "$CUSTOM_WIN"; rc=$?
  check "custom folder holding the user's own app\\ and update\\: refused (rc=$rc, want 3)" test $rc -eq 3
  check "custom folder refused: app\\thesis.docx and update\\notes.txt survive" bash -c "[ \"\$(cat '$CUSTOM/app/thesis.docx')\" = precious ] && [ \"\$(cat '$CUSTOM/update/notes.txt')\" = precious ]"

  # 6c. an existing EMPTY folder: installed; the marker is written
  rm -rf "$CUSTOM"; mkdir -p "$CUSTOM"
  custom_install "$CUSTOM_WIN"; rc=$?
  check "empty custom folder: install rc=0 (rc=$rc)" test $rc -eq 0
  check "empty custom folder: launcher.exe and app/mithnah.exe there" bash -c "[ -f '$CUSTOM/launcher.exe' ] && [ -f '$CUSTOM/app/mithnah.exe' ]"
  check "empty custom folder: marker .mithnah-install written (names the version)" bash -c "tr -d '\r' < '$CUSTOM/.mithnah-install' | grep -qx 'mithnah-install 1' && tr -d '\r' < '$CUSTOM/.mithnah-install' | grep -qx 'version $NEWVER'"
  check "empty custom folder: Run value points into it" test "$(regval "$RUNKEY" Mithnah)" = "\"$CUSTOM_WIN\\launcher.exe\""

  # 6d. our folder again (marker) with the user's files added: upgrade works, the user's files stay
  echo mine > "$CUSTOM/not-ours.txt"; mkdir -p "$CUSTOM/Documents"; echo precious > "$CUSTOM/Documents/a.txt"
  echo old > "$CUSTOM/app/stale-qt-plugin.dll"
  custom_install "$CUSTOM_WIN"; rc=$?
  check "our custom folder with a foreign file: upgrade rc=0 (rc=$rc)" test $rc -eq 0
  check "our custom folder: stale file in app/ removed, foreign files untouched" bash -c "[ ! -e '$CUSTOM/app/stale-qt-plugin.dll' ] && [ \"\$(cat '$CUSTOM/not-ours.txt')\" = mine ] && [ \"\$(cat '$CUSTOM/Documents/a.txt')\" = precious ]"

  # 6e. an install of ours from before the marker existed (launcher.exe + app\mithnah.exe + uninstall.exe, no marker): accepted
  rm -f "$CUSTOM/.mithnah-install"
  wine reg delete "$UNKEY" /f >/dev/null 2>&1   # so the registry rule cannot be what accepts the folder: only the shape of the tree does
  custom_install "$CUSTOM_WIN"; rc=$?
  check "earlier install of ours without a marker: accepted (rc=$rc)" test $rc -eq 0
  check "earlier install of ours: the marker is written now" test -f "$CUSTOM/.mithnah-install"

  # 6f. uninstall: our files and the marker go, the user's files stay
  custom_uninstall "$CUSTOM"
  check "custom folder uninstall: launcher.exe, app\\, uninstall.exe and the marker removed" bash -c "[ ! -e '$CUSTOM/launcher.exe' ] && [ ! -e '$CUSTOM/app' ] && [ ! -e '$CUSTOM/uninstall.exe' ] && [ ! -e '$CUSTOM/.mithnah-install' ]"
  check "custom folder uninstall: the foreign files are still there" bash -c "[ \"\$(cat '$CUSTOM/not-ours.txt')\" = mine ] && [ \"\$(cat '$CUSTOM/Documents/a.txt')\" = precious ]"
  check "custom folder uninstall: user data still intact" data_intact

  # 6g. a folder that does not exist yet: created and installed; an empty folder is removed again by the uninstall
  rm -rf "$CUSTOM"
  custom_install "$CUSTOM_WIN"; rc=$?
  check "new custom folder: install rc=0 (rc=$rc)" test $rc -eq 0
  custom_uninstall "$CUSTOM"
  check "new custom folder: uninstall leaves nothing behind" test ! -e "$CUSTOM"

  # 6h. an uninstall.exe copied into somebody else's folder removes nothing there
  FOREIGN_WIN='C:\Somebody Else'
  FOREIGN="$(winepath -u "$FOREIGN_WIN")"
  rm -rf "$FOREIGN"; mkdir -p "$FOREIGN/app"; echo precious > "$FOREIGN/app/keep.txt"; echo precious > "$FOREIGN/readme.txt"
  rm -rf "$CUSTOM"; custom_install "$CUSTOM_WIN"; cp "$CUSTOM/uninstall.exe" "$FOREIGN/uninstall.exe"
  custom_uninstall "$CUSTOM"; sleep 1
  timeout 120 wine "$FOREIGN/uninstall.exe" /S >>"$LOG" 2>&1
  for _ in $(seq 1 15); do [ -e "$FOREIGN/uninstall.exe" ] || break; sleep 1; done
  check "uninstall.exe in a foreign folder: the foreign app\\keep.txt and readme.txt survive" bash -c "[ \"\$(cat '$FOREIGN/app/keep.txt')\" = precious ] && [ \"\$(cat '$FOREIGN/readme.txt')\" = precious ]"
  rm -rf "$FOREIGN" "$CUSTOM"
}

if [ "${ONLY_CUSTOM:-0}" = 1 ]; then
  echo "NOTE  --only-custom-folder: only section 6 (the /D= rules) runs"
  seed_user_data
  section_custom_folders
  echo
  if [ $fail -eq 0 ]; then echo "RESULT: PASS (wine installer, custom folder rules)"; else echo "RESULT: FAIL (installer log: $LOG)"; fi
  exit $fail
fi

# ---- 1. [old ->] new --------------------------------------------------------------------------------------------------------------
seed_user_data
if [ -f /in/old.exe ]; then
  run_installer /in/old.exe /S; rc=$?
  check "old installer: silent install rc=0 (rc=$rc)" test $rc -eq 0
  check "old installer: app/mithnah.exe present" test -f "$INST/app/mithnah.exe"
  plant_leftovers
else
  echo "NOTE  no --old installer given: the upgrade starts from a first install of the new one"
  run_installer /in/new.exe /S; rc=$?
  check "first install rc=0 (rc=$rc)" test $rc -eq 0
  plant_leftovers
fi
wine reg add "$RUNKEY" /v 'com.squirrel.Mithnah.Mithnah' /t REG_SZ /d 'C:\old\electron.exe' /f >/dev/null 2>&1   # an old Squirrel value
t0=$(date +%s.%N)
run_installer /in/new.exe /S; rc=$?
t1=$(date +%s.%N)
check "new installer over the old install: rc=0 (rc=$rc, $(python3 -c "print('%.1f' % ($t1-$t0))") s)" test $rc -eq 0
assert_installed "upgrade" "$NEWVER"
check "upgrade: install-info.ini firewall is ok or skipped (silent without /FIREWALL; decided by looking at the rules)" bash -c "case '$(inifw "$INST")' in ok|skipped) true;; *) false;; esac"
check "upgrade: old Squirrel Run value removed"  test "$(regcount "$RUNKEY" 'com\.squirrel\.Mithnah\.Mithnah')" = 0

# ---- 2. same version again ----------------------------------------------------------------------------------------------------------
plant_leftovers
run_installer /in/new.exe /S; rc=$?
check "same version over itself: rc=0 (rc=$rc)" test $rc -eq 0
assert_installed "reinstall" "$NEWVER"

# ---- 3. upgrade while launcher + app run ---------------------------------------------------------------------------------------------
# The app runs in a throwaway data folder, NOT in %APPDATA%\Mithnah: since 7-INT commit 2 the real app finds the sentinel config.json (not a settings file)
# unreadable, replaces it with defaults and keeps the original as config.json.corrupt-1 (plus session.json and logs/). That is the APP writing, not the
# installer; the promise (install, upgrade, uninstall leave %APPDATA%\Mithnah alone) is tested with the app away from it.
APPRUN=/tmp/mithnah-lifecycle-appdata; rm -rf "$APPRUN"; mkdir -p "$APPRUN"
APPRUN_WIN="$(winepath -w "$APPRUN")"
( cd "$INST" && wine ./launcher.exe --size 800x600 "--launcher-data-dir=$APPRUN_WIN" >>"$LOG" 2>&1 ) &
sleep 1
running=0
for _ in $(seq 1 40); do
  if ps -eo args | grep -v grep | grep -qi 'mithnah\.exe'; then running=1; break; fi
  sleep 1
done
check "launcher started the app under Wine (precondition of the running-upgrade test)" test $running -eq 1
plant_leftovers
run_installer /in/new.exe /S; rc=$?
check "upgrade with the app running: rc=0 (rc=$rc)" test $rc -eq 0
sleep 1; left="$(ps -eo args | grep -v grep | grep -ciE 'mithnah\.exe|launcher\.exe')"
check "upgrade with the app running: launcher and app were stopped (processes left: $left)" test "$left" = 0
echo "INFO  the app's own throwaway data folder holds: $(ls "$APPRUN" 2>/dev/null | tr '\n' ' ')"
rm -rf "$APPRUN"
assert_installed "upgrade-while-running" "$NEWVER"

# ---- 3d. ruling 163: with no launcher to ask, the installer ends OUR app by its path; a program of the same name elsewhere is left alone -------------------
DECOY=/tmp/mithnah-decoy; rm -rf "$DECOY"; mkdir -p "$DECOY"; cp -a "$INST/app" "$DECOY/app"
DDATA=/tmp/mithnah-decoy-data; IDATA=/tmp/mithnah-inst-data; rm -rf "$DDATA" "$IDATA"; mkdir -p "$DDATA" "$IDATA"
( cd "$DECOY/app" && wine ./mithnah.exe --size 800x600 "--data-dir=$(winepath -w "$DDATA")" >>"$LOG" 2>&1 ) &
( cd "$INST/app" && wine ./mithnah.exe --size 800x600 "--data-dir=$(winepath -w "$IDATA")" >>"$LOG" 2>&1 ) &
sleep 1
two=0
for _ in $(seq 1 40); do
  if [ "$(ps -eo args | grep -v grep | grep -ciE 'mithnah\.exe')" -ge 2 ]; then two=1; break; fi
  sleep 1
done
check "two programs called mithnah.exe run, ours and a copy elsewhere (precondition of the by-path test)" test $two -eq 1
run_installer /in/new.exe /S; rc=$?
check "upgrade with a bare app and a same-named program elsewhere: rc=0 (rc=$rc)" test $rc -eq 0
sleep 1
ours_left="$(ps -eo args | grep -v grep | grep -i 'mithnah\.exe' | grep -vc 'mithnah-decoy')"
decoy_left="$(ps -eo args | grep -v grep | grep -i 'mithnah\.exe' | grep -c 'mithnah-decoy')"
check "ours was ended by its path (processes of this install left: $ours_left)" test "$ours_left" = 0
check "the same-named program in another folder was NOT ended (left: $decoy_left)" test "$decoy_left" -ge 1
pkill -f mithnah-decoy 2>/dev/null; wineserver -k 2>/dev/null; rm -rf "$DECOY" "$DDATA" "$IDATA"
assert_installed "upgrade-by-path" "$NEWVER"

# ---- 3c. ruling 51: a leftover that cannot be deleted stops the install (exit code 4), app\ untouched ---------------------------------------------------
# Wine cannot be made to refuse NSIS's delete of a file another process holds open (tried: a cmd redirect, ping and NSIS file holders: RMDir /r removed the
# file anyway), so the leftover is made undeletable another way that RMDir /r also cannot get rid of: a plain FILE where the folder should be (RMDir only
# removes folders). The retry/stop/exit-code/"app\ untouched" logic is the same either way; the real "file held open in each folder" cases run on the
# Windows runner (installer_lifecycle.ps1, step 3c).
for name in app.old app.failed app.new update; do
  plant_leftovers; rm -rf "$INST/$name"; echo blocker > "$INST/$name"
  t0=$(date +%s.%N); run_installer /in/new.exe /S; rc=$?; t1=$(date +%s.%N)
  secs="$(python3 -c "print('%.1f' % ($t1-$t0))")"
  check "unremovable $name: installer stops with exit code 4 (rc=$rc, $secs s)" test $rc -eq 4
  check "unremovable $name: it retried for about 5 s first ($secs s, want 4.5 to 40)" python3 -c "import sys; sys.exit(0 if 4.5 <= $secs <= 40 else 1)"
  check "unremovable $name: app/ untouched (mithnah.exe and the stale file still there), launcher.exe and uninstall.exe too" bash -c "[ -f '$INST/app/mithnah.exe' ] && [ -f '$INST/app/stale-qt-plugin.dll' ] && [ -f '$INST/launcher.exe' ] && [ -f '$INST/uninstall.exe' ]"
  check "unremovable $name: nothing was installed over it (the blocker is still there)" test "$(cat "$INST/$name" 2>/dev/null)" = blocker
  rm -f "$INST/$name"
done
run_installer /in/new.exe /S; rc=$?
check "after the blockers are gone: install succeeds (rc=$rc)" test $rc -eq 0
assert_installed "after-blockers" "$NEWVER"

# ---- 4. /FIREWALL ------------------------------------------------------------------------------------------------------------------
run_installer /in/new.exe /S /FIREWALL; rc=$?
check "/S /FIREWALL: install still succeeds (rc=$rc)" test $rc -eq 0
fw="$(inifw "$INST")"
check "/S /FIREWALL: outcome recorded in install-info.ini (value: '$fw')" bash -c "case '$fw' in ok|declined|unconfirmed) true;; *) false;; esac"
echo "INFO  firewall outcome under Wine: $fw (Wine has no Windows Firewall; this is a report, not a gate)"
assert_installed "after-firewall" "$NEWVER"

# ---- 4b. a plain upgrade says what the rules are NOW; it does not copy the earlier value of install-info.ini ---------------------------------
# Wine has no Windows Firewall (its netsh/find/findstr are stubs), so what the check finds is not the point: the value must be ok or skipped, a check must have
# run (firewall_show_exit written), and the answer must be the SAME whatever the ini said before. The real rules (present: ok, removed by hand: skipped,
# even with an old "ok" in the ini) are asserted on the Windows runner (installer_lifecycle.ps1 3b/3b2).
printf '[install]\r\nversion=0.0.1\r\nfirewall=ok\r\n' > "$INST/install-info.ini"
run_installer /in/new.exe /S; rc=$?
check "plain /S over an install whose ini says ok: rc=0 (rc=$rc)" test $rc -eq 0
fw_a="$(inifw "$INST")"
check "plain /S over firewall=ok: the value is ok or skipped (got '$fw_a')" bash -c "case '$fw_a' in ok|skipped) true;; *) false;; esac"
check "plain /S over firewall=ok: the rules were looked at (firewall_show_exit written)" bash -c "tr -d '\r' < '$INST/install-info.ini' | grep -q '^firewall_show_exit=[0-9-]'"
printf '[install]\r\nversion=0.0.1\r\nfirewall=unconfirmed\r\n' > "$INST/install-info.ini"
run_installer /in/new.exe /S; rc=$?
check "plain /S over firewall=unconfirmed: the same answer as over ok (got '$(inifw "$INST")', was '$fw_a')" test "$(inifw "$INST")" = "$fw_a"
printf '[install]\r\nversion=0.0.1\r\nfirewall=declined\r\n' > "$INST/install-info.ini"
run_installer /in/new.exe /S; rc=$?
check "plain /S over firewall=declined: the same answer too (got '$(inifw "$INST")', was '$fw_a')" test "$(inifw "$INST")" = "$fw_a"
run_installer /in/new.exe /S /FIREWALL; rc=$?   # leave the state as the next sections expect it

# ---- 5. uninstall -------------------------------------------------------------------------------------------------------------------
# NSIS copies the uninstaller to %TEMP% and relaunches it, so the original returns at once: wait for the folder to disappear.
timeout 120 wine "$INST/uninstall.exe" /S >>"$LOG" 2>&1; rc=$?
for _ in $(seq 1 60); do [ -e "$INST" ] || break; sleep 1; done
check "uninstall: launched (rc=$rc)" test $rc -eq 0
check "uninstall: install folder gone"           test ! -e "$INST"
check "uninstall: Run value gone"                test "$(regcount "$RUNKEY" Mithnah)" = 0
check "uninstall: uninstall key gone"            bash -c "! wine reg query '$UNKEY' >/dev/null 2>&1"
check "uninstall: Start Menu shortcut gone"      test -z "$(find "$WINEPREFIX/drive_c" -iname Mithnah.lnk | head -1)"
check "uninstall: %APPDATA%\\Mithnah survives byte for byte" data_intact

section_custom_folders

echo
if [ $fail -eq 0 ]; then echo "RESULT: PASS (wine installer lifecycle)"; else echo "RESULT: FAIL (see FAIL lines above; installer log: $LOG)"; fi
exit $fail
