# U1 report

Nine of the ten parts are DONE. Part 3 (PIN check off the UI thread) is PARTIAL: the UI side is built, but the worker-thread check needs a small core/security API that I did not add.

Full suite on `HEAD + my files`, in `mithnah-qt-dev` with `MITHNAH_GOLDENS=1`: **101/101 passed**. Playwright (mock wall, chromium + webkit): **124 passed**. `node --test unit/*.test.mjs`: 22/22 passed.

After the coordinator's CI message I rebuilt with `-DMITHNAH_SANITIZE=ON` and ran the unit tests I added or changed: `test_app_pin_check`, `test_app_overlays`, `test_app_platform`, `test_pairing_ui`, `test_help_ui`, `test_onboarding_ui` and all unit `test_wall_*`. All pass. I did not run the sanitized build over the golden tests, `test_settings_ui` or the rest of the suite.

Two leaks were fixed:
- `test_app_pin_check`: the bare `new QKeyEvent` is now a stack object, the same defect CI reported. It was the only such allocation in my new tests.
- My three new wall widget tests (`test_wall_readable`, `test_wall_logo_refresh`, `test_wall_feature`) leaked fontconfig and `QScreen` one-time allocations. They now use the shared `lsan.supp`, like their siblings.

## Status per part
1. **Pairing opens in `aboutToOpen()`: DONE** (`4f57444`). Destructor, `aboutToClose` and a swapped backend all close the backend. Four new tests failed against the old code.
2. **QuitDialog empty-PIN: DONE** (`dd8ddcf`). It no longer calls `authorize(QString())` or counts an attempt. New `shell/secrets_status.h` has `secretsUnavailableMessage(SecretsStore*)`. One test fails with the old line.
3. **PIN off the UI thread: PARTIAL.**
   - Built: `PinPad::setChecking(bool)` (Arabic "checking" line, input ignored, dimmed), and `QuitDialog::setPinChecker(PinChecker)`. Results that arrive after the dialog closes are dropped, and a second submit is ignored. The default checker is still the synchronous `authorize`.
   - Why it stops: `SecretsStore` is main-thread only, and PBKDF2 runs inside the private `attempt()` with a private `PinHash`. Calling `authorize()` from a worker would race with the server's `resumeDevice`/`addDevice`/`retryIfDue`.
   - Interface needed in `core/security/secrets_store.h` (main thread):
     - `struct PinCheckJob{PinHash hash; uint64_t ticket;}`
     - `struct PinCheckStart{std::optional<PinResult> immediate; std::optional<PinCheckJob> job;}`
     - `PinCheckStart beginPinCheck();` does the lockout, catch-up, NotSet and Unavailable handling. It returns either a final result or a job, with one job in flight at a time.
     - `PinResult finishPinCheck(const PinCheckJob&, bool matched);` counts, clears and saves exactly as `attempt()` does, and rejects a stale ticket.
     - The worker runs only the pure `pinMatches(pin, job.hash)`, for example via `QtConcurrent`, and the result comes back on a queued signal.
   - Optional core query: `SecretsStore::unavailableCode()`. Without it `security.read_only` shows as `security.unavailable`, so the "newer version" message is lost.
4. **Wording, logo, brand: DONE.**
   - "ليلة" appears from maghrib until that night's fajr, and the next-change delay follows fajr.
   - The logo reloads when any overlay closes (`WallWidget::showEvent` hooks `OverlayManager::closed`).
   - The first-run title now says «مئذنة». I found no other «منارة» in app/ or remote/.
5. **Readable lines: DONE.** Location and Warning text never goes below 31 design px (20.7 px at 1280x720). Test: ≥20 px across scales 1.0/1.25/1.5 and both warnings.
6. **F5, toast, crash line: DONE** in code and tests (`548e4a3`), except the Windows crash line (see "Not verified" below).
   - F5 is ignored while settings, library, pairing or help is open. Both new shell tests fail with the old `main_window.cpp`.
   - The toast host is raised after each overlay opens.
   - Crash line format: `<utc> CRIT  mithnah.crash event=crash code=0x… address=0x…`.
7. **Help sources and firewall hint: DONE.** Pairing and onboarding register key tables, and the open screen's live table wins, so there is no double section.
8. **Four toggles: nothing to remove.** They were never in `remote/web` or `tests/e2e`. I added a static test that keeps them off the page; the only switch is `ann-enabled`.
9. **Time-source setters: DONE.** `test_wall_feature` shows the shared source is used when set, and the defaults work when it is not.
10. **Mock wall: DONE.** There is no "busy" refusal and no expiry. A ninth pairing evicts the least recently used device, preferring one with no open connection. Eviction closes its sockets with 4403 `revoked` and records the name in `mock.evicted`. `unit/mock-wall.test.mjs` has three tests.

## Goldens changed (every one opened and looked at)
- **15 wall goldens** (`normal`, `shahadah`, `wiladah`, `eid` at 1280x720, 1366x768 and 1920x1080; `crowded-1280x720`; `unavailable-1366x768`; `countdown-1920x1080`). The location line is larger and the effective scale is slightly lower, so everything shifts a little. `crowded` shows "ليلة ١٦ شعبان".
- **`onboarding-search-empty` and `onboarding-search-results`**: only the title changed, to مئذنة. I checked that the diff box is the title region only.
- **`pairing-lan-firewall`**: new, with the hint line. It fits, but the LAN screen is now tight at the bottom at 1280x720.

## Commits (no push)
- `4f57444` (part 1) and `dd8ddcf` (part 2, with the PIN pad checking state)
- `22524eb`: wall
- `548e4a3`: shell
- `46e0321`: help, pairing, onboarding
- `01e9b39`: e2e
- `9b18302`: asan fixes

## Interfaces for 7-INT
- `FeatureHost::setTimeSource(time::TimeSource*)` and `setBuildTime(common::UtcMs)`. Call both before the wall is built. `buildTime()` defaults to 2026-01-01.
- `FeatureHost::addHelpSource(const HelpKeySource&)`, where `HelpKeySource{QString title; std::function<const KeyMap*()> map; QString overlayId;}`.
- `PairingHub::setFirewallStatus(pairing::FirewallStatus)` with `Unknown/Allowed/Blocked`; only `Blocked` shows the hint.
- `shell::platform::setCrashLogFile(const std::string& utf8Path)`. Call it once the logs folder exists. Until then a crash writes nothing, as before.
- `shell::secretsUnavailableMessage(SecretsStore*)`.
- `WallWidget` does its own logo refresh, so it also works under your `WallHost`.

## For U2 (`app/settings`)
- Replace `authorize(QString())` in `pin_gate.cpp:43` and `pin_flow.cpp:27` with `shell::secretsUnavailableMessage(secrets)`. It is the same defect.
- Use `PinPad::setChecking` once the core API above exists.
- Drop late results after the screen closes (an `aboutToClose` flag plus `QPointer`).
- Register help key sources for settings, library, slideshow and tracker with static key maps.

## Not verified
- The Windows-only crash filter is unverified until CI. Only `formatCrashLine` is tested, on Linux.
- Playwright ran against the mock wall only, not the testhost.

## Build and test environment
- `test_app_runtime.cpp` in the working tree uses 7-INT's `RuntimeOptions` members. In my build copy I restored it and `app_runtime.*` from `HEAD`. It is not in my commits.

## Open items for the director
- Is "ليلة" until fajr acceptable? Core's `eve` flag alone would drop the word at midnight.
- The 31 design px floor lowers the 720p effective scale with an event strip from 1.109 to 1.096.
- Do you want the core `beginPinCheck`/`finishPinCheck` API, plus `unavailableCode()`, added?
