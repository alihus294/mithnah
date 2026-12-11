# 1A report: skeleton + CI

## Status
| Check | Result |
|---|---|
| `docker build -t mithnah-qt-dev tools/env` | PASS (Docker cache reuse: instructions identical to spikes/env) |
| Order command (`cmake -S /src -B /tmp/b -G Ninja && cmake --build && ctest`, run as root as written) | PASS, 2/2 tests |
| ASan+UBSan build + ctest, local | PASS, 2/2 |
| CI `ci.yml` run 48840770003, commit 4f7d51c, both jobs | **PASS (green), footprint inside thresholds** https://github.com/alihus294/mithnah/actions/runs/48840770003 |
| W1 vs Qt-published hashes | PASS in CI |
| W2 flags | PASS in CI on 4 translation units: version.cpp, app/main.cpp, launcher/main.cpp, test_version.cpp |
| W3 PE audit | PASS in CI: staged 10 files, installed tree + installer 12 files |
| Footprint (22 checks) | PASS |
| Silent uninstall | PASS |
| spike-footprint after the pe-audit move | PASS (run 48832428656) |

## Evidence

**Local order command tail:**
```
1/2 Test #1: test_version ..... Passed    0.00 sec
2/2 Test #2: app_smoke ........ Passed    1.94 sec
100% tests passed, 0 tests failed out of 2
```

**CI run 48840770003, ctest and gates:**
```
linux   ctest Release:  test_version Passed, app_smoke Passed, 100% passed
linux   ctest ASan+UBSan: 100% passed
windows ctest (real windows platform plugin): 100% tests passed, 0 tests failed out of 2
windows launcher exit code: 0
windows W1 PASS: 3 archives match the hashes published on download.qt.io; 10 files, 8 byte-identical to archive contents, 2 own builds
windows AUDIT PASS: 10 file(s), 0 failed   (staged)
windows AUDIT PASS: 12 file(s), 0 failed   (installed tree + installer)
windows 8,796,991 bytes Mithnah-setup.exe (version 0.1.0)
windows uninstall PASS
```
The launcher's imports are only `kernel32.dll` and `msvcrt.dll` (it links static). The app imports only Qt, MinGW runtime, `kernel32` and `msvcrt`.

**footprint.json, all 22 checks PASS:**

| Metric | Measured | Limit |
|---|---|---|
| Installer | 8.39 MB | <= 20 MB |
| Installed (11 files) | 31.38 MB | <= 45 MB |
| Private working set (1920x1080) | max 17.55 MB | <= 80 MB |
| Idle CPU | 1.552% (all 3 readers agree) | <= 2% |
| Silent install | 3.05 s | <= 30 s |
| Font engine / hinting (from the running app) | Freetype / none | asserted |
| Tick lateness, app alone under the cap (599 ticks) | max 2 ms | < 250 ms |
| First paint under the cap (outside / in-app) | 444 / 402 ms | <= 5000 ms |
| Contention: exit code, ticks | 0, 93 | no crash |
| Contention: minute rollover late | 260 ms | <= 2000 ms |
| Contention: lateness after the hog stops (15 ticks) | max 1 ms | < 250 ms |

Under the hog, 38 of 73 ticks were over 250 ms (max 573 ms, mean 258 ms). This matches Phase 0's 32/53, max 528 ms, and is informational.

## W1 design
Facts, verified by fetching from download.qt.io:
- Qt publishes `<archive>.sha256`, `<archive>.sha1` and `.md5` next to every archive in the online repository.
- The base URL is https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/qt5_5152/qt.qt5.5152.win32_mingw81/. The MinGW compiler archive is under `tools_mingw/qt.tools.win32_mingw810/`.
- The `<SHA1>` in `Updates.xml` covers only the `meta.7z` of a package (I hashed `meta.7z` and it matched). It is not an archive hash, so I did not cite it as one.
- The server answers with a 302 to a mirror, so the downloaded bytes are not trusted until the hash check.

`tools/pe-audit/qt_provenance.py` runs this chain:
1. Download each archive.
2. Check SHA-256 and SHA-1 against the freshly fetched published values and against the pins in `tools/pe-audit/qt-5.15.2-win32_mingw81.pins.json`.
3. Extract with 7z and index every file by hash.
4. Every deployed file must be an declared own build (`--own`) or match an archive file by hash and by base name. Anything else fails.

The file-to-archive mapping is derived from the extraction. In CI: `qtbase` supplies Qt5Core/Gui/Widgets, `qwindows.dll` and `qwindowsvistastyle.dll`. The three MinGW runtime DLLs match both `i686-8.1.0-...-runtime.7z` (Qt's runtime archive) and the `qt.tools.win32_mingw810` compiler archive. Locally, a tampered DLL and a rogue DLL both failed with exit 1.

Pinned hashes:
- qtbase: SHA-256 `5ef3a377...ba2f`, SHA-1 `13fa4c0b...`
- runtime: SHA-256 `c475acb4...1654`
- compiler: SHA-256 `a398cdfb...0a62`

Trust note: the hashes and the archives both come from download.qt.io. This catches corruption, a mirror swap and aqt drift, not a compromised Qt server. The repo pins add detection of a silent re-publish.

## Files written
- Build and source:
  - `/home/ali/work/mithnah/CMakeLists.txt`
  - `/home/ali/work/mithnah/cmake/MithnahDefaults.cmake`
  - `/home/ali/work/mithnah/core/` (`CMakeLists.txt`, `include/mithnah/version.h`, `src/version.cpp`, `src/version_config.h.in`)
  - `/home/ali/work/mithnah/app/` (`CMakeLists.txt`, `main.cpp`)
  - `/home/ali/work/mithnah/launcher/` (`CMakeLists.txt`, `main.cpp`)
- Tests: `/home/ali/work/mithnah/tests/unit/` (`CMakeLists.txt`, `test_version.cpp`, `app_smoke.cmake`)
- Tools and packaging:
  - `/home/ali/work/mithnah/tools/env/Dockerfile`
  - `/home/ali/work/mithnah/tools/pe-audit/` (moved from `spikes/` with `git mv`; added `qt_provenance.py` and the pins file)
  - `/home/ali/work/mithnah/tools/ci/footprint.ps1`
  - `/home/ali/work/mithnah/packaging/nsis/mithnah.nsi`
- CI and docs:
  - `/home/ali/work/mithnah/.github/workflows/ci.yml`
  - `/home/ali/work/mithnah/docs/rebuild/CONVENTIONS.md`
  - appended to `/home/ali/work/mithnah/docs/rebuild/phase0/0b-env-footprint.md`: the W6 contention result (32/53 over 250 ms, max 528 ms), the new criteria, and the first measurements

**Outside my file list (disclosed):**
- `tools/ci/footprint.ps1` has no home in the order. I adapted `spikes/footprint/measure.ps1` to a new file and left the spike script untouched.
- `.github/workflows/spike-footprint.yml`, `spikes/README.md` and `tools/pe-audit/build_osdb.sh` got `spikes/pe-audit` changed to `tools/pe-audit`, so the move does not break the spike. The spike run after the move stayed green.

## Decisions I made
- **Layout:** `launcher.exe` at the install root, everything else under `app\`. This matches DIRECTOR-VERDICT and the `app\` rename swap.
- **No WebSocket in the skeleton app.** The echo server and the WS footprint check are gone: an unauthenticated listener contradicts decision 8. A server arrives in Phase 5.
- **Error handling (CONVENTIONS section 3):** our code does not throw. Failures come back as `bool`/`optional`/result structs. `std::` exceptions are caught only at `main()`, worker entry points and tests, and are treated as fatal so the launcher restarts the app. Slots never throw. Not compiled with `-fno-exceptions`.
- **FreeType is set before QApplication exists.** On Windows, when the caller gave no `-platform`, `main()` adds `-platform windows:fontengine=freetype` to argv. The default application font gets `PreferNoHinting`. The running engine and hinting are written to `<tick-log>.startup` through Qt private API, `Qt5::GuiPrivate`. CI asserts `engine=Freetype` and `hinting=none` in the ctest smoke test, in the staged launcher run, and in the footprint script.
- **Tests:** QtTest. LeakSanitizer is off for `app_smoke` only, because Qt's offscreen plugin and fontconfig leak at exit (all reported leaks had only third-party frames). Unit tests keep leak detection on.
- **Commit trailer:** I used `Co-Authored-By: Claude Sonnet 5.5`. The order text says "Opus 5.5", but the harness attribution reminder says Sonnet 5.5, which is what I am. Change it if you want the literal text.
- **The `rebuild` branch has several agents.** I pushed with a fast-forward check instead of `pull --rebase`, because the shared tree had other agents' uncommitted files and rebase would have needed a stash.

## Facts verified vs assumed
Verified:
- Qt hash publication and `Updates.xml` semantics (see above). I fetched and compared archives locally and in CI.
- aqt installed the same files as the archives: CI W1 matched all 8 deployed Qt/MinGW files.
- windows-2022 runs Qt 5.15.2 win32_mingw81 with MinGW 8.1 32-bit via `install-qt-action`.
- `Qt5::GuiPrivate` works on both platforms.
- `--nxcompat --dynamicbase` link fine with MinGW 8.1.
- actionlint is clean on `ci.yml`. `footprint.ps1` parses under PowerShell 7 locally and ran on Windows PowerShell 5.1 in CI.

Assumed or not verified:
- Windows 7 itself, never run. The checks are the PE audit and Server 2022.
- `aqtinstall` caching is off on Windows (as in the spike). I did not test Linux cache behaviour.
- The sysctl `vm.mmap_rnd_bits=28` workaround is in the Linux job. ASan passed, and I did not test whether it was needed.

## Open items for the director
1. **Cold first paint is large and not solved by FreeType.**
   - Run 48840243855: first paint 21.7 s (`shown_ms` 4778, the first clock text paint 16.5 s) in the `app_smoke` ctest on a cold runner. Run 48840770003: 6.6 s. Warm runs: 0.2 to 0.65 s.
   - The cost is in Qt's FreeType font database reading the system font folder on the first text draw. This is my reading of the timings, not a profiled cause.
   - The 5 s gate in CI is therefore a **warm-cache, under-cap** gate. The cold figure is recorded ungated.
   - This is a real risk on a weak PC with a cold HDD. Decide whether Phase 4 or 0a-2 should bundle fonts and avoid enumerating the system folder.
2. **Idle CPU margin is thin and a counter was once dead.**
   - Two earlier runs read exactly 0 over 60 s. Cause unexplained.
   - The script now reads three counters, gates on the largest and fails if all read 0.
   - The passing run read 1.552% against the 2% limit, about 1.3x margin. Most of it is the 30 fps full-screen marquee timer. Phase 0 had 0.973%. This gate may flap on a slower runner.
3. **Spike pe-audit move:** accept or reject touching the three spike files above. The last `spike-arabic` runs were red at the time. They belong to 0a-2 and are not mine. I did not check the cause.
4. **Not in this order, left for Phase 6:** firewall rule, HKCU Run autostart, update journal, the real launcher supervisor.
5. **Not done:** Wine smoke (W4) of the new installer. `spikes/env/wine-smoke.sh` still targets the Phase 0 installer and was not adapted.
6. **No religious-review lists** were produced (not part of this order).