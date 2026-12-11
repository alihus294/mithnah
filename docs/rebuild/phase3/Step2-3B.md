## Work order 3B (secrets, PIN, session): report

3B is built and every check named in the order passes on Linux. On a clean `git archive` of my final commit `e1ec246` (which sits on top of 3A, 3C and 3D), the Release and ASan+UBSan suites both pass in all three time zones. The Windows build has not been compiled or run; it stays unverified until Windows CI. I committed locally (`129915a`, `e1ec246`) and did not push: the main session needs to push and run Windows CI.

### Status
| Check | Result |
|---|---|
| PBKDF2-HMAC-SHA256 against published vectors (RFC 7914 section 11, both 64-byte vectors) plus 7 cases from Python `hashlib` (multi-block, NUL bytes, password over 64 bytes, 120k iterations) | PASS |
| No secret in config, logs or signal payloads; config export | PASS, except config export: no such function exists yet, so it is not tested |
| Lockout survives a restart and a clock rollback | PASS |
| Session: stale, missing deck, corrupt (plus future-dated, newer schema, page clamp, 2 s throttle) | PASS |
| PBKDF2 at 120,000 iterations, local time | Measured: mean 185.3–186.3 ms over 3 runs, x86-64 Release on a Ryzen 5 5600H. This is not the i686 target. No CI or Windows number yet |
| Release, full suite, TZ=UTC / Asia/Baghdad / America/New_York (clean archive of `e1ec246`) | PASS, 42/42 in each zone, 0 compiler errors or warnings |
| ASan+UBSan, the same three-zone suite and archive | PASS, 42/42 in each zone |
| Red-then-green: 19 deliberate breakages of my code | PASS, every one makes a test fail |
| `tools/ci/hygiene.sh` (clock reads, private headers) | PASS (`hygiene OK`) |
| Windows MinGW build | NOT RUN |

### Evidence
Three-zone output on the `e1ec246` archive, the same in Release and in ASan:
```
=== ctest under TZ=UTC ===
100% tests passed, 0 tests failed out of 42
=== ctest under TZ=Asia/Baghdad ===
100% tests passed, 0 tests failed out of 42
=== ctest under TZ=America/New_York ===
100% tests passed, 0 tests failed out of 42
```

Other test output:
```
event=pbkdf2.timing iterations=120000 runs=3 mean_ms=186.3
event=pin.power_cut correct=0 states_checked=484
event=pin.power_cut correct=1 states_checked=941
event=no_leak secrets=91 log_lines=29 outputs=40 files=2
event=no_leak_disk secrets=76 files=9 outputs=13
```
- **Power-cut test:** it cuts the power after every step of one PIN attempt and reboots into every disk state the cut can leave. The store always loads. Whenever the PIN was actually checked, the counted failure was already on disk.
- **No-leak scan, in memory:** a full scenario with every log category on. It searches log lines, every signal payload, every `PinResult` and error, every device record and every non-secret file.
- **No-leak scan, on disk:** the same kind of scenario in a real temporary folder with ConfigStore (`config.json` and backups), the 3D logger and the 3D diagnostics export to a "USB" folder. It searches every file except `secrets.json` and its storage siblings.
- **What both scans look for:** the PINs, the salt, the PIN hash, each device token (text and raw bytes) and each token hash. Each one is searched as raw bytes, hex (both cases), base64 and base64url.

**One real red-then-green on the fix round.** The reviewer predicted that the last-good copy could lag one change behind. Before the fix, the new test failed: `secrets.json` was set to a PIN, the main file was corrupted, and the reload read `source=last_good pin_set=false`, so settings would have opened without a PIN. It passes after `e1ec246`.

**Breakages run against the final code** (each one is caught):
- M1, no rollback guard: `rollbackKeepsLockout`, `lockoutSurvivesRestartAndClockRollback`.
- M2, no lockout check: 3 lockout tests.
- M3, token hash in a log line: `secret leaked: ...`.
- M4, failure counted after the check instead of before: `powerCut...(wrong) 'n == 3' (cut 0: guess lost, n=2)`.
- M5, a corrupt file means "no PIN": `deletingSecretsIsTheOnlyWayToNoPin` and the tamper rows.
- M6, `QChar::isDigit` accepted: the Arabic-Indic, extended Arabic-Indic and fullwidth rows.
- M7, no future-date check on the session: `fromTheFuture`.
- M8, no page clamp: `pageClamped`.
- M9, lenient token decode: `decodeIsStrict`.
- M10, last-seen written on every resume: the coarse-write test.
- M11, PIN change without the current PIN: `setChangeClear`.
- M12, the throttle drops the last update: `resumeFresh` and others.
- M13, the "is a PIN set" query counts an attempt: `isPinSetIsNeverAnAttempt`.
- M14, PBKDF2 computes only one block: the RFC vectors.
- M15, expired devices still accepted: `slidingExpiry`, `limitOfEight...`.
- M16, device limit off: `limitOfEight...`.
- M17, token hash in a signal payload: both no-leak tests.
- M18, token in an error message: the on-disk no-leak test.
- M19, no last-good rotation: `lastGoodAlwaysHoldsTheCurrentState`.

The runner now stops if a mutated build fails. In an earlier run one mutation (M15) did not compile and stale binaries ran; that one was fixed and re-run.

**Not covered by any test:** the constant-time compares (`constantTimeEquals`, and the device lookup that checks every record with no early exit) are verified by reading the code only. A plain `==` would pass every test.

**The schema fix is by inspection only.** I found no case that fails before the change: GCC's `-fsanitize=undefined` does not include the float-cast-overflow check. The new rows assert the intended verdicts.

### What was built
- **`core/security/pbkdf2`**: PBKDF2 on `QMessageAuthenticationCode` and the constant-time compare.
- **`random_source`**: all secret randomness comes from `QRandomGenerator::system()->fillRange`. In the Qt 5.15.2 source (`src/corelib/global/qrandom.cpp`, `SystemGenerator::generate` / `fillBuffer`, tag v5.15.2) the Windows path is:
  - RDSEED/RDRAND first, if the CPU has them and Qt's self-test in `qsimd.cpp` passes;
  - then RtlGenRandom, imported as `advapi32!SystemFunction036`;
  - then `rand_s` if that fails.

  That is what the source says; the Windows runtime behaviour is not verified.
- **`pin`**: 4–8 ASCII digits only; each hash stores its iteration count (120,000 for new PINs). On read the count must be between 1 and 2,000,000, so a tampered file cannot hang the main thread.
- **`rate_limit`**: 5 failures per 15 minutes. If the clock goes back, the failures are re-anchored to the new time and that is saved, so a lockout runs a full 15 minutes from when the rollback is seen: never shorter, and not until the old time comes back round.
- **`device_tokens`**: a token is 32 random bytes sent as 43 characters of base64url. Decoding is strict. The file stores the SHA-256 of the raw 32 bytes, plus a random `d_<16 hex>` id. Limit 8 devices, 90-day sliding expiry. The stored last-seen time never moves backwards, and it is written to disk at most about once a day.
- **`secrets_store`**:
  - It is the only owner of `secrets.json` and writes it through `core/storage`. It is a QObject; its signals carry no secret.
  - PIN gates are synchronous. Each attempt is saved to disk before PBKDF2 runs.
  - The "is a PIN set" query is never counted as an attempt. Changing or clearing the PIN needs the current one.
  - Only a missing file means "no PIN". A corrupt, unreadable or newer-version file makes the store unavailable, and every gate is denied.
  - Every change to the PIN or the device list is written twice (a `seq` counter makes the bytes differ), so the last-good copy always holds the current state.
- **`core/session/session_store`**:
  - At most one write per 2 s; `flushIfDue()`, `msUntilFlushDue()` and `flush()` are for the app's timer, so the last update in a window is never lost.
  - It resumes only if the last update is under 30 minutes old and not in the future, by the injected clock.
  - The deck must still exist, checked through a lookup the app supplies, and the page is clamped.
  - `resume()` also returns why it did not resume, for the log.
- **Error codes** (3D has already catalogued all of them): `security.pin_format`, `pin_wrong`, `pin_locked`, `pin_not_set`, `unavailable`, `read_only`, `storage`, `internal`, `device_limit`, `device_name`, `device_unknown`, `auth_failed`, and `session.invalid`.

### Files written (all mine, committed in `129915a` and `e1ec246`)
- /home/ali/work/mithnah/core/security/{CMakeLists.txt, pbkdf2.h, pbkdf2.cpp, random_source.h, random_source.cpp, pin.h, pin.cpp, rate_limit.h, rate_limit.cpp, device_tokens.h, device_tokens.cpp, secrets_store.h, secrets_store.cpp}
- /home/ali/work/mithnah/core/session/{CMakeLists.txt, session_store.h, session_store.cpp}
- /home/ali/work/mithnah/tests/unit/security/{CMakeLists.txt, test_random.h, test_security_pbkdf2.cpp, test_security_pin.cpp, test_security_rate_limit.cpp, test_security_device_tokens.cpp, test_security_secrets_store.cpp, test_security_no_leak.cpp}
- /home/ali/work/mithnah/tests/unit/session/{CMakeLists.txt, test_session_store.cpp}

### Facts verified vs assumed
**Verified:**
- RFC 7914 vectors (fetched from rfc-editor.org) match my code and Python `hashlib`.
- The Qt 5.15.2 `qrandom.cpp` path, read in the source at tag v5.15.2.
- All Linux test results above, on a clean archive of the commit.

**Assumed or not verified:**
- That the code compiles under MinGW 8.1 / i686.
- That `SystemFunction036` behaves on Win7 as the source implies.
- The i686 PBKDF2 time. On a weak wall PC it could be about 1 s or more per attempt, and it runs on the main thread.
- The effect of an attempt (PBKDF2 plus two durable writes) on the tick-lateness gate under the 10% CPU cap; not measured.

### Open items for the director
1. **Number mismatch.** The work order says 90 days and 8 devices. `remote/protocol/README.md` still says 180 days and 16 devices, marked [P]. I followed the work order and did not edit the README.
2. **Iteration count.** Measure 120k on i686 Windows CI: run `ctest -V -R test_security_pbkdf2` (passing tests hide their output). Lower the count or move verification off the main thread if it is too slow.
3. **No way out of an unavailable store.** A corrupt-with-no-good-copy or newer-version `secrets.json` denies all PIN gates and pairing until the USB forgotten-PIN reset exists. I deliberately added no reset API without a gate.
4. **Lockout choices.**
   - Moving the clock forward ends a lockout early; that cannot be defended through `Clock`.
   - A malformed or empty PIN passed to `authorize()` counts as a failed attempt; this is on purpose.
   - A corrupt main file can fall back to an attempt log one attempt shorter, because the count is written only once per attempt.
5. **Config export.** 3A has no config export function. When one lands, it must be added to `test_security_no_leak`.
6. **Shared scratchpad.** The scratchpad directory is shared with other sessions. Before I noticed, I removed top-level `scratchpad/src`, `scratchpad/b` and `scratchpad/brel` (the build directories were mine; `src` may have belonged to another session). All my work since then is under `/tmp/claude-1000/s/303728979244/scratchpad/w3b/`.
7. **Earlier red run, now fixed.** An ASan run of `129915a` on top of 3C and 3D failed `test_legacy_import_golden` (global-buffer-overflow) and `test_log_logger` (use-after-free in its own test). The 3D one was fixed in `dad0936` and the run on `e1ec246` is green; I did not check what fixed the 3C one.