# app/integration: the parts become one application (7-INT)

Everything else in `app/` and `core/` was built and tested alone. This folder connects it to the launcher, the disk and each other.
Owner: 7-INT, three commits. This text describes commit 1; commits 2 and 3 add to it.

## Order in one run

| When | What | File |
|---|---|---|
| before `QApplication` | foreign Qt variables removed, plugins only from the exe's own folder | `environment.*` |
| after the command line | one wall per data folder | `instance_guard.*` |
| `RuntimeOptions::onConfigLoaded` | import of the old app's settings; then the config guard (retry timer, restore warning) | `legacy_migration.*`, `config_guard.*` |
| `RuntimeOptions::onFeaturesReady` | `time.json` read, the ONE time source made, the wall built with it; heartbeat and quit watch started | `time_hub.*`, `wall_host.*`, `launcher_link.*` |
| first paint + one event-loop turn | flag of an earlier restore read, content checked, old PIN hash and temp files removed, import retries | `integration.cpp` `afterFirstPaint` |
| when nothing is missing | healthy, once | `health_monitor.*`, `content_check.*` |
| every hour, and on quit | last-seen time written | `time_hub.*` |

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
(`instance_guard.h`).

## Files in the data folder that belong here

- `time.json` (`core/time/file_time_store.h`)
- `"restoreNotice": true` in `session.json` (`core/session/session_store.h`)

## For commits 2 and 3

- `FeatureHost::timeSource()` (the same as `Integration::timeSource()`): the object for the remote server's `time.sync`, the device store and the settings' time confirmation. A
  confirmed correction is on disk when `confirmProposal()` returns. Null only when `content/tz` cannot be read.
- `Integration::launcher()->underLauncher()`: whether exit codes 75 and 76 mean anything.
- `Integration::health()->isHealthy()`: do not arm an update or restart on schedule before it. It stays false for a whole run in which a
  backup or the defaults replaced an unreadable config: an update on trial that does that rolls back and gets the snapshot back.
- `ConfigGuard::noticeVisible()` / `noticeChanged()`: for the phone's status, if it should show the warning too.
- Waiting for a caller (from U1): `platform::setCrashLogFile("<data>/logs/mithnah.crash.log")` and `PairingHub::setFirewallStatus()`.
- `LauncherClient::uptimeMs()` (`launcher/client/heartbeat_client.h`) for the armed marker.

## Needs from the wall (app/wall)

`WallController` has no input for the restore warning: `WallState` carries only its two time and location warnings. Until it has one,
`WallHost` shows the warning in a line of its own above the wall and the wall lays itself out in the rest. When the wall gets such an
input, `WallHost` goes away and `ConfigGuard::noticeChanged` is connected to it.

## Tests

`tests/unit/integration` (each part alone, then the composed app on the offscreen platform with the real content) and
`tests/integration/app`: the real exe as a process (`test_app_process.cpp`, ctest), and `run_installed.py`, the real launcher with the real
app from a staged folder. The script runs on Windows and under Wine; no CI job calls it yet. Windows-only code paths: `SystemChannel` in `instance_guard.cpp`, `SystemSignals` in
`launcher_link.cpp`, `executableDir()`.

`ConfigGuard`'s retry timer is single-shot, armed from `retryDueInMs()` (ruling 62). Do not make it a poll: the store counts on the wall
clock, so a clock set forward would end the wait early (`aClockSetForwardDoesNotShortenTheWait`).
