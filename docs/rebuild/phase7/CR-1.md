# CR-1: F7-A, F7-B and the flood test

**Verdict**
- **F7-A and F7-B are accepted as a base for wave 2.** Neither introduced a blocking defect.
- **One blocking defect is older than wave 1.** The phone server can freeze the whole event loop. It must be fixed before wave 3 wires the server in.

I reviewed `daf1780`. The wave 1b commits landed while I worked; I read only the rulings, the fix queue and the flood-test change.

## Blocking

**B1 (critical for wave 3). Continuous connection attempts block the server's event loop for as long as they last.**
- **Where:** `remote/server/remote_server.cpp:71` and `:225`, unchanged since `72d6f98`.
- **Cause (by inference; I did not open the Qt source):** Qt's accept loop runs until no connection is waiting. `acceptFrom` empties Qt's pending list inside that loop, so Qt's limit of 30 is never reached. If clients reconnect faster than one accept is handled, the loop never returns.
- **Impact:** timers, phones and pushes all stop. The server is main-thread only (`remote_server.h:2`), so the wall would freeze too. After 60 s without a heartbeat the launcher would kill the app. One PC on the Wi-Fi is enough, with no pairing.

My Linux probe sent bare connects and one paired phone kept asking. "Fix" means queued accepts:

| | Connections in one turn | Phone's worst wait |
|---|---|---|
| Today, 64 threads from 8 addresses | 35,601 in 1.0 s | 2.05 s |
| Today, 400 threads, 8 s attack | **186,672 in 8.0 s** | **8.1 s** |
| 400 threads, with the fix | no turn over 0.3 s | 0.01 s |

Memory also grew to 300 MB during one such attack; with the fix it stayed at 34 MB.

**Fix (F7-A owner):** connect `newConnection` with `Qt::QueuedConnection`. I tried this one line in a scratch copy; `test_remote_server` gave 76 passed, 0 failed. Check the `stale` test at `:82` again, because `stats_.accepted` is then counted later. Add a regression test.

## FIX-QUEUE 5: both a server defect and a test cliff

- **Reproduced on Linux** by making each `accept` cost 1.3 ms, roughly the Windows rate (about 700/s): `run 1 FAIL timed out`, `accepts=95712 ms=136030` in **one** turn.
- **Not a wave 1 regression.** `72d6f98` fails the same way (`FAIL timed out`). Its Windows pass was luck.
- **Not phantom accepts.** 242 clients × 400 tries allows 96,800. CI saw 61,169 and 93,619.
- **It feeds itself.** Refused clients retry after 20 ms, and waiting connections cannot time out while the loop is blocked. It ends when clients run out of tries. That explains the unanswered phone.
- **The "clock stops" theory is refuted.** The IP back-off is checked only after the upgrade (`:486`), so it never stops a client from getting in. Advancing the clock did not help.
- **The test's real cliff** is `flood_suite.py:41`: 400 tries at a fixed 20 ms.

| Slow accept | Result |
|---|---|
| Server fix only | phone answered 387 times, but the test still fails: "the flood did not get in" |
| Test fix only | `FAIL timed out` |
| Both (4000 tries, growing random pause) | `6 runs, 0 failed`, phone answered 22-64 times per run |

Do both. I have no Windows run.

## FIX-QUEUE 3: keep the ruling

- **Confirmed:** with a disk that refuses writes and one restart per guess, I found PIN 0150 after 151 restarts with 0 failures recorded. A cut at any step never leaves an answered "wrong" uncounted (0 cases).
- **Is the risk stated correctly?** Yes, with two additions:
  - The normal lockout already allows 20 guesses an hour. A power-cycle attack at 1-2 minutes per boot gains little.
  - Someone who can kill the process gains much more, but can also delete `secrets.json`.
- **Cost of counting first:** a correct PIN goes from 0 to 56 file operations (8 flushes, 8 renames), not "one extra save". A full disk would also lock the owner out.

## Per item

| Item | Verdict | Evidence |
|---|---|---|
| A-B1, four stores | CONFIRMED | 512 config combinations: main or last-good is never lost. Secrets 4×4: lost=0. See N2 |
| Busy, 250 ms cap | CONFIRMED | tests, including over a socket. Custom content is uncapped (ruling 14) |
| Redaction | CONFIRMED for the ordered forms | a 16- or 32-byte value glued to another character (`x/<b64>`) still leaks; minor |
| PIN writes | CONFIRMED | 0 operations for a clean correct PIN |
| Inflation | CONFIRMED | 30,000 fuzzed blobs, 0 differences; a 200 MB bomb added 0 KB |
| `update.auto`, `.corrupt` copies | CONFIRMED | code and tests |
| Decision 5, old exports | CONFIRMED | 40,000 hostile files: 7,261 accepted, 0 invalid, 0 PIN leaks |
| Decision 6, devices | CONFIRMED | eviction needs the pairing screen open **and** a valid secret. A dead clock does not push the owner out |
| Accept recovery, CSP | CONFIRMED on Linux | B1 is a separate fault |
| B-B1, trial windows | CONFIRMED | at most 3 restarts, then a kill |
| I1, second rename blocked | CONFIRMED | wall lit 3590 of 3600 s. First rename: N1 |
| I3 | CONFIRMED | launcher, `manifest.cpp`, `mup.py` |
| I4 | CONFIRMED for build, swap, trial; **REFUTED for rollback** | N3 |
| Decision 2, marker | CONFIRMED | 100 clock combinations, only 0-10 min on both accepted. A crash's marker is valid for up to 10 min, as ordered |
| Bad after 3, path limit | CONFIRMED | ruling 7 changes the count |

Pre-release or malformed candidate versions are refused. An installed pre-release counts as older than everything, so 0.9.0 replaces 1.2.0-rc1.

## Non-blocking

- **N1 (important). The wall goes dark when the *first* rollback rename is blocked.** `update_applier.cpp:410`, `supervisor.cpp:41`. With 1.1.0 crashing at start and `app → app.failed` blocked for 1 h: **lit 0 of 3600 s**, while `app.old\` is complete. The README describes this, but it contradicts "never left dark". Fix: restore the data, then start `app.old\` in place.
- **N2. Unreadable daily backups are treated as absent.** `backups.cpp:80` and `:134`.
  - With main and last-good both damaged, defaults or an older backup load and can be saved over.
  - The newer backup file itself survives until rotation.
  - Fix this with ruling 13, whose restore uses the same function. Until that lands, a permanently unreadable last-good shows Najaf defaults, and nothing in `app/` reports that state.
- **N3. A leftover rollback journal downgrades a fresh install.** `update_applier.cpp:163`. 2.0.0 became 1.0.0, and a leftover snapshot overwrote the config. It needs both `app.old\` and the journal to survive the installer. Apply the trial phase's check here too.
- **N4. Blocked `snapshot` rename:** every start overwrites the operator's newer settings (`:400`).
- **N5. Unreadable `bad-versions.txt`** counts as empty and is then rewritten (`:115`, `:225`). By reading only.

## Runs

- **Full suite at `daf1780`:** `100% tests passed, 0 tests failed out of 95`.
- **ASan on touched modules:** `0 tests failed out of 40`, including `raw suite: 174 checks, 0 failed`, `flood: 20 runs, 0 failed … 0 sanitizer lines`, and fault injection (30 s).

## Not checked

- Anything on real Windows beyond CI logs; Wine; the PIN timing line on the runner.
- The writers' red runs, the three time zones, Playwright, real phones.
- Wave 1b code and the latest CI run (`ab5a999`, still in progress).
- The freeze inside the real app: the server is not wired in yet, so that impact is inferred from the threading rule.

Nothing in the repo was changed. Probes are in `/tmp/claude-1000/s/303728979244/scratchpad/cr1/`: `p/starve.py`, `p/hammer.c`, `p/slow.c`, `p/flood4.py`, and `src/tests/unit/*/test_zz_cr1*.cpp`.
