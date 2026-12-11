## Status

| Check | Verdict | One-line basis |
|---|---|---|
| W1 provenance | CONFIRMED, weaker than claimed | The hashes are real. They compare the staged files against the same aqt install the files were copied from. |
| W2 compile floor | CONFIRMED (code read, not re-run) | CMake flags plus a CI assertion on compile_commands.json. |
| W3 PE audit | CONFIRMED | Re-run exits 0. A patched DLL is correctly rejected. |
| W4 Wine smoke | CONFIRMED | I re-ran it on the CI installer. |
| W5 real Windows run | CONFIRMED | Numbers match the downloaded CI artifact. |
| W6 throttled run | CONFIRMED to the letter, but weak. It also omits an adverse result. | See B1 below. |
| 0a-1 `compare.py` exit 0 | CONFIRMED | The gate is path B only. |
| 0a-2 G1 to G5 numbers | CONFIRMED | Path A fails G1 as reported. |
| 0a-3 recommendation (path B) | UNCERTAIN | Path B is not a full text pipeline (B2). |
| 0c | REFUTED as reported | ASan found a heap-use-after-free on 2 of 2 re-runs (B1 below). |

## Blocking defects

**B1. 0c: heap-use-after-free in the server (important).**
- Re-ran `spikes/remote/run.sh` twice on HEAD (file last touched in commit 6e561d0, no uncommitted changes). Both runs ended in `0c RESULT: FAIL`.
- e2e passed 36/36 both times. `raw.py` failed: the flood test ("120 parallel authenticated clients") crashed the server (ok=12 and ok=5; the writer's run showed ok=16), and every later test got ConnectionRefused.
- Sanitizer line, run 1 and run 2: `ERROR: AddressSanitizer: heap-use-after-free ... SUMMARY: ... /src/spikes/remote/server/RemoteServer.cpp:59 in RemoteServer::promote(Conn*)`.
- Cause, my reading and not separately proven:
  - `WsClient::finish()` (RemoteServer.cpp:335-342) unregisters the client and calls `deleteLater()`.
  - `onText()` (:303) has no `m_done` guard.
  - A client that sends a valid auth message and closes immediately, with the message still queued in QWebSocket, reaches `authenticated()` -> `promote(this)` (:345-353) after `finish()`.
  - `promote()` then re-appends the dying object to `m_clients` (:54).
  - After the object is freed, the next `promote()` reads the stale `x->lastActivityMs` at :59.
- The ASan trace shows the object freed by `~WsClient` from the event loop and read inside `promote` called from `onText`. That fits this reading.
- Reachable by anyone who holds the token. A phone page reload or flaky Wi-Fi could trigger it. The writer's "passed twice" was a race that did not hit in their runs, so the claim "No ASan/LSan/UBSan report: PASS" does not hold.
- Fix direction: return early in `onText`, `authenticated` and `promote` when `m_done` is set, or use `QPointer` or a deleted-flag in `m_clients`. Then re-run the full check several times.
- My re-run overwrote `out/remote/` (gitignored). The writer's original evidence is copied to `/tmp/claude-1000/s/303728979244/scratchpad/remote-writer-evidence/`. My two logs are `remote-rerun1.txt` and `remote-rerun2.txt` in the same scratchpad directory.

**B2. 0a: "path B" passes the gate, but it is not a complete text pipeline.**
- `spikes/arabic/render/main.cpp:176` says the path-B renderer is "Single line, no wrapping".
- I checked the data. In `out/arabic/windows/hb-freetype-hintnone/glyphs.json`, strings s28 and s30 are 1 line each at wrap_width 1600. Path A wraps them into 2 and 3 lines.
- Path-B sheets are 3467 px wide against 1648 px for path A. Total lines are 219 for path B (3 fonts x 73 strings, each one line) and 243 for path A.
- So the PASS on G2 (clipping) covers unwrapped lines only for the recommended pipeline. These are not proven for path B: line breaking, bidi across wrapped lines, and the dua slideshow's long lines.
- Native Qt (path A) fails G1 on all 3 fonts. The writer says the cause is Qt's bundled HarfBuzz 1.7.4 against HarfBuzz 15.0.0, and that matches the G1L result (my re-run of `compare.py` gives G1L ok, i.e. exact match with 1.7.4). Switching to path B is a design change the director has not yet decided. The report discloses the A-versus-B split but not the no-wrapping limit.

## Other findings (not blocking, but they weaken the claims)

**W6, undisclosed adverse result.**
- `footprint.json` of run 48809028301 has `w6.strict_with_hog`, which the report omits. In it the app shares the capped Job Object with a CPU hog for 60 s.
- Result: 53 ticks out of 60, max lateness 528 ms, mean 243 ms. Of the 53 ticks, 32 are more than 250 ms late (I counted this in `tick-throttled-hog.csv`). It is informational and not gated.
- The gated throttled run passes (597 ticks, max 3 ms, p99 2 ms) because the app uses only 0.51% of a core against a 10% cap. The cap is real: calibration busy loop 9.18%, and `StartInJob` sets affinity 1, a hard CPU-rate cap of 250/10000 on 4 logical processors, and a 512 MB process limit (`measure.ps1`). It is almost never hit by the app itself.
- Under any contention the "tick < 250 ms" claim fails. The writer should have reported this, and the director should decide whether it matters.
- The warm-up exclusion is disclosed. Ticking now starts after first paint, and the first 5 ticks are dropped from the gate. The raw max equals the gated max in the final run (3 ms).
- Idle CPU is 0.973% in the idle run against 0.513% in the throttled run, for the same paint rate. That difference is unexplained.

**W1 is partly circular.**
- The CI step compares the staged DLLs with `$QT_ROOT_DIR\bin` from the same aqt install that `windeployqt` copied them from, so equality is guaranteed.
- It proves the pipeline did not alter files. It does not compare against Qt's published hashes.
- All 11 rows in `qt-sha256.json` show match=true and none are UNKNOWN. `hello-wall.exe` is tagged own-build, as intended.

**W3 detail.**
- Re-run on the unpacked CI installer: `AUDIT PASS: 12 file(s), 0 failed`, exit 0, in the `mithnah-qt` image.
- Negative test: I patched `Qt5Core.dll`, replacing the `GetSystemTimeAsFileTime` import name with `PrefetchVirtualMemory` (Windows NT 6.2). The audit reported `import kernel32.dll!PrefetchVirtualMemory requires Windows NT 6.2 (> 6.1)` and exited 1. So the audit really detects Win8 symbols.
- The "100 unknown" in Qt5Core is mostly msvcrt CRT names. I listed all unknown system-DLL symbols: advapi32 `SystemFunction036`, d3d11 `D3D11CreateDevice`, 7 kernel32 symbols (e.g. `GetConsoleWindow`, `CreateNamedPipeW`), 4 oleaut32, user32 `UpdateLayeredWindowIndirect`, 3 winmm. All are Windows 7 or older.
- I also checked the 152 distinct msvcrt imports by eye. I saw none that Windows 7's msvcrt lacks, but I did not check them against a Windows 7 export list.
- Real gaps: runtime `GetProcAddress` and LoadLibrary use is invisible to the audit, the Win7 DLL allowlist is hand-curated, and there was never a real Windows 7 run.

**W4 re-run on the CI installer** (sha256 1d777f11...fd6ab, matches), Wine 6.0.3, winver=win7:
```
PASS winver=win7 | PASS silent install rc=0 in 1.9s | PASS websocket round-trip
PASS screenshot 66692 bytes (1920x1080) | PASS app exited cleanly (rc=0)
PASS 23 clock ticks logged (max late 4 ms) | PASS silent uninstall removed the app
RESULT: PASS
```

**W5 numbers, from the downloaded `footprint.json` (head cd5ebd5, windows-2022 build 20348, 4 vCPU):**
- Installer 8.989 MB, installed 34.22 MB, silent install 2.06 s.
- Private working set max 17.97 MB (full working set 43.34 MB).
- Idle CPU 0.973% of a core. Screenshot 67185 bytes.
- All 15 checks pass. These come from a fast server core, so they say little about a weak PC. 0.97% is already half the 2% limit.
- `desktop.png` is a real desktop capture of the 1920x1080 window on a 1024x768 screen. The "screenshot" check itself uses the app's own `grab()`.

**0a numbers re-run.**
- Command: `python3 -I spikes/arabic/compare.py out/arabic/linux out/arabic/windows`. Exit 0.
- Tail: `RESULT: PASS (G0 ok, G1L ok, G3 ok, G4 ok, G5 ok; path B PASS with 3/3 fonts passing G1+G2; path A (Qt-native) FAIL with 0/3 fonts, reported only ...)`.
- The Windows data is genuine CI output: the recorded command lines are `D:\a\mithnah\mithnah\build\arabic-render.exe`.
- G4 shows 3 distinct engines: GDI, DirectWrite and Freetype.
- Native-line-box clipping needs match the writer (Amiri +36/+17 px, Scheherazade +32/+11, Noto up to +21 above).
- Path A reports G1 FAIL(31/31/11 items) as claimed.
- Weak points in the gate design:
  - G1 for path B compares HarfBuzz 15 in the app with HarfBuzz 15 in Python. That is self-consistency, not an independent oracle, and its 0.000 px differences are expected. Real correctness rests on a human review that has not happened.
  - The G2 policy values were measured from these same 73 strings, so G2 passes by construction. There is no held-out set.
  - The default gate passes if at least one font passes, unless `--strict` is given. Here 3/3 pass.
  - The path-B pipeline uses Qt private headers (`Qt5::GuiPrivate`). That is acceptable with a pinned 5.15.2.
- Vision spot check: I looked at one Amiri path-B sheet (`windows/hb-freetype-hintnone/sheets/Amiri-Regular-05.png`) and the same sheet on path A. Both look plausible. This is not the full vision review.

**0c security notes (from code, `RemoteServer.cpp` and `main.cpp`).**
- Good:
  - Host-header allowlist (stops DNS rebinding) and Origin check for browsers.
  - Constant-time token compare. Header size, count and timeout limits. Upgrade key and version validated. 64 KiB message cap.
- Risks:
  - The token only has to be 16 characters long (`main.cpp:42`) and it can be passed on the command line, where it shows in the process list.
  - Auth is unthrottled: no lockout or per-IP limit.
  - ws:// and http:// are cleartext, so the token is sniffable on the LAN. The CSP allows `connect-src ws: wss:` for any host.
  - Pre-auth connections are evicted oldest-first at 16, so a LAN client can starve legitimate phones.
  - Authenticated clients have an unbounded write queue (writer disclosed).
  - The `?t=` token in `location.search` leaks into logs and history.
  - A Windows shutdown path is not written. The whole 0c test has only been run on Linux/gcc.
- Writer-reported e2e (Chromium and WebKit device profiles, 1000 round trips, reconnect) did pass again in both of my runs (36/36).

## Evidence locations (all under `/tmp/claude-1000/s/303728979244/scratchpad/`)
- `ci0b/` (downloaded CI run 48809028301 artifacts)
- `wine-run.txt`
- `audit-rerun.json`
- `compare.txt`
- `remote-rerun1.txt` and `remote-rerun2.txt`
- `remote-run1-server.log`
- `neg/` (patched DLLs)

CI run 48809028301: `success`, head `cd5ebd570817f8c75f47c54b43458eef36955e95`, 1 job `footprint` (checked with `gh run view`).

## What I did not check
- Did not re-run `docker build -t mithnah-qt`, the hello-wall offscreen command, the Linux Arabic render, or a new CI run.
- Did not independently verify the uharfbuzz 0.57.0 / HarfBuzz 15.0.0 claim, because pip is not available on the host. CI regenerates the references with `cmp`, per the workflow.
- Did not do the full vision review of the sheets.
- Did not confirm W2 by compiling. I only read the CMake and the CI assertion.
- Did not verify the sdk-api override entries in `win32-minos-overrides.json` against Microsoft docs.
- Did not verify the Win7 allowlist against a real Windows 7 System32.
- Did not check Windows behaviour of the 0c server, or any real phone browser.
- I did not repeat the 0c run enough times to give a failure rate. It failed 2 of 2 here, and the writer saw 2 of 2 passes.