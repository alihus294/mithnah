## Critical review B: 3B (secrets, PIN, session) and 3C (legacy import, custom content)

I found no blocking defects. My own rebuild of HEAD `53b0d75` passes 42/42 tests in all three time zones (Release only). The refuter pass found no path by which a PIN, PIN hash, salt, device token or token hash leaves `secrets.json` in the current code. Below are 9 non-blocking findings and 5 open items.

### Status
| Check | Result |
|---|---|
| Release build plus full ctest on a clean `git archive` of `53b0d75`, TZ=UTC / Asia/Baghdad / America/New_York | PASS, 42/42 in each zone |
| ASan+UBSan | NOT RUN by me. I am relying on the 3B/3C/3D reports |
| PBKDF2 vectors, checked independently in Python `hashlib` | PASS |
| Constant-time compare | CONFIRMED by reading the code. No test covers it |
| Fail-closed paths | CONFIRMED by reading the code |
| Lockout persists across restart and clock rollback | CONFIRMED by code and test |
| Token lifecycle | CONFIRMED |
| Refuter: no secret leaves `secrets.json` | No leak found (refuted=false). Evidence below |
| 3C mapping fidelity against old `config.js` | CONFIRMED with small edge-case divergences |
| Custom store limits, never-truncate, import of old formats | CONFIRMED |
| Windows/MinGW | NOT RUN |

### Evidence (real output)
```
== UTC
100% tests passed, 0 tests failed out of 42
== Asia/Baghdad
100% tests passed, 0 tests failed out of 42
== America/New_York
100% tests passed, 0 tests failed out of 42
QINFO  : TestSecurityPbkdf2::timing120k() event=pbkdf2.timing iterations=120000 runs=3 mean_ms=232.0
```
- The timing is 232 ms mean, x86-64 Release, in docker on this 12-core Ubuntu host. The 3B report gave 185–186 ms. Neither number is from the i686 target.
- My first build attempt is invalid and should be ignored. The archive extracted only partly into a stale, unwritable scratch folder, so that build had only 19 tests. The valid run is in `/tmp/claude-1000/s/303728979244/scratchpad/revB3_1300657/` and its log is `/tmp/claude-1000/s/303728979244/scratchpad/revB3_1300657.log`.

**PBKDF2 vectors.** Python output matches the test file byte for byte:
- `55ac046e…d3a19783` (passwd/salt/1/64)
- `4ddcd8f6…97f33c8d` (Password/NaCl/80000/64)
- `c5e478d5…aa98134a` (password/salt/4096/32)

### 3B claims
- **PBKDF2 is correct, including multi-block output.** CONFIRMED.
  - `core/security/pbkdf2.cpp:7-36` uses a big-endian block counter, U1 = PRF(S‖INT(i)), and XORs every iteration into T.
  - Iterations and key length below 1 return empty, and `makePinHash` bounds the count.
- **Constant-time compare.** CONFIRMED by reading only.
  - `pbkdf2.cpp:38-46` ORs the XOR of every byte and returns early only on a length mismatch (the lengths are fixed).
  - `device_tokens.cpp:64-74` checks every record with no early exit, and hashes a dummy value for a malformed token.
  - No test would catch a plain `==`.
- **Randomness on Win7.** UNCERTAIN.
  - The code is `QRandomGenerator::system()->fillRange` (`random_source.cpp:16-21`).
  - I did not check the Qt 5.15.2 `qrandom.cpp` path (RDRAND, then RtlGenRandom, then rand_s) or the broken-RDRAND self-test in `qsimd.cpp`.
  - A failing RNG that repeats tokens fails safe: duplicate token hashes make `judge()` return Corrupt, so `writeDurable` refuses the write (`secrets_store.cpp:139`).
  - `systemRandom()` has no production caller yet, so app wiring is unverified.
- **Fail closed.** CONFIRMED.
  - Only `kErrNotFound` on both main and last-good means "no PIN" (`secrets_store.cpp:192`; `atomic_file.cpp:113-153`).
  - Corrupt with no intact copy is Broken. A newer schema is read-only and Broken. A transient error is Retryable (`:200-209`).
  - Every gate calls `ensureLoaded()` first.
  - Deleting only the main file falls back to last-good.
  - The schema, iterations and ms values are range-checked before any float-to-int cast (`:79`, `:101`, `:37`).
- **The "is a PIN set" query is never an attempt.** CONFIRMED: `pinState()` at `:264-267` only reads.
- **Change and clear need the current PIN.** CONFIRMED: `:329-332` and `:349-350` go through the counted `attempt()`.
- **Each attempt is counted and saved before PBKDF2 runs.** CONFIRMED: `:292-299`. A failed save denies the attempt with `kErrStorage`.
- **Lockout survives restart and clock rollback.** CONFIRMED.
  - `rate_limit.cpp:7-18` pulls future instants back to now.
  - `secrets_store.cpp:283-285` saves that re-anchoring even while locked.
  - The tests `lockoutSurvivesRestartAndClockRollback` and `rollbackKeepsLockout` pass.
  - Moving the clock forward does shorten a lockout. The file comment accepts this.
- **Token lifecycle.** CONFIRMED.
  - Tokens are 32 bytes, decoding is strict (length, alphabet, re-encode check), and only SHA-256 is stored.
  - Limit 8 after expired devices are pruned; 90-day sliding expiry; last-seen never moves back and is written at most about once a day (`:437-443`).
  - Revoke is saved with the double write. An expired device is refused even when the prune cannot be saved (`:425-429`).
- **Session.** CONFIRMED.
  - Stale is ≥30 min, a future timestamp is refused, the deck must exist, and the page is clamped (`session_store.cpp:119-146`).
  - Writes are throttled to one per 2 s, and a clock rollback does not stall them (`:84-91`).
- **Config export is untested because it does not exist.** CONFIRMED: there is no export API in `core/config/*.h`.

### Refuter pass: can a secret leave `secrets.json`? No path found (refuted=false)
| Possible path | What the code does |
|---|---|
| Log lines in `secrets_store.cpp` | Only states, counts, storage error codes and device ids. The id is random, `d_` plus 16 hex, and is not a credential |
| Error messages | Contain codes only; the storage message, which includes the path, is not passed on |
| Signals | Carry a bool, nothing, or a device id |
| `PinResult`, `DeviceInfo` | Carry no hash (`publicInfo`) |
| Config (3A schema, 3C mapping) | Has no PIN or token fields. The legacy PIN is reduced to the boolean `settingsPinHashPresent` (`legacy_config.cpp:180-185`) |
| Diagnostics export (`diagnostics/export.cpp`) | Copies only `*.log` files from the log folder and the main config file, sanitised. Never `secrets.json` or its siblings |
| Crash paths | No crash or minidump handler exists in core. The Qt message handler goes through the 3D logger and its redaction |

The one intended exit is the token returned once by `addDevice` in `PairedDevice`. No pairing code or rate-limit secret exists in core yet: the attempt log is not secret, and pairing codes are not implemented.

### Blocking defects
None.

### Non-blocking findings
1. **`core/log/redact.cpp:54,59,183` (redaction is not a safety net for `secrets.json` content).**
   - The salt, PIN hash and `tokenSha256` are stored as standard base64. Most 44-character values contain `+` or `/`, which split the base64url run below 40 characters, and the 24-character salt never reaches 40.
   - The key `hash` and the normalised `tokensha256` are not sensitive keys.
   - If a future change logged a fragment of `secrets.json`, the salt and hash would survive redaction.
   - Today nothing logs that content, so this is defence in depth only.
2. **`secrets_store.cpp:233-241` (last-good can lag one step).**
   - If the second rotation write fails, last-good keeps the previous state.
   - A later corrupt main then falls back to the old state: possibly "no PIN" or a revoked device.
   - This needs two failures and is documented in the code.
3. **`secrets_store.cpp:227-231` (possible main-thread stall).**
   - A Retryable store re-runs `load()`, with storage backoff, on every gate or query call on the main thread.
   - A long antivirus lock could freeze the UI for the length of the backoff on each call.
4. **Lockout can be triggered remotely (design).** One limiter covers every gate. If phones can submit PINs, anyone on the LAN can keep the operator locked out for 15 minutes at a time.
5. **The old scrypt PIN hash stays on disk (`legacy_import`).**
   - `prayer-config.json` is never modified, by rule, so the old hash of a 4–8 digit PIN can be cracked offline.
   - If the operator reuses the old PIN, this exposes the new one too.
   - It never enters an export. The same offline weakness applies to the new PBKDF2 hash; it is inherent to short PINs.
6. **`legacy_config.cpp:90` (invalid UTF-8).** It parses the raw bytes. Node would decode invalid UTF-8 to U+FFFD and accept the file; QJsonDocument may refuse it as `corrupt`. Unlikely, because the old app always wrote valid UTF-8.
7. **Non-object top level (`legacy_config.cpp:95`).** The old `migrate`/`coerce` turned `null` or `[...]` into defaults; the new code refuses with `corrupt`. The result is equivalent: nothing useful is imported either way.
8. **Old custom items cut through an emoji are refused (`custom_store.cpp:103`).**
   - The old app cut text with `slice(0, 200)` and `slice(0, 20000)` in UTF-16 units, which can leave a lone surrogate.
   - The new store refuses such an item on import as `content.item_invalid`, with a per-entry code.
   - It is never silently altered, but the whole item is lost unless the operator re-enters it.
9. **Imam-list duplicates are dropped without a notice (`config_mapping.cpp:203`).** A name that only becomes a duplicate after cleaning is dropped with no notice. The name is still listed once.

### 3C claims
- **Stage 1 reproduces the old `coerce(migrate())`.** CONFIRMED against `src/main/prayer-times/config.js:58-230`.
  - Same rules for: `Number(x)||0`, the forced largeText below v2, and the scrypt regex.
  - Same rules for: the 120/240/200/120 UTF-16 slices, the imam-list 40-entry / 4×16 KB budget, and the clamps.
  - `jsNumber` follows the JS rules for arrays, null, booleans, hex and Infinity; `jsRound` matches `Math.round`, including at -2.5.
  - The golden test against the old app's own output passes.
- **Stage 2 mapping and notices.** CONFIRMED.
  - Adjustments outside ±60 are reset to 0 with a notice. Kiosk lock is forced off with a notice. The PIN is dropped with a notice.
  - Old calendar ids are remapped, the Hijri offset is dropped with a notice, and the zone comes from the nearest city.
  - Notices carry no user text.
  - The text limits match 3A `schema.h:34-47`. `toConfigV3` refuses any field that parseConfig would repair.
- **First run.** CONFIRMED (`first_run.cpp`).
  - It skips when config, last-good or `corrupt-1` exists.
  - It reads only; a transient error is retried and then reported as `legacy_import.transient`.
- **Custom store.** CONFIRMED.
  - Limits: id 80, title 200, source 120, body 20,000, 100 items per tab, 5 MB import.
  - A full tab refuses rather than evicting (`:231`, `:337`). Nothing is ever truncated.
  - A tab that is not an array refuses the whole file. Ids already present and repeats within the file are skipped.
  - Both v2 and v1 formats are handled, and the import is written once.
  - Unlike the old app, it refuses an unknown `version` (the old app ignored the field).

### Facts verified vs assumed
- **Verified by me:** the build and the 3-zone Release tests, the PBKDF2 vectors, and a reading of every 3B/3C source file listed above plus storage read/write, redaction rules and diagnostics export.
- **Assumed from the reports:** ASan+UBSan results, the 19 + 14 breakage runs, the oracle-generated fixtures, and the no-leak scan internals (I did not read the test bodies in full).
- **Not checked:** the Qt 5.15.2 RNG source, Windows behaviour and timing, i686 PBKDF2 time, QJsonDocument's handling of duplicate keys, `CityIndex` math, and the contents of the 3A `parseConfig` issue strings.

### Open items for the director
1. Get the PBKDF2 timing at 120k from Windows CI on 32-bit. The order asks for the CI time, and none exists yet. The main thread verifies synchronously, so a weak PC could block for over 1 s.
2. Decide whether redaction should also cover standard base64 and keys ending in `hash`/`sha256` (finding 1).
3. Decide whether remote PIN entry shares the wall's limiter (finding 4).
4. Decide whether to strip a trailing lone surrogate from old custom items with a notice instead of refusing the item (finding 8).
5. Wire the app to pass `systemRandom()` and add a test for that wiring.