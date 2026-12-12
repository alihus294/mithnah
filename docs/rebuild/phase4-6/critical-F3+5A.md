# Critical review A: F3-core and 5A (tree reviewed: dd3dab2)

## Status
| Item | Verdict |
|---|---|
| F3-core | **PARTIAL**. One data-loss path to fix (B1). Everything else claimed holds on Linux and in one Windows run |
| 5A code | **PASS on Linux (ASan+UBSan)**. My refuter pass executed no command without a valid authenticated connection |
| 5A gate "green on Windows CI" | **NOT MET**. `fcbc8a9` has never been run on Windows |

"R10/R11/R12" below means rulings 10-12 of PHASE2-ORDERS, as the protocol README uses them. "Ruling N" means PHASE4-6-ORDERS.

## Blocking

**B1. Corrupt main + last-good that cannot be read at that moment = newest settings lost, or PIN store dead until restart.** CONFIRMED by probe.
- **Where:** `core/storage/atomic_file.cpp:154`. The guard `&& !sawCorrupt` makes a `storage.io` error on last-good fall through to `:161`, which returns `storage.corrupt`. `bacb64c` fixed only the twin case, where main is missing.
- **Trigger:** two faults together. Main is damaged, and last-good's read returns an unlisted Win32 error (8, 1450, 21, 170...). Sharing and lock errors are safe, because they return as transient at `:152`.
- **Config result:** state `RestoredFromBackup`, `writable=1`, `retryPending=0`. An older daily backup was loaded while last-good still held the real value. After two ordinary saves the real value was gone from both main and last-good.
- **Secrets result:** the store goes to `Broken` with no retry scheduled. Two minutes later, with last-good readable again, `authorize` still returned `security.unavailable`.
- **Also affected, by reading only:** `core/content/custom_store.cpp:192` treats `kErrCorrupt` as "nothing intact to lose" and then allows saves.
- **Fix direction:** return last-good's own error when main is corrupt and last-good exists but could not be read. Add one test per store.

**B2. Acceptance gate, not a code defect: `test_remote_server` has no passing Windows result.**
- Run 48999121258 (`5a40eaa`): failed.
- Run 49005566150 (`ecf7c0d`, includes `fcbc8a9`): stopped at step W2 before ctest. `qrcodegen.c` and `qrcodegen_autogen/mocs_compilation.cpp` lack `-Werror -Wall -Wextra`. This is from 4-4, not 5A, but it hides every Windows test result.

## Non-blocking, most important first

1. **Listener can go permanently deaf if its very first `accept()` fails.**
   - **Where:** `remote/server/remote_server.cpp:67-72`. Nothing handles `QTcpServer::acceptError`.
   - **Measured:** I forced one accept failure. As the listener's first accept, all 6 later requests, the last one 10 s on, got no answer. After one earlier successful connection, it recovered at once.
   - **Why:** the Qt socket engine keeps only its first error. The normal "would block" that ends each accept loop then masks later ones.
   - **Exposure:** the window reopens for each new listener (start, IP change).
   - **UNCERTAIN on Windows:** a client reset before accept (`WSAECONNRESET`) is the likely trigger. I read this in the Qt source and did not run it.
   - **Fix:** on `acceptError`, call `resumeAccepting()` after a short delay.

2. **9th phone gets a misleading message.**
   - **Where:** `remote_server.cpp:569`, text in `protocol.cpp` (`Busy`).
   - **Measured:** with 8 phones paired, the reply is "الشاشة مشغولة الآن. أعد المحاولة بعد قليل." Retrying never helps. README 3.2 intends "remove a device in settings".

3. **A locked `config.json` is reported to the phone as a fault, and freezes the wall.**
   - **Where:** `core/config/config_store.cpp:283` turns the lock into `config.save_failed`. `remote/server/commands.cpp:313` does not list that code, so the phone gets `internal` ("call support") instead of `busy`.
   - **Measured:** the store's pause was 750 ms with main locked, and 2250 ms when several steps were locked in turn. A phone can trigger this at 1/s. The error mapping to `internal` is by reading; I did not run it over a socket.

4. **Redaction misses common unkeyed forms (ruling 8 says "next to").** `core/log/redact.cpp:40-45`
   - **Leaked unchanged:** `salt "<b64>"` and `hash "<b64>"` (what `qDebug() << "salt" << v` prints), `token hash <b64>`, `hash -> <b64>`.
   - **Value still leaked:** `"salt":["<b64>"]`, `hash=QByteArray("<b64>")`.
   - **Redacted correctly:** JSON and escaped JSON forms. I did not find code that logs these values today.

5. **PIN gate cost on a slow disk is unknown.** A correct PIN does 8 file flushes + 8 directory syncs + 8 renames; a wrong one does 4+4+4. PBKDF2 comes on top. The < 50 ms claim covers only a locked file.

6. **Correcting a wrong PC clock unpairs phones.** `core/security/device_tokens.cpp:56`. A phone paired while the clock said 2020 is deleted once it is set to 2026 (devices 0, resume refused). The app passes the raw OS clock. Likely on PCs with a dead CMOS battery.

## Wiring gaps for Phase 7 (grep of `app/`, `launcher/`, `remote/`)
- **Ruling 4 is not live:** nothing calls `ConfigStore::retryIfDue()` or `retryNow()`. A degraded config stays read-only until restart.
- **Ruling 9 is not live:** nothing calls `importOnFirstRun` or `removeLegacyPinHash`. The old app also leaves `<config>.corrupt-<ts>.bak` copies (`src/main/prayer-times/config.js:253`) that may hold the PIN hash; the scrub does not touch them.

## F3-core claims
| Claim | Verdict | Evidence |
|---|---|---|
| Unreadable main -> degraded, read-only, recovery leaves main alone | CONFIRMED | `atomic_file.cpp` read/write paths; `config_store.cpp` `checkWritable`, `retryNow`; unit tests. Exception: B1 |
| Gate calls < 50 ms with secrets locked | CONFIRMED (injected) | every secrets call uses `noWait()`. See item 5 for real disks |
| Busy answers do not count to lockout; missing main + unreadable last-good stays closed | CONFIRMED | code and tests |
| Legacy rewrite atomic, hash removed | CONFIRMED | `first_run.cpp:75-118`: temp, flush, close, replace; temp removed on failure |
| 0600 | CONFIRMED | `stat` on a testhost data folder: main, last-good, daily backup and `.corrupt-1` all 600. An existing wider main keeps its mode until the next save |
| Secrets last-good refreshed every save | CONFIRMED | `secrets_store.cpp` `save()` writes twice |
| Base64 redaction | PARTLY | item 4 |
| fdlibm `fmod`, no-libm | CONFIRMED on Linux | Windows ctest entry passed too; the separate MinGW `nm` step was skipped |
| samat `missing-glyph` | NOT CHECKED | |
| "ctest 60/61" | OUTDATED | `test_errors_catalogue` now passes in my ASan run and on Windows |
| "No Windows result" | OUTDATED | run 48999121258 passed all storage, config, security, log, legacy and fdlibm tests on Windows; it contains `bacb64c` |
| PBKDF2 <= 500 ms on the i686 runner (ruling 12) | UNVERIFIED | that CI step was skipped |

## 5A: S1-S15
| Rule | Verdict | Note |
|---|---|---|
| S1, S2 ownership, closing | CONFIRMED | lookups by id, `deleteLater`, one-way `closing_`; no ASan report |
| S3 auth limits | CONFIRMED | per-IP, per-code, global trip |
| S4 no token in URL | CONFIRMED | `/ws?token=` and `/ws#p=` refused |
| S5 secrets | CONFIRMED | system CSPRNG, constant-time compares, only SHA-256 stored |
| S6 bounded queue | CONFIRMED | non-readers dropped in the raw suite |
| S7 pre-auth caps | CONFIRMED | 4 per IP, 16 total |
| S8 Host/Origin | CONFIRMED | 12 bad variants refused |
| S9 CSP | CONFIRMED | raw suite |
| S10 private IPv4 binding | CONFIRMED by code; real IP change not tested | item 1 |
| S11 deny by default | CONFIRMED | `test_remote_protocol.cpp:201` compares the table with the schema, so the auth matrix is not self-referential |
| S12 validation | CONFIRMED | every `intOf` field is bounded inside int range by the schema |
| S13 single source | CONFIRMED | commands go through AppState/ConfigStore |
| S14 reply before push | CONFIRMED | `holdPushes_` |
| S15 gate | **PARTIAL** | Linux met; Windows is B2; the Playwright run was not checked |

| Ruling | Verdict | Note |
|---|---|---|
| Ruling 6 (no PIN over the network) | CONFIRMED | no PIN call exists in `remote/server` |
| R10 | CONFIRMED | token only in the fragment; page clears it with `replaceState` |
| R11 | CONFIRMED | live device check per command, same-turn revoke |
| R12 | CONFIRMED by code | eviction rule; time only proposed |

README deviations 1-3 listed by 5A are accurate. The fourth (ping-only client) I did not check separately.

## Refuter pass (my own probes, ASan)
63 checks, 0 failed, clean exit, plus 11,241 mutated frames in 60 s. All of these failed to run anything:
- commands glued to the upgrade request, or placed before/after a failed auth in one segment
- 11 look-alike type names (NUL, case, trailing space) and 10 malformed pair payloads
- replay of a used QR token and of the old code; device token used as a pair token
- 12 sockets racing one pair token: exactly one won
- commands after revoke, forget, replacement, or the client's own close frame
- 20,000 empty fragments, 8,000-deep nesting, extreme numbers: no crash

**Connection exhaustion:** about 111 connections/s from rotating addresses. 20 of 20 honest pairings still succeeded.

**Residual risk by design:** plain HTTP, so anyone who sniffs a device token can use it until it is revoked.

## Evidence (real output)
```
flood: 20 runs, 0 failed, exit code 0, 0 sanitizer lines, 54 s   (seed 1)
flood: 20 runs, 0 failed, exit code 0, 0 sanitizer lines, 56 s   (seed 77)
raw suite: 173 checks, 0 failed
Totals: 236 passed, 0 failed | 46 passed, 0 failed | 74 passed, 0 failed   (protocol | units | server)
F3 + errors tests under ASan: 100% tests passed, 0 tests failed out of 22
B1 config:  state=4 (RestoredFromBackup) name=old writable=1 retryPending=0; after two saves real in main=0 last-good=0
B1 secrets: 2 min later pinState=2 (Unavailable) authorize code=security.unavailable
```

## Files written
None in the repo. Probes, export and build are in `/tmp/claude-1000/s/303728979244/scratchpad/critA/`.

## Open items for the director
1. Fix B1, then re-review that one function and its three callers.
2. Fix the W2 qrcodegen flags, push (the branch is 2 commits ahead of origin), and read `test_remote_server`, the `nm` step and the PBKDF2 step on Windows.
3. Decide items 1-3 before Phase 7; they are small changes.
4. Put the config retry timer and the legacy import/scrub in the Phase 7 orders.
5. Device limit and expiry: core uses 8 and 90 days, the README says 16 and 180. Pick one.

## Not checked
- Anything on real Windows beyond reading CI logs; no Wine run.
- Real phones, a real network, a real IP change, port sharing on Windows.
- Real weak-disk timing.
- The red-then-green claims of both writers; I did not repeat them.
- The three-time-zone runs; the 5B page suite; samat content tooling.
- The full ctest; I ran only the F3, errors and remote tests.

