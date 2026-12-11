## Work order 3D (logging, error catalogue, diagnostics): report

Logging, the error catalogue and the diagnostics export are built and tested on Linux. On the final commit `53b0d75` (a clean `git archive` export, which includes the 3A/3B/3C commits that landed before it), Release and ASan+UBSan both pass 42/42 tests under TZ=UTC, Asia/Baghdad and America/New_York. Nothing has been compiled or run on Windows/MinGW 8.1. I committed locally in 3 commits and did not push; my rules forbid pushing, so the main session needs to push and run Windows CI.

### Status
| Check | Result |
|---|---|
| Rotation test (5 x 1 MB) | PASS |
| Redaction with real-format secrets | PASS |
| Catalogue completeness (scans core/ for error codes) | PASS: 98 files, 127 codes, 128 entries (127 codes + the generic "unknown" entry) |
| Diagnostics export (allowlist, redaction, secrets.json and siblings never copied) | PASS |
| Release, 3 TZ, commit `53b0d75` | PASS, 42/42 in each zone |
| ASan+UBSan, 3 TZ, commit `53b0d75` | PASS, 42/42 in each zone |
| Hygiene greps (clock reads, private headers) on my directories, plus `tools/ci/hygiene.sh` | PASS ("hygiene OK") |
| Windows / MinGW 8.1 build | NOT RUN |

### Evidence
- **Final matrix, per zone, Release then ASan:**
  ```
  13/42 test_diagnostics_export Passed
  14/42 test_errors_catalogue   Passed
  21/42 test_log_redact         Passed
  22/42 test_log_logger         Passed
  100% tests passed, 0 tests failed out of 42
  ```
- **Gate line:** `catalogue gate: 98 files scanned, 127 codes found, 128 entries in the catalogue`.
- **Rotation line:** `rotation: 40000 lines written, kept seq 22074..40000 in 5 files, 4266626 bytes total`. The test checks:
  - exactly 5 files and no sixth;
  - each file at most 1 MiB, and each older file nearly full;
  - no torn line, and sequence numbers contiguous across files;
  - the newest line kept, the oldest dropped.
- **Red-then-green:** each deliberate breakage made a test fail. Breakages run on an export of the code (not committed), same pattern before and after the final fixes:
  - **Redaction:**
    - Removing any one rule (#p=, key=value, word+digits, 32+ hex, base64url token, Bearer) fails a test. Removing the hex rule first did not fail anything, because the base64url rule also catches mixed-character 64-hex. I added single-class hex and 32-hex salt cases, and then it failed.
    - Making the bare `code` field non-secret fails `theCodeFieldOfAnAuthPairFrame...`.
  - **Logger:**
    - Never rotating, not deleting the oldest file, or letting a line split across files fail.
    - Not escaping control characters, not redacting, ignoring the existing file size on restart, and never recovering after a failed open each fail.
  - **Diagnostics:**
    - Keeping sensitive config keys fails.
    - Copying logs unredacted fails.
    - Also copying `secrets.json` fails.
  - **Catalogue:**
    - Deleting an entry, adding `events.brand_new`, or a runtime-built code with no resolver (`std::string("events.") + "dup"`) fails.
    - Renaming a code, or changing a pinned support number, fails.
    - A notice code losing its entry fails (after the notice exemption was removed).
  - The red runs of the redaction, logger and diagnostics breakages happened on an earlier tree; the support-number, notice and pair-code ones on the final tree. The scanner's exemptions were added or removed in between, and the gate was re-run green on the final tree.
- **Scanner exemptions (all of them):**
  - the area `mithnah` (Qt logging categories);
  - file-name suffixes (json, log, txt, png, ...) unless the line also has Error, failure, fail(, err(, kErr or code;
  - the config field paths `location.name`, `location.lat`, `location.lng`;
  - the `"features." +` prefix (core/config/schema.cpp, config field paths).
  Anything else shaped `area.reason` must have an entry. A `"area." +` concatenation needs `fail("suffix")` calls in the same file to resolve it (that is how all 7 `regions.*` codes are found), else the test fails.
- **ASan history:** `42c8193` failed ASan in my own test (`hex.toUtf8().constData()` read a temporary), fixed in `dad0936`. The `test_legacy_import_golden` failure on the same export was 3C's and was fixed in `82ae006`.

### What I built
- **core/log:**
  - **Logger:** `Logger(Clock, LoggerOptions)` appends to `mithnah.log`, `mithnah.1.log` ... `mithnah.4.log`. Format: `2026-12-12T10:11:12.345Z INFO  mithnah.config <message>`.
  - **Rotation and bounds:**
    - Rotation closes the file, deletes the oldest, shifts the rest up, then moves the current file to `.1`. If the current file cannot be moved it is truncated in place, so the log stays bounded.
    - A message is redacted first, then control characters are escaped (one event per line), then capped at 8 KiB.
  - **Failure handling:**
    - A failed open or write counts lines in `droppedLines()` and retries every 5 s of `Clock` time.
    - Nothing is logged about logging failures, and nothing goes to the console.
    - It is thread-safe.
  - **Qt routing:** `installQtMessageHandler` / `removeQtMessageHandler` route all Qt messages to the log. Fatal still aborts.
  - **Redaction (`redact`, `isSensitiveKey`):**
    - Covers key names ending in pin/token/secret/salt/paircode/password/authorization and so on, in `k=v`, `k: v` and JSON forms.
    - Also covers the `#p=` fragment, Bearer values, words like "pin 1234" or "الرقم السري ١٢٣٤" in any digit script, a `"code"` field holding 4-8 digits (the `auth.pair` frame, compact or indented), 32+ hex digits, and base64url runs of 40+ characters.
    - It is idempotent.
- **core/errors:**
  - **API:** `describe(code)` returns title, hint and support number, and never fails. An unknown code gets generic number 9000.
  - **Support numbers:** 4-digit numbers written on every row, allocated by area (1xxx storage, 2xxx time/zones, 3xxx Hijri, 4xxx prayer/regions, 5xxx events, 6xxx config, 7xxx security/session, 8xxx legacy import and custom content, 9xxx log/diagnostics). The test pins the whole code-to-number table.
  - **Wording:** titles and hints contain no digits, no Latin letters, pass `common::isWallText`, and carry none of the old-app hints about ".bak" or "defaults restored".
  - **Coverage:** includes the 13 legacy-import notice codes and the codes of 3A/3B/3C as committed.
- **core/diagnostics:** `exportDiagnostics` writes a plain folder `mithnah-diagnostics-YYYYMMDD-HHMMSS[-N]/` named from the OS wall clock. It holds redacted `logs/*.log`, `config.json` without sensitive keys, `system.txt` and `README.txt`. If the config is not valid JSON, only a redacted text copy (`config-unreadable.txt`) is written.
- **Files written (mine only):**
  - `/home/ali/work/mithnah/core/log/{CMakeLists.txt,logger.h,logger.cpp,redact.h,redact.cpp}`
  - `/home/ali/work/mithnah/core/errors/{CMakeLists.txt,catalogue.h,catalogue.cpp,messages_ar.cpp}`
  - `/home/ali/work/mithnah/core/diagnostics/{CMakeLists.txt,export.h,export.cpp}`
  - `/home/ali/work/mithnah/tests/unit/log/{CMakeLists.txt,test_log_redact.cpp,test_log_logger.cpp}`
  - `/home/ali/work/mithnah/tests/unit/errors/{CMakeLists.txt,test_errors_catalogue.cpp}`
  - `/home/ali/work/mithnah/tests/unit/diagnostics/{CMakeLists.txt,test_diagnostics_export.cpp}`
- **Commits, local only:** `42c8193` (feature), `dad0936` (ASan test fix), `53b0d75` (pair-code field, explicit numbers, notice exemption removed).

### Facts verified vs assumed
- **Verified (Linux, final commit, Release and ASan, 3 zones):** everything in the Status table except Windows.
- **Verified in a separate dry run:** before 3A/3B/3C committed, I ran the catalogue test against the live working tree (96 files, 114 codes) and every code already had an entry. A later real code, `session.invalid`, was covered the same way. The scan directory can be overridden with `MITHNAH_CORE_SCAN_DIR` and the code list printed with `MITHNAH_LIST_CODES=1`.
- **Not verified:**
  - Anything on Windows/MinGW 8.1, including rename and truncate behaviour under antivirus locks and `QStorageInfo`.
  - The `diagnostics.write_failed` path and the removal of a partial folder. I found no way to force a write failure after the folder exists, as root in docker.
  - The logger's short-write (disk full) path.
  - Console silence: the Qt-routing test checks the lines reach the log, but nothing asserts that nothing is printed to stderr.
  - The scanner cannot see codes forwarded at run time (`memory_file_ops.cpp` passes injected codes through) or built in forms other than `"area." + x`.
- **Assumed:** the Arabic wording was written by me and has not been reviewed by a native speaker or by the owner.

### Open items for the director
1. **Who owns catalogue entries from now on.** Any new code in core/ turns `test_errors_catalogue` red until a row is added to `core/errors/messages_ar.cpp` and the pinned table in the test. `core/security` and `core/session` had uncommitted edits when I last looked.
2. **Support number scheme.** I chose 4-digit numbers allocated by area, so a number can be read out over the phone. Please confirm this. For Phase 4: the number is Latin digits inside right-to-left text, so it needs an LTR isolate.
3. **1 MB means 1 MiB** (1,048,576 bytes), so the log folder holds at most 5 MiB.
4. **No use of core/storage in the logger or the export.** The logger is plain append, as the order allows. The export avoids it on purpose, because it would leave `.tmp` and `.last-good` files on the USB stick.
5. **Over-redaction.**
   - Any 4-8 digits after the bare word "code" are removed ("error code 1224" included), and any 32+ hex run is removed, including pack hashes. Log a short prefix instead.
   - Any 40+ character run of letters, hyphens and underscores that mixes upper and lower case is also removed, so long hyphenated names can be over-redacted.
6. **Notices in the catalogue.** I wrote entries for 3C's 13 notice codes, so the catalogue is the single place for their Arabic text. 3C should use them or say otherwise.
7. **Scratchpad collision.** I briefly overwrote `build.sh` and `mkexport.sh` in the shared scratchpad before moving to my own `w3d/` subdirectory. Another worker may have seen a broken or missing script for a short time.
8. **Delivery:** nothing pushed. The main session needs to push `42c8193`, `dad0936` and `53b0d75` and run Windows CI.