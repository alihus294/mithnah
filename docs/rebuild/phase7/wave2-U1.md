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

## RTL follow-up (parts 1-3 done; part 4 waiting for F7-A)

**1. Prayer cards: fixed** (`74b7ab6`).
- `app/wall/wall_layout.cpp:158`: cell i now sits at the right edge minus i cards. Fajr is rightmost, الليل leftmost, and sunrise sits between them on a wide screen.
- Tests:
  - `test_wall_layout`: `thePrayerCellsReadFromTheRight` checks x order for 4 and 5 cells at 1280, 1366, 1440 and 1920; `cellsTileTheRow` was updated.
  - New `test_wall_prayer_order`: the narrow screen drops sunrise, and a pixel check shows the brighter "next" border lands on the dhuhr card (2nd from the right narrow, 3rd wide).
  - With the old layout, 6 of these tests fail; with the fix, all pass.
- The logo comment no longer says "RTL trailing edge". The spec (`spec-renderer-2.md:20`) says physical top-right.
- **Old CSS mismatch for you to rule on:** the old app's CSS is `inset-inline-end` (`styles.css:258`). Under `dir=rtl` that lands the logo top-left, on top of the left ornament, while the right ornament is hidden. I kept top-right, as the spec and the operator's wording say. Say if you want it moved.

**2. Audit** (code and golden review only; I did not run the old app).
- **Fixed, mine:** the PIN progress dots now fill from the right (`pin_pad.cpp`, new `dotCenter(int)` plus a test; `2098503`).
- **Matches the old app:**
  - Banner close at the left, and the marquee runs leftward for Arabic.
  - The "next" star at the top-right of the card (old CSS `right:6px`).
  - Event strip, with the countdown badge on the right.
  - Tracker presets and dots from the right, with prev to the right of next.
  - Slideshow prev at the right and next at the left.
  - Settings tabs from the right.
  - Settings stepper with "+" at the left (old DOM order [−][value][+] gives the same).
  - Library tabs from the right.
- **Left alone:**
  - The keypad stays 1-2-3 left to right, the usual numeric-pad convention. The old app had no PIN pad to compare. Flag it if you want it mirrored.
  - The pairing code groups are deliberately left to right.
- **For U2:** nothing wrong found at `path:line` in settings, library, slideshow or tracker.
- **Not checked:** masthead rule gradient direction.

**3. Goldens:** 14 wall goldens regenerated and each one opened. Only the card order moved: `normal`, `shahadah`, `wiladah`, `eid` at 1280x720, 1366x768 and 1920x1080, plus `crowded-1280x720` and `countdown-1920x1080`. The next-card highlight is on the right card in every image. `unavailable-1366x768` has no cards and is unchanged; the settings, pairing, onboarding and help goldens passed unchanged.

**Tests run:** 20 related tests pass with goldens enabled. `test_wall_prayer_order`, `test_wall_layout` and `test_app_pin_check` also pass under `-DMITHNAH_SANITIZE=ON`. I did not re-run the full suite or Playwright for this change.

**4.** Waiting for F7-A's `beginPinCheck`/`finishPinCheck`.

# U1: PIN worker, restore warning, flake

All four items are committed on `rebuild`, none pushed. Tests pass normally. Under ASan only the two PIN test binaries were run, and both passed.

**1. PIN worker (rulings 67/68), commit a2862ae, app/shell only**
- New `app/shell/pin_check.{h,cpp}`, class `shell::PinCheck(SecretsStore*)`:
  - `void start(const QString& pin, Done done)` and `void cancel()`. `Done` is `std::function<void(const security::PinResult&)>`, always called on the main thread.
  - Order inside `start()`: `store->beginPinCheck()`, then a worker runs `pinMatches(pinCopy, hashCopy)`, the result is queued back, `finishPinCheck(job, ok)` runs on the main thread, then `done(r)`. The worker holds only the copies, never the store.
  - A refusal (Busy, locked, no PIN set) calls `done` before `start()` returns. `done` is never called after `cancel()`, after a new `start()` (which cancels the old one), or after the object is deleted.
  - Cancel or delete drops the job at once, so the store is not left Busy. If the store is deleted mid-check, `done` gets Unavailable.
  - The worker wipes its private PIN copy and nothing is logged. The running worker cannot be interrupted; the thread pool waits for it only at process exit.
- `QuitDialog`'s default checker uses `PinCheck`, and it cancels on close and on every reset. Two new plain messages: `strings::pinCheckAgain()` for TryAgain and `pinCheckBusy()` for Busy. The "newer version" reason now comes from `unavailableCode()`. `secretsUnavailableCode()` now returns `std::string`.
- **Tests:**
  - New `test_app_pin_worker`, 9 cases: another thread, a ticking timer, cancel, deleted checker, deleted store, stale, busy, restart, `done` starting the next check.
  - `test_app_pin_check` gained 7 dialog cases.
  - Run against the old synchronous default, 6 of the 7 new dialog cases and the updated default-check test fail.
  - Normal run: all pass. ASan: `test_app_pin_check` and `test_app_pin_worker` pass; `test_app_overlays`, `test_app_runtime` and `test_app_theme` passed ASan earlier, before I lowered the slow-store PBKDF2 rounds from 1,000,000 to 400,000. I did not re-run those three under ASan.
  - `test_app_pin_check` takes about 95 s under ASan (timeout raised to 300).

**U2 notes**
- Create `new shell::PinCheck(secrets, this)` per gate.
- Call `pad->setChecking(true)` and paint it, then `check->start(pin, [self](r){ if (self) … })`.
- Call `cancel()` when the gate closes.
- Replace `authorize(QString())` at `pin_gate.cpp:43` and `pin_flow.cpp:27` with `shell::secretsUnavailableMessage(secrets)`.

**2. Ruling 84, commit 4c3aa40**
- `WallController::setRestoreWarning(bool)` and `restoreWarning()`; `WallWidget::setRestoreWarning(bool)` and `controller()` forward to it. A change repaints only the masthead group.
- The row sits above the default-location and clock rows, drawn by the same painter. The text is taken unchanged from WallHost.
- Tests: controller, layout (36 combinations), readable 20 px floor with all three rows, strings.
- New golden `restored-1280x720.png`; I opened it, all three rows fit and no other golden changed.

**3. Ruling 85, same commit**
- The clock warning now reads "...راجعه من F3 ثم «الوقت»".
- **Unresolved:** `app/settings` has no time tab yet (tabs are الأساسية، الصلاة، الموقع، متقدّم), so «الوقت» is my placeholder via `strings::timeTabName()`. U2 must match it.

**4. Flake, commit e02fa91**
- The app is fine; the test was racing.
- Hiding the banner posts one legitimate repaint (the rows move back up) from inside the timer. `QTRY_VERIFY` could return before it was delivered, so it landed in the 150 ms quiet window.
- Fix: `settle()` before `rec.clear()`.
- I did not reproduce the flake locally, so this rests on code reading.
