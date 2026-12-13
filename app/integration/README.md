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
  city list is loaded, and that happens when a phone first searches or sets a place (`city_table.h`).
- Changes from a phone are answered `busy` while the first-run screen is open (`PhoneRemote::acceptsRemoteChanges`; commit 3 adds "an update
  is being applied" there).
- No network: the server listens on 127.0.0.1 only, no toast, no log line, no file. A taken port: ten are tried; if none works one line is
  logged, the pairing screen says "stopped", and it is tried again every 8 s.
- A phone never reaches the PIN, an update, a reset or the exit: `test_int_remote`
  `noMessageReachesThePinAnUpdateAResetOrTheExit`. Commit 3 must keep it passing with the update controller installed.

## Files in the data folder that belong here

- `time.json` (`core/time/file_time_store.h`)
- `"restoreNotice": true` in `session.json` (`core/session/session_store.h`)

## For commit 3

- `Integration::phone()`: null before the library is loaded, without zone rules and beside another wall.
- `IntegrationOptions::besideAnotherWall`: arm nothing and restart nothing in that run; the stores refuse writes.
- `MainWindow::quitNow(75 / 76)` stops the phone remote and saves the time; nothing else has to be done before it.
- `SettingsHub::setUpdateBackend()` is still the null object.
- `FeatureHost::timeSource()` (the same as `Integration::timeSource()`). A confirmed correction is on disk when `confirmProposal()` returns.
  Null only when `content/tz` cannot be read. `WallClock` (`phone_remote.h`) is the same time as a `common::Clock`.
- `Integration::launcher()->underLauncher()`: whether exit codes 75 and 76 mean anything.
- `Integration::health()->isHealthy()`: do not arm an update or restart on schedule before it. It stays false for a whole run in which a
  backup or the defaults replaced an unreadable config: an update on trial that does that rolls back and gets the snapshot back.
- `LauncherClient::uptimeMs()` (`launcher/client/heartbeat_client.h`) for the armed marker.

## First run again after the defaults (ruling 78)

Needs no memory of its own: the built-in defaults carry `onboardingCompleted = false`, so once they are the saved settings the next start
opens the first-run screen, and the restore warning stays until the settings are opened.

## Needs from the wall (app/wall)

`requestFor()` in `wall_model.cpp` (config to prayer request) is file-local; `phone_dashboard.cpp` has a copy. Export it and the copy goes.

## Tests

`tests/unit/integration` (each part alone; `test_int_app` and `test_int_remote`: the composed app on the offscreen platform with the real
content, the second one with phones over real sockets) and
`tests/integration/app`: the real exe as a process (`test_app_process.cpp`, ctest), and `run_installed.py`, the real launcher with the real
app from a staged folder. The script runs on Windows (ci.yml) and under Wine. Windows-only code paths: `SystemChannel` in `instance_guard.cpp`, `SystemSignals` in
`launcher_link.cpp`, `executableDir()`.

`ConfigGuard`'s retry timer is single-shot, armed from `retryDueInMs()` (ruling 62). Do not make it a poll: the store counts on the wall
clock, so a clock set forward would end the wait early (`aClockSetForwardDoesNotShortenTheWait`).
