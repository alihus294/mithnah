## Review of F2-CI and 3D against PHASE3-ORDERS.md (read-only)

I found no blocking defect in F2-CI or 3D. Nothing here ran on Windows, PowerShell 5.1, MinGW or GitHub CI, so Windows and CI results are untested. Every verdict below comes from a re-run or mutation test of mine at HEAD `53b0d75`, done on `git archive` exports (the repo was not touched).

### F2-CI

| Check | Verdict | Evidence |
|---|---|---|
| Cold-start self-test | CONFIRMED | `pwsh -File tools/ci/test/coldstart.tests.ps1` on local pwsh 7.6.9 and in `mcr.microsoft.com/powershell:latest` docker. Both end `coldstart self-test: all assertions passed`. |
| Cold-start gate cannot pass vacuously (stubbed layer) | CONFIRMED | I applied 7 mutants to `coldstart.ps1` and each made the self-test fail: null standby counted as shrank, shrink check off, purge status ignored, cold-vs-warm ratio check off, unpainted-run fail off, `all_runs_painted` forced true, `-Gate` never exiting 1. |
| Cold-start gate on the real Windows layer | UNCERTAIN | `coldstart-win.ps1` (`NtSetSystemInformation`, performance counters) is untested anywhere. A real runner may well land on `cold_not_achieved`, which is a warning, not a failure, by design under ruling 15. |
| CI step order | CONFIRMED | `ci.yml` parses. Windows job order is: Footprint, W3 installed, uninstall, Summary, 5.1 self-test, cold measurement (`timeout-minutes: 20`), gate, upload installer, upload evidence. Cold steps use `!cancelled()` plus a `hashFiles` guard, so they cannot skip W1, W3, the installer or the footprint step. A crashed or timed-out measurement leaves no `coldstart.json`, and the gate then prints FAIL and exits 1. |
| Requirements hash pinning | CONFIRMED | 7 packages, all with `--hash=sha256:<64 hex>`. `pip install --require-hashes --only-binary :all:` into a clean venv succeeded. `pip download` for win_amd64 cp312 succeeded. A corrupted hash gave "Expected ... Got ...". |
| Ruling 14 and hygiene | CONFIRMED | `hygiene.tests.sh` ends `hygiene self-test: all cases passed`; `hygiene.sh` prints `hygiene OK`. No `GuiPrivate` under `app/`, `core/` or `launcher/`. Only `tests/unit/CMakeLists.txt:10` (the font probe) still links it, which is allowed. The `time(` clock regex no longer matches `.time(` or `->time(`. |
| Ruling 11 | CONFIRMED | `validate.py ... --check-reviews --auto-content ...` ends `OK`. Of the 17 deck references in `auto-content.json`, `validate.py` checks 17: `eventToDeck`, `weekdayFallback` and `rules.ramadan.deck`. Mutants that dropped the missing-id error, the category check, or `weekdayFallback` each failed a test. |
| Ruling 12: glyph gate | CONFIRMED | `glyph_coverage.py` with `--engine fonttools` and `--engine builtin` both print `glyph coverage: PASS`. `check_glyphs` mutant (skipping visible-deck check) is caught by a test. |
| Ruling 12: decorative-line drop and auto-hide | CONFIRMED | `migrate.py --check`: 560 decks, 0 differ. `tests/content`: `Ran 77 tests ... OK`. `pack.py check`: determinism and round trip PASS. Mutants that disabled the drop, never exempted the first slide, or ignored glyph auto-hide each failed tests. The real corpus has no decorative-only lines, so the drop is proven only by synthetic tests. `samat` (U+2735 ×2) is hidden and logged. |

Non-blocking points on F2-CI:
- **samat hide reason.** `samat` is hidden for a missing glyph, but `pack.py` and `autohide.py` index it as `incomplete`. The index reports `hidden by reason: {'incomplete': 5, ...}`. The only mention is a comment in `tests/content/test_autohide.py`; the F2-CI report does not list it as an open item.
- **Wrong hash count in the report.** The report says 42 `--hash` lines, but there are 37.
- **Gate options.** The gate passes if only one uncapped leg's purge is proven, and capped legs are not gated. Both match ruling 15's wording as written.
- **Thresholds from JSON.** `-Gate` takes its thresholds from the stored JSON. That is fine because the JSON is produced in the same job.

### 3D

| Check | Verdict | Evidence |
|---|---|---|
| Release, 3 TZ, HEAD export | CONFIRMED | Under TZ=UTC, Asia/Baghdad and America/New_York: `100% tests passed, 0 tests failed out of 42`. |
| ASan+UBSan (subset) | CONFIRMED for 4 targets only | ASan and UBSan build of `test_log_logger`, `test_log_redact`, `test_errors_catalogue` and `test_diagnostics_export`: 4/4 pass in each of the 3 zones. I did not run the full 42-test ASan suite. |
| Rotation test has teeth | CONFIRMED | Mutants "never rotate" and "don't delete the oldest" fail `test_log_logger`. Defaults are 1 MiB × 5 files. |
| Redaction tests have teeth | CONFIRMED | Disabling any one of hex, base64url, `#p=` fragment, Bearer, key=value or word+digits fails `test_log_redact`. Dropping `pin` from the key list fails both `test_log_redact` and `test_diagnostics_export`. Skipping redaction in the logger, or skipping control-character escape, fails `test_log_logger`. Removing the 8 KiB line cap also fails. |
| Redaction of the bare pairing-code field | UNCERTAIN | My mutant for it did not compile (unused parameter under `-Werror`), so the result I saw was a stale binary. I have no valid evidence for this mutant. A direct probe shows `{"code":"482913"}` is redacted. |
| Diagnostics tests have teeth | CONFIRMED | Copying `*` instead of `*.log`, not redacting logs, keeping sensitive config keys, not redacting config strings, and not redacting the unreadable-config text each fail `test_diagnostics_export`. |
| Catalogue gate has teeth | CONFIRMED | A duplicated support number, a renamed code, and a digit in a title each fail `test_errors_catalogue`. A separate grep of all `"area.reason"` literals in `core/` finds no code without an entry. The remaining misses are non-codes: file names, `mithnah.*` log categories, `location.*` field paths, `auth.pair` and a doc example. |

Defects in 3D, none blocking:
1. **Escaped JSON is not redacted** (`core/log/redact.cpp:30-34`, `keyValueRe`; latent, because nothing is wired yet).
   - **Failing inputs:** `{\"pin\":\"1234\"}` and `"{\"payload\":{\"code\":\"482913\"}}"` pass through unchanged. `QMap(("pin", "1234"))` and `pin%3D1234` also pass through. `pw=`, `pass:`, `otp=` and cookies are not treated as secret.
   - **Why it matters:** this is the shape `qDebug() << jsonString` produces, and `installQtMessageHandler` routes `qDebug` into the log. Once Phase 5 logs frames or PINs that way, the pairing code or PIN would reach `mithnah.log` and the diagnostics export in clear text.
   - **Fix before wiring:** tolerate `\"` in the separator and add a test for it.
2. **False positive on the support number** (`core/log/redact.cpp:44`). The bare word `code` or `رمز` followed by 4-8 digits is redacted, so `support code 1004` becomes `support code [redacted]`. `رمز الدعم 1004` is not redacted. This is a logging inconvenience, not a leak.
3. **Torn-write comment is wrong** (`core/log/logger.cpp`, `writeLineLocked`, short-write branch). The comment says the torn line is ended, but no newline is written. After a short write and reopen, the next line is appended to the partial one, giving one garbled line.
4. **Unsafe pointer lifetime** (`core/log/logger.cpp`, `qtHandler` and `g_logger`). `removeQtMessageHandler` does not wait for a handler already running on another thread, so a `Logger` destroyed right after could be used after free.
5. **Not wired in yet.** No code in `app/`, `launcher/` or `remote/` uses the logger, catalogue or diagnostics export.

### Not checked
- Windows, MinGW 8.1 and the GitHub Actions run (`ci.yml`, W1/W3, installer, footprint thresholds, `footprint.json`).
- Windows PowerShell 5.1 behaviour (the CI step is the first real 5.1 run).
- The real standby purge on a runner.
- The full 42-test ASan suite (I ran 4 targets).
- That the commits are still unpushed.
- The 3A, 3B, 3C and F2-core logic.
- Windows file-locking behaviour of log rotation and of the diagnostics export reading the open log.