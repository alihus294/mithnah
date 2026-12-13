**Verdict: RETURNED at aa839a7.** The phone cannot reach the PIN, the update arm or the PIN reset; I tried to break that claim and could not. The work is returned for two update-controller defects. The first is blocking and was shown by a probe; the second is a breach of the owner rule that I count as blocking.

**Blocking findings**

**B1. The "needs attention" notice (ruling 133) disappears while arming stays stopped for good.** The panel then shows Ready, "installs at a quiet moment", which never happens.
- `app/integration/update_controller.cpp:107-109`: when `last-result.txt` is absent, `start()` falls to `default: setPhase(stagedVersion_ ? Ready : Idle)`. It never looks at `ledger_.needsAttention()`.
- `:300` (`armIfQuiet`) still returns early on `ledger_.stopArming()`.
- Failing sequence: the launcher reports `postponed 2.0.0 build_interrupted count 3`, so the notice shows. Then any restart happens: a power cut, the weekly exit 76, or a launcher restart. The panel shows Ready with no code, and the update is never armed by itself.
- Second path, with no restart: if a feed URL is configured and the PC is offline, the start-up `check(false)` at `:111` fails with a transport error. `onOutcome` K::Failed at `:240` then sees `stagedVersion_` and calls `setPhase(Ready)`, which overwrites the notice within the same start.
- The same thing hits the discard back-off: after a restart it shows Idle, or a transport error when offline.
- **Probe:** I added two tests to a scratchpad copy of `tests/unit/integration/test_int_update.cpp` and built them in mithnah-qt-dev. Both failed. Output: `PROBE restart: phase=5 code= ... exits=0 armed=0` and `PROBE offline: phase=5 code= stopArming=1`; phase 5 is Ready.
- Test gap: `threeDiscardsInARowStopTheVersion` checks only `ledger().stopStaging()` across a restart, never `status()`. No test sets `feedUrl`/`http`.

**B2. Exit 75 can happen while the operator is in a dialog.** This breaks the owner rule "never interrupt at a bad moment" (ORDERS:10).
- `integration.cpp:299`: `mayExit` blocks the exit only for the USB question (`asking_`) and the firewall prompt.
- `decideQuiet` (`core/update/quiet_time.cpp:5-15`) checks only the slideshow, the tracker and the prayer times.
- Failing sequence: an update has been staged for 48 h or more (the "grace" path at `:14`). At 10:00 the operator is in the settings typing an announcement, or in the PIN pad, the time-confirm panel or the quit dialog. The next 60 s tick arms the update and quits: the screen vanishes and the typed input is lost. Settings are saved on each change (`settings_model.cpp:276`), so only the input in progress is lost.
- Exit 76 has the same gap at 02:00-03:30.
- Fix direction: `mayExit` should also require that no overlay is open.

**Important, not blocking**
- **N1.** `phone_remote.cpp:150`: `acceptsRemoteChanges` blocks phone changes only during onboarding. `remote/server/wall_bridge.h:31` says it should also cover "an update being applied".
- **N2.** `tools/ci/hygiene.sh:38` stops synchronous PIN calls only under `app/`. `remote/` receives the full `SecretsStore`, whose `setPin`/`clearPin`/`authorize` are public, and nothing stops a future server change from calling them. The only guards are the dispatch table and `test_security_usb_reset`, which covers `UsbPinReset` alone.
- **N3.** `integration.cpp:207-214` and `firewall_step.cpp:83`: the UAC wait (up to 120 s or longer) runs on `workers_`. A launcher quit or a Windows shutdown during that prompt blocks the app's exit until the prompt is answered.
- **N4.** `integration.h:44` names the test file `pairing-code.txt`; the code writes `test-pairing.json` (`integration.cpp:175`).

**Refuter list**
- Pre-auth, any type other than `auth.*` → refused before its payload is read (`remote_server.cpp:538`). CONFIRMED safe.
- Paired phone, `pin.*`, `update.*`, `pin.reset`, `kiosk.unlock`, `config.*` → answered `wall_only` (`protocol.cpp:95-99`, `commands.cpp:125`). Only the 24 entries in `table()` (`commands.cpp:36-59`) are dispatched, and none of them touches the PIN, updates or the USB reset. CONFIRMED safe.
- Revoked phone → the pairing is re-checked on every message and the connection is closed with `kRevoked` (`commands.cpp:91-98`). CONFIRMED safe.
- Replay or `auth` sent after auth → `already_authenticated`. CONFIRMED safe.
- Oversized, binary or malformed input → message size cap, strict JSON depth, schema check, bad-message counters (`connection.cpp:115-125`, `protocol.cpp:115`). CONFIRMED safe.
- `time.sync` → only ever a proposal (`time_source.cpp:126`). It is applied only by `confirmTimeProposal` from the wall panel (`phone_remote.cpp:89`). CONFIRMED safe.
- `location.searchCities` / `location.setCity` / `location.setCoords` → go through ConfigStore and change only location and zone fields (`commands.cpp:353-382`). CONFIRMED safe.
- Config edits from the phone → lambdas write the announcement, Hijri correction and location only; there is no path to `updateAuto` or `kioskLock`. CONFIRMED safe.
- Update arming → reachable only from the tick, `installNow` (settings) and USB staging (`integration.cpp:347`, a wall prompt). No server signal leads there. CONFIRMED safe.
- PIN reset → only through the USB marker plus a wall prompt (`integration.cpp:344-370`). It ends in `load()`, which ends any running PIN check (`secrets_store.cpp:209`), and the attempt log is cleared with the PIN (`:571-572`). CONFIRMED safe.
- `--test-hooks` → read from the command line only (`main.cpp:68`). Its only two effects are at `integration.cpp:156` and `:192`, and `test_int_firewall` checks that nothing else reads it. CONFIRMED safe.
- Instance guard → uses local named events, which the network cannot reach. CONFIRMED safe.
- Phone traffic captured on the LAN → the WebSocket is unencrypted, so a captured device token can be replayed. Even then it reaches only the table above. UNCERTAIN only for confidentiality; the design accepted this in phase 4-6.

**Other lenses, no defect found**
- Firewall: the path comes from `GetSystemDirectoryW` and the app's own folder; `%` and `"` are refused; all paths are quoted. Behaviour with "Program Files (x86)" inside cmd's `for` set is not checked on Windows.
- Time store: the ruling 97 stale mark is honoured (`file_time_store.cpp:132`).
- ConfigGuard follows rulings 94 and 96.
- `PinWorker` commits on the main thread, and late results are dropped by the ticket.

**Not checked**
- Real Windows or Wine: UAC, cmd parsing, ShellExecute, WinInet timeouts at shutdown, and native file dialogs during an exit.
- Session store and `legacy_import` in depth.
- Power-cut fault injection on `resetPinFromUsb`; I reviewed it by reading only.
- The full test suite: I built and ran only `test_int_update`.

The probe source is at `/tmp/claude-1000/s/303728979244/scratchpad/crA/src/tests/unit/integration/test_int_update.cpp`.
