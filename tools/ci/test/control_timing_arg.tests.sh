#!/bin/sh
# Host self-test of timing_arg() in tools/ci/control/splash_control.c (the parser of the control program's --launcher-splash-timing=<file> flag).
# The function is cut out of the Windows source and compiled with the host gcc against wchar_t; the command lines are exactly the shapes
# coldstart-win.ps1 (Invoke-SplashLaunch) builds: the WHOLE argument quoted, a path with a space, and the hand-typed variants.
#   sh tools/ci/test/control_timing_arg.tests.sh
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
src="$here/../control/splash_control.c"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
fn="$(awk '/^static BOOL timing_arg/ {on=1} /^int WINAPI wWinMain/ {on=0} on' "$src")"
[ -n "$fn" ] || { echo "timing_arg not found in $src" >&2; exit 1; }
{
  printf '%s\n' '#include <wchar.h>' '#include <stdio.h>' '#include <stddef.h>' 'typedef wchar_t WCHAR; typedef int BOOL; enum { FALSE = 0, TRUE = 1 };'
  printf '%s\n' "$fn"
  cat <<'C'
static int t(const wchar_t* cmd, const wchar_t* want) {
  wchar_t out[260];
  BOOL r = timing_arg(cmd, out, 260);
  int ok = want ? (r && wcscmp(out, want) == 0) : !r;
  printf("%s  %ls\n", ok ? "PASS" : "FAIL", cmd);
  return ok ? 0 : 1;
}
int main(void) {
  int f = 0;
  f += t(L"\"C:\\x\\c.exe\" --launcher-splash-only \"--launcher-splash-timing=C:\\Temp\\a b\\run.txt\"", L"C:\\Temp\\a b\\run.txt");
  f += t(L"c.exe --launcher-splash-only --launcher-splash-timing=C:\\t\\run.txt", L"C:\\t\\run.txt");
  f += t(L"c.exe --launcher-splash-timing=C:\\t\\run.txt --launcher-splash-only", L"C:\\t\\run.txt");
  f += t(L"c.exe --launcher-splash-timing=\"C:\\a b\\r.txt\" x", L"C:\\a b\\r.txt");
  f += t(L"c.exe --launcher-splash-only", 0);
  f += t(L"c.exe --launcher-splash-timing=", 0);
  return f;
}
C
} > "$work/h.c"
gcc -Wall -Wextra -Werror -o "$work/h" "$work/h.c"
"$work/h"
echo "control timing_arg self-test: all passed"
