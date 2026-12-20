# app/integration: the parts become one application (7-INT)

Everything else in `app/` and `core/` was built and tested alone. This folder connects it to the launcher, the disk and each other.
Owner: 7-INT, three commits. This text describes commits 1 and 2; commit 3 adds to it.

## Order in one run

| When | What | File |
|---|---|---|
| before `QApplication` | foreign Qt variables removed, plugins only from the exe's own folder | `environment.*` |
| after the command line | one wall per data folder | `instance_guard.*` |
| `RuntimeOptions::beforeForeignSave` (inside `ConfigStore::load()`, a retry or a later change) | the restore warning is written to `session.json` before a backup or the defaults replace the main file; taken back if that write failed (ruling 94). The store must not be called from here | `config_guard.*` |
| `RuntimeOptions::onConfigLoaded` | import of the old app's settings; then the config guard (retry timer, restore warning) | `legacy_migration.*`, `config_guard.*` |
| `RuntimeOptions::onFeaturesReady` | `time.json` read, the ONE time source made, the wall built with it; heartbeat and quit watch started | `time_hub.*`, `launcher_link.*` |
| first paint + one event-loop turn | flag of an earlier restore read, content checked, old PIN hash and temp files removed, import retries | `integration.cpp` `afterFirstPaint` |
| the same turn | crash log path set (folder made if the data folder exists), installer's firewall result read | `integration.cpp`, `install_info.*` |
| library loaded + one turn | the phone remote: server, pairing and time backends | `phone_remote.*`, `phone_dashboard.*`, `city_table.*` |
| when nothing is missing | healthy, once | `health_monitor.*`, `content_check.*` |
| every hour, and on quit | last-seen time written | `time_hub.*` |
| quit | phones told `server_shutdown`, then the time is saved | `integration.cpp` |
| `RuntimeOptions::onShutdown` (first thing in `~AppRuntime`) | the phone remote deleted while every store still exists | `integration.cpp` |

`Integration` is created before `AppRuntime` in `main.cpp` and therefore destroyed after it: the wall holds a pointer to its time source.

Measured on the Linux build (offscreen, 60 runs each): the first paint moves from 79 to 84 ms, nearly all of it in the section that takes
the lock file of `instance_guard.cpp`; Windows uses a kernel mutex there instead. Not measured on Windows.

Cost before the first paint on a normal start: the environment scan, one kernel object, one `exists()` for the old config, one small file
(`time.json`). Everything else runs after it. The 2 MB city table is read before the first paint only on the one start that imports.

## Exit codes

| Code | From |
|---|---|
| 0 | the operator quit; the installer's quit event (no PIN); a second start by hand that brought the first wall to the front |
| 2 | bad command line |
| 70 | an exception reached `main` |
| 75, 76 | apply the staged update / weekly restart: commit 3, through `MainWindow::quitNow(code)` (it flushes the session and `time.json`) |

A second start by the LAUNCHER does not exit 0: the launcher would take that for "the operator quit" and go away. It takes the wall over
(`instance_guard.h`, ruling 82): asks, waits 3 s, then ends the other process, but only when that process is provably the `mithnah.exe` of
the same installation and user. If it cannot, the new wall runs without the phone remote and with `ReadOnlyFileOps` under every store, and
says so in the log. That lasts until the next start. Writers that do not go through `FileOps` and are not stopped by it: the log, the
logo copy and the exports of the settings screen (all need the operator).

## The phone remote

- One process, one thread: the server works on the same `AppState`, stores, library index and time source as the wall's keys.
- `phone_dashboard.cpp` computes what the phone shows from the wall's own inputs; a test steps through a year and compares it with `computeWall`.
  Differences on purpose: a day without a midnight time is "unavailable" for the phone (the protocol has all seven times or none); the
  correction month is the month of the current Hijri day (after maghrib: the next one's) BEFORE the correction. On the one day at a
  month's edge where an active correction moves the shown day into the neighbouring month, the phone sends that month and gets `conflict`.
- The dashboard is rebuilt when the wall's dates, prayers, names or look change, not every minute. `location.cityId` stays null until the
  city list is loaded, and that happens on a background thread once a phone is on its way (pairing opened, a phone paired, or a paired one
  sends a command) or when a city command asks for it; until it is ready those commands answer `busy` with `retryAfterSec: 2` (`city_table.h`).
  The worker logs one line when a read succeeds (at WARNING, because the app log keeps warnings and above only), for support and for the weak-PC acceptance: `event=city.list result=ready ms=<wall clock of the read>
  cpu_ms=<its CPU time, -1 when unknown>` (on Windows the CPU time ticks at 15.6 ms). A failed read logs `city list: <code>` as before.
- Changes from a phone are answered `busy` while the first-run screen is open (`PhoneRemote::acceptsRemoteChanges`).
- No network: the server listens on 127.0.0.1 only, no toast, no log line, no file. A taken port: ten are tried; if none works one line is
  logged, the pairing screen says "stopped", and it is tried again every 8 s.
- A phone never reaches the PIN, an update, a reset or the exit: `test_int_remote`
  `noMessageReachesThePinAnUpdateAResetOrTheExit`, with the update controller running and with the USB PIN-reset question open.

## Files in the data folder that belong here

- `time.json` (`core/time/file_time_store.h`)
- `"restoreNotice": true` in `session.json` (`core/session/session_store.h`)

## The firewall rule (rulings 120, 128, 130, 131)

- The server starts only when `install-info.ini` (next to `launcher.exe`) says `firewall=ok`, so Windows never shows its own firewall
  prompt over the wall. A missing record counts as "no rule", except under `--test-hooks`. Otherwise the pairing screen gets `Missing`:
  no code, no QR, one button.
- The button (`PairingHub::firewallRuleRequested`) runs `firewall_step.h` off the UI thread: Windows' `cmd.exe` by its full path with
  "runas", with the installer's own line from `packaging/nsis/firewall_rule.h`. `{INSTDIR}` comes from the app's own path only. Then the
  unelevated confirmation. On success the app writes `firewall=ok` (keeping the installer's other lines), starts the server, and only then
  sets `Ok`. A declined prompt gives `Missing` again.

- Ruling 144: the consent prompt and the start-up rule check run on a thread nobody joins; quitting during the prompt does not wait for it,
  and its late answer goes nowhere. When the record does not say `ok`, the start asks the real rule state (the unelevated confirmation)
  before trusting the record, so a rule made in a run that quit during the prompt is found.
- Ruling 161: the confirmation reads the rules in-process through the firewall's COM object (`HNetCfg.FwPolicy2`, late-bound through
  `IDispatch`, ole32/oleaut32 only, no elevation): Unicode, so an Arabic Windows user name in the install path compares right on any UI
  language. A rule counts only when its program equals this install's `app\mithnah.exe`, and the `app.old\` one must be there too
  (case-insensitive). A rule of the same name for another folder does not count. The installer keeps its own netsh check
  (`kConfirmArgs`), which the app does not run.

## The phone and the PIN (rulings 142, 143)

- The server sees the paired devices only, through `remote::DeviceStore` (`remote/server/device_store.h`); `device_store_adapter.h`
  adapts the secrets store to it. Nothing under `remote/` includes `secrets_store.h` or names a PIN operation (`tools/ci/hygiene.sh`).
- While an update is armed or the app is exiting, every change from a phone gets `busy` with reason `restarting` and the catalogue's
  sentence (`update.restarting`, 9128).
- No exit 75 or 76 while anything is open at the wall: an overlay or dialog of any kind, the slideshow, a USB question, the consent
  prompt (ruling 141). The arming waits for the next quiet moment of the same window.
- Panels close after 10 minutes without input, the slideshow and the tracker after 3 hours (ruling 146, `shell::OverlayManager`), so a
  panel left open does not hold off the night's restart for good. The integration's idle blocker stops every idle close while the consent
  prompt or the place confirmation (rulings 193, 202) is open. A USB question does not block (rulings 373, 374 amend 146 for it): it has an
  idle time of its own, 5 minutes, and closes as "no". A phone command that moves the open slideshow or marks the tracker (next, prev, first, last, goto,
  blank; tracker next, prev, reset, setRakahs; carried out, and only while that screen is the top overlay) calls `noteActivity()`, so a lecture driven from the phone is not cut; no other phone command does, so a phone never keeps a
  forgotten panel open (the custom-content editor with unsaved text blocks its own close).

## Test hooks (ruling 128)

`--test-hooks` on the command line only (main.cpp takes it out before the parser), logged at start; the launcher never passes it. It does
two things: the current pairing code and the server address go to `<data>/test-pairing.json` while pairing is open (ruling 116, the shape of `tests/acceptance/contract.json`), and a missing install record
counts as a firewall rule. `test_int_firewall` fails when any other source file names it.

## The acceptance build (ruling 135)

`-DMITHNAH_ACCEPTANCE_BUILD=ON` (top-level option, off by default and refused by release.yml) compiles in `acceptance_switches.*`: four
switches, each valid only together with `--test-hooks` (`tests/acceptance/contract.json`):
- clock speed: the app's one clock runs N times faster from the start (timers sized in real milliseconds still wait real time);
- USB folder: a folder that counts as a drive inserted at the start, its questions answered "yes" without a person;
- update feed: "the loopback feed", `http://127.0.0.1/latest.json` (+ `.sig`) served from the folder without a socket; the feed must name
  its packages `http://127.0.0.1/<file in the folder>` (core/update accepts https and loopback http only);
- public key: the update check trusts the key in that file (keygen.py `.pub`) instead of the production key.
The shipped exe has none of their names: `int_acceptance_names` checks the built exe in both configurations.

## Updates (rulings 50, 65, 89, 115, 129, 133; CR-1d)

- `update_controller.h` is the settings panel's `UpdateBackend` and the whole update path: check (24 h, only with a feed URL compiled in by
  `MITHNAH_UPDATE_FEED_URL`; empty means no network request ever), download, stage, arm at a quiet moment and exit 75. It starts when the
  wall first reports healthy, and arms nothing beside another wall or without the launcher.
- `update_ledger.h` (`<data>/update-state.json`) counts per version across restarts: discards of a staged package (`kMaxDiscards`, 3),
  builds cut short (3), and packages that failed their signed manifest (3). Any of them at its limit stops that version and the panel shows
  `Failed` with `update.needs_attention`. "Check now" (or a USB package the operator confirms) clears the counts. A base mismatch asks for the
  full package of the same version. `last-result.txt` is deleted only after the ledger was saved.
- The ledger also holds what is said about the last update (D8, ruling 569): `lastVersion` (the version that last ran here), `failedVersion` (rolled
  back here, until that one or a newer one runs; the settings name it instead of "up to date") and one `notice` (`updated` or `rolled-back`) with
  `noticeMinutes`, 24 hours of the time in which the wall DRAWS the row (ruling 815), saved every hour of that. `UpdateController::notice()` gives it, only
  once it is saved. The row is drawn when the wall's shared notice row says the update's words (the model's `noticeRowFor`: not an unfinished restore, the
  security file or the restore warning in its place, and not hidden while the time or the prayer times are in doubt) and nothing covers the wall (no overlay, no
  slideshow, no question). `UpdateDeps::noteDrawn` carries that in; the controller counts the minutes on its monotonic clock, an interval when the row was drawn
  at both of its looks (a minute apart), at most two minutes a look (a PC that slept has shown nothing). The key is the one the note already had, so the ledger
  has no new key: a 1.0.2 that is rolled back to reads its eight keys and ignores the rest (test `aRolledBackWallReadsTheLedger`). A screen switched off by hand
  cannot be seen from here and counts as drawn. Writes: one ledger save for every hour drawn, so at most 24 for the whole note and none while it is not drawn;
  any other save of the ledger carries the shown minutes too; a power cut repeats at most the hour since the last save, and a clean quit (`aboutToQuit`, `saveShownTime`) saves what is gathered, once, so a PC used less than an hour a day still ends the note. A first install
  announces nothing and writes nothing. These keys change words only: nothing is staged, armed or refused by them.
- Arming happens at most once per night (noon to noon), saved before the marker is written. `update.auto` off: only "install now" arms,
  still at a quiet moment, and the settings say that a prepared update does not go by itself (ruling 716). Without
  being asked it looks online by one rule (`checkIfDue`: switched on, nothing running, no check yet since the start or the last one 24 hours ago),
  asked at the start, every minute and when the switch is turned on (ruling 731). A failed try counts as a check.
- Weekly restart: after 7 days of uptime, exit 76 at the same quiet window, sharing the once-per-night slot.

## USB (decision 1; rulings 76, 132)

- `usb_watch.h` looks at the removable drives every 3 s from the first features-ready (also on a wall that is not healthy); a new drive is read once, on a worker. Nothing is ever written to a drive.
- The name `mithnah-reset-pin` in a drive's root, on a folder or a file, also with `.txt` or `.txt.txt` (ruling 634), when a PIN is set or the
  secrets store cannot be read: the wall asks (`usb_prompt.h`: Enter or the large «نعم» button yes, Esc or the «لا» button no, the keys named in
  Arabic under the buttons), then `security::UsbPinReset::run`. That is its only caller; a phone cannot open, see or answer the question.
- The body says whether the phones stay, and «نعم» never removes more than it said (rulings 635 b, 666). A `secrets.json` that is only busy is read
  again at 1, 3, 6 and 10 seconds, one `pinState()` each, on the main thread from a timer, before the question comes (rulings 665, 670); the stick
  taken out ends that wait.
- While the forgotten-PIN card (`app/settings/pin_help_overlay.h`) is open, `lookForPinStick` tells it whether the stick has the name: a look at
  the names on a worker, which raises no question.
- After 5 minutes with no key and no mouse input the question answers "no", once, and closes (rulings 373, 374; the overlay manager's idle
  close, each queued question counting from its own opening). The card says so. It never answers "yes" by itself; the same stick asks again
  at the next start or when it is put in again.
- Enter answers on its release, after a fresh press at least 1 s after the card appeared; auto-repeat never answers (the key router keeps it
  from every screen, ruling 701), so a held Enter does not answer the next queued question (ruling 435). Esc is immediate.
- A package that verifies (scanned off the UI thread) is offered the same way; Enter stages it and it is armed like any other. Inside a
  prayer window (`update::nearPrayer`) the text says it is installed after the prayer (ruling 231b).
- Under an unset clock the update question opens on «لا» (rulings 759, 763): Enter answers the button that has the focus, the arrows and Tab
  move it, and the key names under the buttons follow it. Every other question keeps the focus on «نعم».
- A package that is refused says why (UX-D7): one toast a look, with the catalogue's words, after any question. Only for a file that is clearly
  ours (`update/usb_verdict.h`), and never when a good package is there too. A drive put in while the app runs always gets its answer. One
  already in at the start is spoken about once for each file (ruling 569), and not at all for "not newer" and "failed here before".
  `<data>/usb-refused.txt` remembers the announced files: a hash of name, size and date each, at most 64, nothing read from inside a file.
  A message still waiting is dropped when its stick is taken out. With more than 16 packages on a drive the newest names are looked at
  first, the log says that the look stopped, and "not newer" is not said.
- Each refusal is one log line with the result code only; the verifier's detail can quote names from an unverified file. A «نعم» that ends in
  a failure gets the same toast; one given while an online check runs is kept until the check is over.
- After «نعم» only the version the question named is staged (`UpdateController::stageFromUsb` takes it; `update.not_confirmed`, 9117, when the
  drive now holds another good package). The staging gives its own answer (`usbStagingEnded`: prepared, a code, or busy), and the toast comes
  from that, never from the general status: an older prepared update or a stopped version hides the reason there (rulings 611, 617-619). "Busy"
  is no message: the «نعم» waits, with its version, and is carried out when the update path is free.
- After "install now" the settings say what the update waits for (`UpdateStatus::Wait`, D12), only where the sentence is true: "after the prayer"
  while a prayer window or the tracker holds it, whatever else does; "close the settings" when they (and their own dialogs) are all that is
  open; nothing with a slideshow or another screen open, or without a launcher. Looked at again every minute.
- Why a staged update waits is in the log, one line each time the reason changes: the quiet-time verdict, `screen_in_use <what>` at the
  screen gate, "already armed tonight" once a night, "auto-update off" once a start (rulings 231c, 432, 433).

## Notes for others

- `Integration::phone()`: null before the library is loaded, without zone rules, without the firewall rule and beside another wall.
- `MainWindow::quitNow(75 / 76)` stops the phone remote and saves the time; nothing else has to be done before it.
- `FeatureHost::timeSource()`: null only when `content/tz` cannot be read; the app is then never healthy (ruling 105).

## First run again after the defaults (ruling 78)

Needs no memory of its own: the built-in defaults carry `onboardingCompleted = false`, so once they are the saved settings the next start
opens the first-run screen, and the restore warning stays until the settings are opened.

## Tests

`tests/unit/integration` (each part alone; `test_int_app` and `test_int_remote`: the composed app on the offscreen platform with the real
content, the second one with phones over real sockets) and
`tests/integration/app`: the real exe as a process (`test_app_process.cpp`, ctest), and `run_installed.py`, the real launcher with the real
app from a staged folder. The script runs on Windows (ci.yml) and under Wine. Windows-only code paths: `SystemChannel` in `instance_guard.cpp`, `SystemSignals` in
`launcher_link.cpp`, `executableDir()`.

`ConfigGuard`'s retry timer is single-shot, armed from `retryDueInMs()` (ruling 62). The store counts its waits in real time
(`Clock::monotonicMs()`), so a clock set forward does not end the wait early (`aClockSetForwardDoesNotShortenTheWait`).
