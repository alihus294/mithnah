## P (packaging and CI), the "Now" part: status

All five order items are DONE and committed. Everything that runs on Linux or under Wine passed. Nothing Windows-only has run yet.

| # | Item | Status |
|---|---|---|
| 1 | Stage content/data, content/tz and licence texts; the launcher's tree manifest includes them | DONE |
| 2 | Check on the staged tree; W1/W3 still accept it | DONE |
| 3 | Golden suites in the docker image; a skip fails | DONE |
| 4 | release.yml refuses the known test public keys | DONE |
| 5 | Installer refuses a non-empty `/D=` folder without our marker and never deletes the user's files | DONE |

### Evidence

**1. Staging.**
- `stage.ps1` now writes `app\content\{data,tz}` and `app\licenses\`, next to `content.pack`. That is where `wall_data.cpp`, `content_paths.cpp` and `hub.cpp` read: `<exe dir>\content`.
- `app\licenses\` holds 25 texts plus a generated `NOTICES.txt` and `manifest.json`. The manifest is `packaging/licenses/manifest.json`.
  - Qt:
    - the LGPL-3.0 text, taken from qtbase tag v5.15.2;
    - the GPL-3.0 text;
    - `Source-offer.txt`, with the download.qt.io URL and the published SHA-256 of the Qt source tarball, how to replace the DLLs, and a written offer;
    - 10 notices for the third-party code bundled inside Qt (freetype, harfbuzz, pcre2, zlib, libpng and others).
  - MinGW runtime: the GCC Runtime Exception from the gcc-8.1.0 tree, and the winpthreads licence from tag v6.0.0.
  - Fonts and data: the two OFL texts, GeoNames notice plus CC-BY-4.0, tzdata notice.
  - Vendored libraries: fdlibm and qrcodegen (each has no separate licence file, so the header comment is extracted), miniz, Monocypher, and the project `LICENSE`.
  - Upstream copies record URL, retrieval date and SHA-256. Repo-origin texts are copied at stage time and hash-checked. Hashes are over LF-normalised text, so a CRLF checkout gives the same hash.
- Everything sits under `app\`, so the tree manifest and the `.mup` packages cover it. `test_check_stage.py` has tests where a file added to `licenses`, `content/data` or `content/tz` after the manifest was written is reported as "not listed".

**2. Staged-tree check.**
- `tools/ci/check_stage.py` fails on any of these:
  - a missing or empty required file (`tools/ci/stage-required.txt`);
  - `content/data` or `content/tz` not identical to the source, byte for byte, in either direction;
  - a zone named in `cities.json` with no file under `tz`;
  - a licence text missing or differing from the manifest;
  - a content pack with bad magic, or one different from the pack passed to `stage.ps1`;
  - with `--tree`, a file under `app\` not listed in `.mithnah-tree`;
  - with `--pe-imports`, any `Qt5*` or `lib*` DLL that a shipped exe or DLL imports but that is not shipped.
- The check runs as its own step in `ci.yml` and `release.yml`, with `--pe-imports`. `build_installer.ps1` also runs it (with `--tree`) before makensis; `-SkipStageCheck` is for stand-in trees only.
- W1 now has `--own 'app/licenses/*'`; W3 is PE-only.
- Qt5Network and Qt5WebSockets are not in the required list. The app does not link the remote server yet, so listing them would fail CI now. `--pe-imports` requires them as soon as `mithnah.exe` imports them.
- `test_check_stage.py` has a scan test: if `app/`, `core/` or `remote/` names a `content/data` file that is not in `stage-required.txt`, it fails. I confirmed it fails (2 failures) when `tasbih.json` is removed from the list.
- A `.mup` full package of a fake staged tree (HEAD's `mkupdate.py`) built with 407 files and passed `mup_tool.py check`. The limits are far away: 5000 files and a 4 MB manifest in `core/update`, 20000 files in the launcher.

**3. Goldens.**
- New `goldens` job in `ci.yml`. It builds `tools/env/Dockerfile`, then runs `tools/ci/goldens.sh`, which runs the 8 `tests/visual/*` `test_*_golden` suites in the container with `MITHNAH_GOLDENS=1`.
- `goldens_check_logs.sh` fails on a SKIP line, a missing log, a missing `Totals:` line, or fewer than 8 suites. Its self-test covers each of those cases.
- Real docker run: 8/8 passed, 0 skipped. Totals were help 3, library 8, onboarding 3, pairing 3, settings 4, slideshow 9, tracker 6, wall 18.
- I could not force a real skip, because `/.dockerenv` always enables goldens inside docker. The skip path is proven only on log text.

**4. Release keys.**
- `tools/ci/check_release_keys.py` refuses these as keys A and B:
  - every `test-keys/*.pub`;
  - the key derived from every `test-keys/*.key` seed;
  - the 5 RFC 8032 vector public keys, re-derived from their seeds in the self-test;
  - anything that is not 64 lowercase hex characters.
- It runs in the key step of `release.yml`, before the key reaches the build.
- I executed the extracted workflow step under bash. A test key as slot A gives exit 1, a test key as slot B gives exit 1, and a fresh key gives exit 0.
- The workflow-order test failed before I edited `release.yml` and passes after.

**5. Installer.**
- A custom folder is accepted only if one of these holds:
  - it does not exist or is empty;
  - it is the default `%LOCALAPPDATA%\Programs\Mithnah`;
  - it holds the marker `.mithnah-install`, which is written first on install;
  - the registry `InstallLocation` equals it;
  - it has the shape of an earlier install of ours (`launcher.exe`, `app\mithnah.exe` and `uninstall.exe`).
- Anything else exits with code 3 and an Arabic message box (when not silent). Nothing is stopped, removed or written.
- The uninstaller removes its folders only where the marker or `launcher.exe` exists. It also deletes the marker.
- Wine run (stand-in installer, `--only-custom-folder`) with the new installer: 22/22 PASS. The cases are:
  - refused with a foreign file;
  - refused with the user's own `app\` and `update\`;
  - an empty folder;
  - upgrade keeps foreign files;
  - an earlier install without a marker;
  - uninstall;
  - a new folder;
  - a foreign `uninstall.exe`.
- The same test against the old installer built from HEAD failed 9 checks. It really deleted `app\thesis.docx` in a user's own `app\` folder (data loss).
- A variant without the shape rule fails exactly the "earlier install" case, so that test isolates the rule.
- Sections 1, 2, 4, 4b and 5 of the full Wine lifecycle pass with the stand-in installer. The only failure is section 3's "launcher started the app" precondition, because the stand-in has no real launcher.

**Other checks.**
- Fresh `git archive HEAD`: py_compile, `sh -n`, `bash -n`, PowerShell parse of every `tools/ci` script, the loadtrace, pbkdf2, tree_manifest and coldstart self-tests, 46 Python unit tests, the goldens-checker self-test, `licences.py verify`, hygiene and YAML parse all pass.
- Full docker suite on that archive: 100% passed, 0 failed out of 95 (313 s). None of my changes touch C++, CMake or ctest; only comments mention `tools/ci`.

### Files and commits (none pushed)
- `7136d79` staging, licences, check
- `fe5430e` goldens scripts
- `fef8a1a` release key gate
- `e632a5b` installer
- `6d1f180` workflows
- `d44171c` `--pe-imports`
- `8b2544c` test isolation
- Files: `packaging/licenses/**`, `packaging/nsis/mithnah.nsi`, `.github/workflows/{ci,release}.yml`, and under `tools/ci/`:
  - new: `licences.py`, `check_stage.py`, `check_release_keys.py`, `stage-required.txt`, `goldens*.sh`, and their tests in `tools/ci/test/`;
  - edited: `stage.ps1`, `build_installer.ps1`, `installer_lifecycle.ps1`, `wine_installer_test.sh`, `tree_manifest.tests.ps1`.

### Interfaces for 7-INT
No C++ interface. Contract: the app reads `<exe dir>\content\{content.pack,data\*,tz\*}`. When 7-INT links Qt5Network and WebSockets, `check_stage.py --pe-imports` requires them automatically. A new content/data reader must be added to `tools/ci/stage-required.txt`, or the scan test fails.

### Verified vs assumed
- **Unverified until Windows CI:**
  - `stage.ps1` end to end. Only the new content and licence block was run, under pwsh on Linux. Also unknown is which `python` it resolves after the MinGW path is prepended.
  - The `--pe-imports` run on the real exe. `pefile` was exercised in docker on a real PE and on a non-PE.
  - Section 6 of `installer_lifecycle.ps1` (parsed only), and the new `check_stage.py` step in `ci.yml`.
  - The footprint gates: `installed_mb_max` is 45 MB, and this adds about 4.2 MB of data and tz plus about 0.4 MB of licence texts. No successful CI run exists to compare against.
- **Unverified on a fresh runner:** the `goldens` job on a freshly built image with a runner-owned checkout. If CMake ever calls git (the planned build floor from the commit time), the container needs `git config --global --add safe.directory /src`. Today CMake does not call git.

### Open items for the director
1. **Acceptance rules beyond the order.** The default folder, a registry match and the earlier-install shape are accepted without a marker. The default folder is exempt because an Electron-era install lives in `%LOCALAPPDATA%\Programs\Mithnah` (electron-builder, perMachine false). Its files stay, and this installer only removes `app`, `app.new`, `app.old`, `app.failed` and `update`. Approve or tighten.
2. **Authored legal text needs owner approval.**
   - `Source-offer.txt` is a three-year written offer in the owner's name, via an issue on github.com/alihus294/mithnah.
   - The tzdata notice says "public domain" per IANA's tz-link page, which I did not fetch.
   - The Qt-bundled notice list (10 components) is from the Qt source tree, not from inspecting the win32 binaries.
3. **Stale comment in app code** (not my files): `app/library/content_paths.h` still says the data files are not staged yet (TODO 6C).
4. **Possible clash with F7-B's work.** `mup.py` and `mkupdate.py` have uncommitted edits in the tree (path-length limit). My staged paths are short, but F7-B should re-run `mup_tool.py check` on the real stage.
