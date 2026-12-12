# Critical review B: 6A launcher + 6B update packages

## Status: PARTIAL (one blocking defect, one ruling needed before Phase 7)
Reviewed at `dd3dab2`. Launcher, `core/update`, `tools/update` and their tests are unchanged since the handbacks, except for the `ecf7c0d` test fix. The repo was not modified.

| Check | Result |
|---|---|
| Launcher and update ctest (9 tests) | PASS 9/9 |
| Same 9 under ASan | PASS, no sanitizer reports |
| `test_update*` in UTC, Asia/Baghdad, America/New_York | PASS 6/6 each |
| Windows CI run 48999121258: launcher tests and `launcher_integration` (real launcher, MinGW 8.1) | PASS (4/4 tests, `RESULT: PASS (0 failed)`) |
| Same run: `test_update_download` | **FAIL**, 2 of 28 checks, WinINet rows. This is a test defect. The fix `ecf7c0d` has not been proven on Windows: run 49005566150 stopped at the W2 step, before ctest |
| My probes | **FAIL in 6 tests**, described below |

## Blocking

**B1. One late wake during an update trial disables rollback and hang detection, and the launcher spins.** `launcher/core/supervisor.cpp:162-168`
- **Cause:** when a wait returns more than 5 s late and a heartbeat has been seen, only `lastBeat` is reset. `trialDeadline = start + trialMs` (line 109) stays in the past. Every later wait returns at once, counts as "oversleep" again, and never reaches `killApp()` on line 170.
- **Scenario:** a weak PC starts a new version cold. That version beats but never reports healthy, or hangs after its first beat. The launcher thread is starved past the 60 s mark by more than 5 s.
- **Probe (real Supervisor and UpdateApplier, my scripted host):**
```
control on time / 3 s late:    kills=1 spins=0       app=1.0.0 (rolled back)
6 s late, app beating:         kills=0 spins=534001  oversleep_log_lines=534002 app=1.1.0  (10 simulated min)
6 s late, hung after 1st beat: kills=0 spins=534001  app=1.1.0
```
- **Cost:** each spin also writes a line to `launcher.log`, so it burns CPU and disk even when the version is good but slow.
- **Why tests missed it:** the suspend test (`test_launcher_supervisor.cpp:283`) only covers a non-trial run.
- **Fix:** also restart the trial window when `trialOpen`, and bound how often that can happen.

## Important, not blocking

**I1. A rollback blocked at its second rename leaves the wall dark.** `launcher/core/update_applier.cpp:311-315`
- `app → app.failed` succeeds. If `app.old → app` then stays blocked, there is no undo. The swap has one at line 248.
- Probe with a 1 h block: `starts=1 refused_starts=19 app exists=0 app.failed=1.1.0 app.old=1.0.0`.
- This contradicts the README ("the wall must not stay dark"). It also differs from 6A open item 5, which says the failed version would be started.
- It recovers once the block clears. Backoff grows to 300 s between tries.

**I2. The quiet-time policy does not cover launcher starts (ruling needed).** `update_applier.cpp:121`
- Any launcher start applies whatever is in `staging\`: crash restart, weekly restart (exit 76), logon.
- `quiet_time.h:8-11` and `core/update/README.md:55` promise that the prayer margins apply to every trigger, "including next start".
- The launcher applies before the app runs, so the `AtStartup` check comes too late. A crash during the adhan with an update staged triggers a full copy and re-hash on a dark wall.
- Options: accept it and correct the docs, or have the app arm the staged update (for example with a marker file).

**I3. Two spellings of one directory pass 6B but can never be applied on Windows.** `core/update/manifest.cpp:108` and `:132`, `launcher/core/formats.cpp:133`
- `Plugins/a.dll` plus `plugins/b.dll`: 6B accepts it. On my case-insensitive fake file system the launcher then fails three builds (`build.io: file set ... differs`) and rejects it. It is not marked bad, so it can be staged again.
- Needs a signed package built on a case-sensitive file system. `mup.py scan_tree` has the same gap.
- Fix: compare every directory prefix for exact case.

**I4. The launcher does not order versions.** `update_applier.cpp:170` (equality only)
- A complete staged 0.9.0 replaced 1.0.0 in my probe. 6B blocks this at staging, and the installer removes `update\`.
- The installer ignores a failed removal of `update\` (`packaging/nsis/mithnah.nsi`, the last `RemoveTree` before `SetOutPath`). An old full package could then downgrade a fresh install.

## Minor
- **Confirm blocked three times:** if deleting the journal fails at three separate confirms, a healthy version is rolled back, marked bad, and the old snapshot is restored (`update_applier.cpp:288`). Unlikely, because the journal writes must succeed meanwhile.
- **Settings lost during a half-finished rollback:** the snapshot is marked used only after all files are restored. If the old version runs between those steps, its settings are overwritten on resume. Seen in 245 of 60,000 random chains, but my model starts the old version after one failure; the real supervisor needs four in a row.
- **Wrong comment in `launcher/core/formats.cpp` (`isReservedDeviceName`):** it says `CON .txt` is refused anyway. The launcher accepts it, and also `CONIN$`, `COM¹.txt` and `MITHNA~1.EXE`. 6B refuses all of them first, so this is defence in depth only.
- **Long paths:** `launcher/win/util.cpp` `toWin` adds no `\\?\` prefix. A 200-byte path under a long user folder can exceed 260 characters and end in `build.io`. From reading, not run.
- **Rejected updates can loop nightly:** `build.io` is not marked bad. Phase 7 should read `last-result.txt` before staging the same version again.
- **Release keys:** `release.yml` checks only the key format and would accept a committed test key as production.

## Claims, 6A
| Claim | Verdict |
|---|---|
| Fault injection at every step | **CONFIRMED** for single faults and double cuts. My additions: 60,000 chains of 1-6 faults, 310 persistent-failure runs, 123 damaged-journal runs. `app\` or `app.old\` was complete after every operation in the random chains. Exceptions: I1 and the two Minor rollback items |
| Hang detection, backoff, trial, stop | **REFUTED in part** (B1); the rest is confirmed |
| Blocked update no longer keeps the wall dark | **CONFIRMED** for build and swap, **REFUTED** for rollback (I1) |
| Stop request, snapshot retake, confirm order, staging deletion | **CONFIRMED**, code and tests; s8b took 5.0 s on real Windows |
| Wine 31/31 | Not rerun; the same scenario script passed on Windows CI |
| MinGW 8.1 build and Windows integration "NOT RUN" | Now **RUN and PASS** |
| Splash ≤ 1.5 s cold | **UNCERTAIN**. CI logged 18 ms, not a proven cold start; the cold-start steps did not run |
| Windows shutdown counts as a quit | **UNCERTAIN**. Sensible by reading, no test. If the shutdown is cancelled, the launcher has already exited |

## Claims, 6B
| Claim | Verdict |
|---|---|
| Staging layout agrees with 6A | **CONFIRMED**: formats match; round trip and Windows s5-s7 pass; exception I3 |
| Ed25519 | **CONFIRMED**: 3 RFC 8032 vectors verify; 1,536 single-bit flips, the S+L form and wrong lengths are all refused; a default build trusts no key |
| Path traversal | **CONFIRMED**: 24 own hostile paths refused (device names, `aux.d/`, trailing dot or space, 8.3, ADS, `\\?\`, surrogates, NUL). A forged `../` in a zip local header does not escape |
| Case collisions | **CONFIRMED** for files, Unicode case and file versus directory; **REFUTED** for directory case (I3) |
| Tampering | **CONFIRMED**: 683 byte corruptions and 683 truncations, none gave wrong content |
| Downgrade, wrong base, bad version | **CONFIRMED**, including 1.9.0 against 1.10.0 and a CRLF `bad-versions.txt` |
| Resume | **CONFIRMED** on Linux: 20,000 fuzzed targets, 0 wrong files, 0 stuck. On Windows 26 of 28 checks passed; the 2 failures were files shared between transports |
| Quiet-time function | **CONFIRMED**: 12,960 cases match my own oracle; see I2 for how it is applied |
| Only test keys in the repo | **CONFIRMED**: the only seeds in any ref's history are test-key-a and -b (`6c39963`). No other `.key`, `.pem` or `.pfx` files |
| Red gate `test_errors_catalogue` | Now **PASS** at `dd3dab2` |
| Vendored files identical to upstream | **UNCERTAIN**: not downloaded again |

## Not checked
- Real power cuts, antivirus locks and NTFS ordering. B1 and I1 were shown with fakes, not the real `launcher.exe`.
- WinINet over real HTTPS, proxies, or TLS 1.2 on Windows 7.
- The authors' red runs and guard-removal results; Wine was not rerun.
- USB scan on real drives.

## Open items for the director
1. Fix B1 before release; I suggest I1 and I3 in the same round.
2. Rule on I2 before Phase 7 wiring.
3. Re-run Windows CI to prove `ecf7c0d`.
4. **Possible damage to another agent's files.** The scratchpad turned out to be shared. Before I noticed, I ran `rm -rf` on `/tmp/claude-1000/s/303728979244/scratchpad/x` and wrote `run.sh`, `out.txt`, `e`, `win1.log` and `win2.log` there. I did not check whether `x` or those names already existed, so another agent may have lost files with those names.

## Files written (none in the repo)
All under `/tmp/claude-1000/s/303728979244/scratchpad/critB-6ab/`. The probes can be turned into regression tests:
- `src/tests/unit/launcher/test_zz_launcher_probe.cpp`
- `src/tests/unit/update/test_zz_update_probe.cpp`
