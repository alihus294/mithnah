#!/usr/bin/env bash
# Builds launcher.exe, the fake app and the stop helper with the Ubuntu i686 MinGW-w64 cross compiler and runs run_scenarios.py under
# Wine (32-bit prefix, winver win7), inside the mithnah-launcher-wine image (Dockerfile in this folder). Not the shipping toolchain:
# the Windows CI runner builds with the official MinGW 8.1 and runs the same scenarios through ctest (launcher_integration).
#   tests/integration/launcher/run_wine.sh [outdir]
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
repo="$(cd "$here/../../.." && pwd)"
out="$(mkdir -p "${1:-$repo/out/launcher-wine}" && cd "${1:-$repo/out/launcher-wine}" && pwd)"
exec docker run --rm -e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)" -v "$repo":/src:ro -v "$out":/out mithnah-launcher-wine bash -c '
set -e
CXX="i686-w64-mingw32-g++ -std=c++17 -O2 -Wall -Wextra -Werror -ffp-contract=off -msse2 -mfpmath=sse -march=i686 -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 -DUNICODE -D_UNICODE -I/src -static -static-libgcc -static-libstdc++"
cd /out
$CXX -municode -mwindows -o launcher.exe /src/launcher/main.cpp /src/launcher/win/*.cpp /src/launcher/core/*.cpp
$CXX -municode -mwindows -o fake_app.exe /src/tests/integration/launcher/fake_app.cpp
$CXX -o stop_launcher.exe /src/tests/integration/launcher/stop_launcher.cpp
i686-w64-mingw32-objdump -p launcher.exe | grep "DLL Name" | sort -u > launcher-imports.txt
echo "launcher.exe imports:"; cat launcher-imports.txt
# PHASE7-RULINGS-1 ruling 3: nothing else may be loaded before the first paint (msvcrt: the C runtime that MinGW starts every exe with)
if grep -viE "DLL Name: (kernel32|user32|gdi32|advapi32|msvcrt)\.dll" launcher-imports.txt; then echo "FAIL  unexpected import"; exit 1; fi
ls -l launcher.exe fake_app.exe
rc=0
xvfb-run -a -s "-screen 0 1280x800x24" python3 -I /src/tests/integration/launcher/run_scenarios.py --wine --launcher launcher.exe --fake-app fake_app.exe --stopper stop_launcher.exe --work /tmp/it || rc=$?
wineserver -k || true
chown -R "$HOST_UID:$HOST_GID" /out
exit $rc'
