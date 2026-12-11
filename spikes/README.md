# Phase 0 spikes (throwaway)

Everything here is disposable evidence for the Phase 0 gate (`docs/rebuild/PHASE0-ORDERS.md`). No sudo is needed anywhere:
toolchains come from docker images or from CI.

## Docker images

| Tag | Dockerfile | Contents |
|---|---|---|
| `mithnah-qt` | `spikes/env/Dockerfile` | Ubuntu 22.04, official Qt **5.15.2 gcc_64** (aqtinstall 3.3.0 from download.qt.io, includes QtWebSockets), CMake 3.22, Ninja, g++ 11, `pefile`. `QT_QPA_PLATFORM=offscreen`, `CMAKE_PREFIX_PATH` preset. |
| `mithnah-wine` | `spikes/env/Dockerfile.wine` | Ubuntu 22.04, Wine 6.0 with a pre-made 32-bit prefix set to **winver=win7**, Xvfb, python3, NSIS 3.08 (syntax checks). |

```bash
docker build -t mithnah-qt spikes/env
docker build -f spikes/env/Dockerfile.wine -t mithnah-wine spikes/env
```

Other spikes build with the shared image (mount the repo at `/src`; add `--user "$(id -u):$(id -g)"` so files are not root-owned):

```bash
docker run --rm -v "$PWD":/src mithnah-qt bash -c \
  "cmake -S /src/spikes/hello-wall -B /tmp/b -G Ninja && cmake --build /tmp/b && \
   /tmp/b/hello-wall --screenshot /src/out/hello.png --exit-after 3"
```

## hello-wall (`spikes/hello-wall/`)

Qt Widgets, QPainter software rendering: fullscreen frameless wall with a ticking clock (per-tick lateness measured against the
wall-clock second boundary), scrolling Arabic marquee, one Arabic slide with tashkeel, localhost WebSocket echo server.

Tick semantics: the second-aligned clock timer starts right after the **first completed paint** (font/shaping warm-up is a startup cost,
not clock jitter). `--tick-log x.csv` also writes `x.csv.startup` (`first_paint_ms`, `shown_ms`, per-section first-paint times) and,
at exit, `x.csv.exit` (`paints`, `paint_total_ms`, `ticks`, `max_late_ms`). The measurement script gates W6 on ticks after a 5-tick
warm-up and reports the raw maximum (including the startup transient) next to it.

Flags: `--screenshot <png>` (taken after 1.5 s), `--exit-after <s>`, `--tick-log <csv>` (`seq,expected_ms,actual_ms,late_ms`),
`--ws-port <p>` (echo on 127.0.0.1), `--size WxH` (fixed frameless window instead of fullscreen; used for the 1080p measurements).

Compile flags (W2, Windows only): `-D_WIN32_WINNT=0x0601 -DWINVER=0x0601 -DNTDDI_VERSION=0x06010000 -march=i686 -msse2`, plus
`-Wall -Wextra -Werror` everywhere, linker subsystem/OS version pinned to 6.1.

**Runtime decision: dynamic libgcc/libstdc++, ship the three MinGW runtime DLLs** (`libgcc_s_dw2-1.dll`, `libstdc++-6.dll`,
`libwinpthread-1.dll`, ~1.7 MB). The official Qt 5.15.2 mingw81 DLLs already import exactly these, so they must ship anyway; linking
our exe statically would put a second copy of libstdc++/libgcc in the process, and the 32-bit MinGW 8.1 build uses DWARF-2
exception unwinding, which does not work reliably across a static-libgcc/DLL-libgcc boundary. One shared copy is smaller and safer.

## CI footprint proof (`.github/workflows/spike-footprint.yml`)

Runs on `windows-2022` (oldest hosted Windows image today), on push to `rebuild` touching the spike files. Steps: install Qt 5.15.2
`win32_mingw81` + MinGW 8.1.0 via `jurplel/install-qt-action@v4`, build, W2 flag assertion, `windeployqt` (libs only; plugins
`qwindows` + `qwindowsvistastyle` copied by hand), W1 SHA-256 table, W3 audit, NSIS installer (`packaging/nsis/spike.nsi`),
`spikes/footprint/measure.ps1` (W5 + W6), audit of the installed tree. Artifacts: `mithnah-spike-installer`, `spike-footprint-evidence`
(`footprint.json`, `qt-sha256.json`, `pe-audit-*.json`, screenshots, tick logs).

Manual run of the Windows measurement: `powershell -File spikes\footprint\measure.ps1 -Installer MithnahSpike-setup.exe -OutDir out\footprint`.

## PE audit (`spikes/pe-audit/`)

```bash
docker run --rm -v "$PWD":/src mithnah-qt python3 -I /src/spikes/pe-audit/audit.py /src/path/to/installed/dir --report /src/out/audit.json
```
Exit 0 only if every exe/dll is i386, subsystem/OS version <= 6.1, imports only Win7 allowlisted or shipped DLLs (never `api-ms-win-*`,
`ucrtbase`, `vcruntime*`) and every import whose minimum OS is known is <= Windows 7.
Per-symbol data: `win32-minos.json.gz`, generated from Microsoft's win32metadata NuGet package (`SupportedOSPlatform`
attributes in `Windows.Win32.winmd`) by `build_osdb.sh` (needs docker; reads the winmd with `System.Reflection.Metadata`).

Two data files feed the per-symbol check, both regenerable and cited inside the files:
`win32-minos.json.gz` (`build_osdb.sh`, Microsoft.Windows.SDK.Win32Metadata 71.0.45-preview, sha256 pinned) and
`win32-minos-overrides.json` (`build_overrides.py --sdk-api <clone of MicrosoftDocs/sdk-api>`): win32metadata keeps the UWP minimum
for many core Winsock functions ("Windows 8.1, Windows Vista [desktop apps | UWP apps]" became "windows8.1"), which would wrongly flag
`WSAStartup`/`bind`/...; the override takes the desktop minimum named in Microsoft's own docs, only for the strict two-version form.
Symbols with no attribute (about 40% of Win32 functions, mostly pre-Vista; CRT exports of msvcrt; ordinals) are counted as "unknown", not failed.

## Wine smoke (W4)

```bash
gh run download <run-id> -n mithnah-spike-installer -D out/ci
spikes/env/wine-smoke.sh out/ci/MithnahSpike-setup.exe out/wine
```
Silent install, start the app, screenshot, one WebSocket round trip (`spikes/env/wsclient.py`), clean exit, silent uninstall, in the
`mithnah-wine` image under Xvfb with winver=win7.
