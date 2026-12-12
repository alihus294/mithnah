# Completeness critic: Mithnah rebuild at HEAD dd3dab2

All repo paths are relative to `/home/ali/work/mithnah/`. Spec files are in `/home/ali/work/mithnah/docs/rebuild/spec/`:
- DV = DIRECTOR-VERDICT.md
- MC = spec-main-core.md
- CS = spec-content-slideshow-remote.md
- DO = spec-domain.md
- R1 / R2 = spec-renderer-1.md / spec-renderer-2.md
- ND = notes-defects.md

## Status

| Check | Result |
|---|---|
| Must-keep and feature coverage | **PARTIAL**: the modules exist, but several kept items are missing or do nothing |
| Old defects not reproduced | **PARTIAL**: the old "toggle that does nothing" defects (MC C3, C7) are back |
| Installed product usable end to end | **FAIL**: two blockers, P0-1 and P0-2 |
| Linux Release build + ctest at HEAD (mine, docker) | **PASS**: 95/95 |
| Windows CI | **FAIL** on `ecf7c0d` (= origin/rebuild). HEAD is 2 commits ahead and unpushed, so it has never run on Windows |

**Main points**
1. At HEAD an installed wall would be killed and restarted every 120 s, because the app never sends the launcher a heartbeat.
2. The staged package has no `content/data` or `content/tz`. With method `Auto` the wall then shows no prayer times at all.
3. A forgotten PIN has no reset path.
4. Four settings toggles have no effect, and a fifth does less than its label says.

## Evidence (real output)

**Build and tests**, source mounted read-only:
```
cfg=0
build=0
ctest=0
100% tests passed, 0 tests failed out of 95
Total Test time (real) = 128.16 sec
```

**Staged-layout run.** I ran the built app offscreen with method Auto and an Al-Qatif location, in two layouts. The pack was a test pack.
- As `tools/ci/stage.ps1` ships it (pack only), the log says:
```
WARN  wall data: regions.read_failed
WARN  wall data: events.read_failed
```
  - The wall shows «تعذّر تحميل بيانات أوقات الصلاة»: no prayer row, no events, no time-zone warning.
- With `content/data` and `content/tz` added, the same config shows five cells, the countdown, the event strip and the zone warning.
- Screenshots: `/tmp/claude-1000/s/303728979244/scratchpad/completeness-critic-J7U4op/shot-shipped.png` and `shot-full.png` in the same folder.

**Launcher simulation**: the real `launcher/core` sources driven by the repo's own FakeHost:
```
trial+late wake: waits=200001 oversleep_log_lines=199999 kills=0 version=1.1.0
no heartbeat: starts=7 kills=6 splashHides=0 ran_ms: 120000 120000 120000 120000 120000 120000
```

**CI.**
- Run 49005566150 (`ecf7c0d`): the windows job failed at step "W2 - compile floor on EVERY translation unit". wine-installer failed only because the installer artifact was missing. The linux job was still running when I last looked.
- Run 48999121258: 3 of 73 Windows tests failed (test_remote_server, test_app_runtime, test_update_download).

## Coverage table

### Wall

| Item | Spec | Status | Evidence |
|---|---|---|---|
| Clock 12/24 h, ص/م, Arabic digits, countdown forms | R1:303, R2:329, DO:389 | IMPLEMENTED | app/wall/wall_format.cpp:14-33 |
| Five-cell row, sunrise dropped when narrow | R1:302, DV:139 | IMPLEMENTED | app/wall/wall_model.cpp:118-135, wall_format.cpp:89 |
| Next-prayer sequence with `>=`, roll to tomorrow's fajr | DO:379, DV:139 | IMPLEMENTED | core/prayer/prayer_service.cpp:166-169, wall_model.cpp:137 |
| Hijri + Gregorian text | R1:304 | IMPLEMENTED | wall_model.cpp:86,159 |
| Hijri day changes at maghrib | DV:200, MC:398 | IMPLEMENTED | core/hijri/maghrib_pivot.cpp, wall_model.cpp:155 |
| Wording "ليلة …" after maghrib | DV:200 | **MISSING** | wall_model.cpp:159 prints the plain next day; no "ليلة" in app/. My run on Saturday evening showed "٤ رجب • السبت" |
| Event strip: today first, 12 s rotation, days label, honorific | R1:304, R2:33 | IMPLEMENTED (needs events.json) | wall_model.h:50, wall_model.cpp:161-180 |
| Upcoming events 40 days / limit 3, real calendar dates | CS:264 | IMPLEMENTED | core/events/events.h:41-42, events.cpp:109-115 |
| Occasion theming and override | R1:304, DV:140, DO:384 | IMPLEMENTED | wall_model.cpp:185-187, app/theme/tokens.cpp:82 |
| Announcement marquee, direction, auto-hide, dismiss | R1:307, R2:330 | IMPLEMENTED | wall_format.cpp:78-86, app/wall/announcement.cpp:7-36 |
| Burn-in drift, salawat line, default-location warning | R1:307, R2:23 | IMPLEMENTED | wall_format.cpp:91,99; wall_layout.cpp:108; wall_model.cpp:80-83 |
| Clock-skew warning | MC:405, R1:307, DV:67,145 | DEVIATES-BY-RULING (no NTP); itself **PARTIAL** | wall_model.cpp:84-85 is fine, but last-seen time is RAM-only (wall_controller.h:75) and the build floor is fixed at 2026-01-01 (wall_controller.h:37) |
| Logo, PNG ≤2 MB | MC:396, R2:339 | **PARTIAL** | Validated at app/settings/settings_model.cpp:606-618. The wall reloads only on `configApplied` (app/wall/wall_widget.cpp:54) and saving a logo changes no config, so the wall stays stale |
| Large text default | R1:307, DV:153 | DEVIATES-BY-RULING (one text-size setting) | core/config/schema.h:131 |
| No display sleep, no crash dialogs | DV §2 | IMPLEMENTED | app/shell/platform.cpp:18-28 |

### Shell, keys, errors

| Item | Spec | Status | Evidence |
|---|---|---|---|
| F1/F3/F4/F5, auto-repeat ignored, one Esc order | R2:331, DV §2 | IMPLEMENTED | app/shell/main_window.cpp:60-63, key_router.cpp:69-72 |
| Floating menu, 12 s fade to 0.45 | R1:305 | IMPLEMENTED | app/shell/floating_menu.cpp:96,134 |
| Kiosk quit with PIN | MC:394, R1:305 | IMPLEMENTED (whenever a PIN is set) | main_window.cpp:111-119, quit_dialog.cpp:30-33 |
| `kioskLock` toggle | DV:151 | **PARTIAL** (toggle does nothing) | Defined at settings_model.cpp:211; no code in app/shell reads it |
| Undo toast 15 s, hover pause | R1:305, R2:332 | IMPLEMENTED | app/settings/feature.cpp:59-66, app/shell/toast_host.cpp:41,140 |
| Arabic error messages with support code | R1:307 | IMPLEMENTED | app/shell/error_presenter.cpp:10-22 |
| Help lists the live keys and config rows | R2:169 | **PARTIAL** | `HelpHub::addSource` (app/help/help_content.h:55) is called only by tests, so F1 from the wall never lists slideshow, tracker or library keys |
| First-run tour | R2:159-161 | **MISSING** (no drop ruling found) | No tour code in app/ |
| Update pill | R2:175,339 | **MISSING** (Phase 7) | No code in app/ |
| ErrorBoundary per overlay, focus trap | R2:338-339 | DEVIATES (native widgets, one keyboard owner) | app/shell/overlay_manager.cpp |
| Single instance | MC:390 | IMPLEMENTED in the launcher | launcher/main.cpp:104; `app/mithnah.exe` run directly has no guard |
| Zoom | MC:390, DV:153 | DEVIATES-BY-RULING | No zoom keys in app/shell |

### Settings, PIN, config

| Item | Spec | Status | Evidence |
|---|---|---|---|
| Four tabs, immediate save, coalesced steppers | R2:332 | IMPLEMENTED | app/settings/settings_overlay.cpp:224-260 |
| Undo 10, Arabic diffs | DO:383, DV:140 | **PARTIAL** | Stack holds 10 (core/config/undo.h:22); the list shows 5 (settings_model.cpp:465) |
| PIN 4-8 digits, 5 failures per 15 min, current PIN required, fail closed | MC:393, DV §2 | IMPLEMENTED; scrypt→PBKDF2 by ruling (DV:143) | core/security/rate_limit.h:19-20, secrets_store.h:101-103 |
| **Forgotten-PIN reset by USB marker file** | DV:78, MC:393 | **MISSING** | No code in app/, core/ or launcher/ |
| Config export/import, PIN-gated | MC:395, R2:339 | IMPLEMENTED for v3; old-app exports refused | settings_model.cpp:628,646 |
| Import of the old `prayer-config.json` and logo on first run | DV:211 | **PARTIAL**: built, never called | core/legacy_import/first_run.h; its only users are its own files and one test. No `mosque-logo` code in app/ or core/ |
| Imam roster, support contact, diagnostics export, device revoke | R2:73,83, DV:106 | IMPLEMENTED | settings_model.cpp:81-84, 216, 695, 684 |
| Config bounds, (0,0) rejected, corrupt-file handling, 7 daily backups | DO:380-382,387, DV:73 | IMPLEMENTED, with storage gap P1-3 | core/config/schema.cpp:79-81, backups.h:25 |
| `autoLaunch` toggle | R2:105 | **PARTIAL** (does nothing) | settings_model.cpp:210; only packaging/nsis/mithnah.nsi:199 writes the Run value, always |
| `qiblaDisplay` toggle; qibla computation | MC:397, DV:140 | Computation IMPLEMENTED, toggle does nothing | core/prayer/qibla.h has no caller in app/; settings_model.cpp:213 |
| `ramadanCountdown` toggle | R2:109 (old app had no UI for it) | Does nothing | settings_model.cpp:214 |
| Marja: choosing one suggests a method and asks | DV:150, DO:388 | **MISSING** (id survives in config only) | No "marja" in app/ |
| Maghrib delay 0-60 and madhab | DO:375-376, DV:138 | **PARTIAL**: computed, no UI | wall_model.cpp:56,63 |
| Auto-update on/off switch | DV:197 | **MISSING** | Not in core/config/schema.h or settings |
| Location picker does not change the method | R2:334 | IMPLEMENTED | app/onboarding/location_logic.h:6-7 |

### Domain

| Item | Spec | Status | Evidence |
|---|---|---|---|
| Jafari, JafariWide, QatifShia, Tehran parameters | DO:372, DV:137 | IMPLEMENTED | core/prayer/methods.cpp:66-83 |
| Shar'i midnight before the delay; polar guard | DO:374,378 | IMPLEMENTED | prayer_service.cpp:32,141-148 |
| `Auto` with region priority | DO:377 | IMPLEMENTED in code; broken when installed | core/prayer/regions.cpp:107; P0-2 |
| Hijri calendars | DO:385, DV:159 | DEVIATES-BY-RULING (Umm al-Qura base, ±1 for the current month) | core/hijri/hijri_calendar.h:73 |
| Month-start data shipped in an update | DV:159 | **PARTIAL**: API only | wall_controller.cpp:28 and app/library/today_dua.cpp:56 always pass `{}` |
| Offline city list and onboarding | R2:333-334, DO:386, DV:144,147 | IMPLEMENTED, GPS and online search dropped by ruling; broken when installed | app/onboarding/hub.cpp:9-31 |

### Content, slideshow, library, tracker

| Item | Spec | Status | Evidence |
|---|---|---|---|
| Deck corpus, ھ/ہ mapped | CS:262, DV:165 | IMPLEMENTED: 560 files, 0 with ھ/ہ; 11 files still contain ی (human review) | content/decks |
| Paging | CS:263, DV:146 | DEVIATES-BY-RULING | app/slideshow/text_paginator.cpp:27-70 |
| All slideshow commands, GOTO clamp, unblank on navigation | CS:265 | IMPLEMENTED | core/slideshow/slideshow.cpp:44-66 |
| Font scale 0.7-2.0, 10 s chrome, RTL keys, counter, source | R2:336 | IMPLEMENTED | app/slideshow/slideshow_overlay.cpp:57-68, slideshow_overlay.h:25 |
| Crash-resume under 30 min | CS:266, DV:74 | **IMPLEMENTED and wired** | app/slideshow/slideshow_wiring.cpp:107-130, core/session/session_store.h:32 |
| Library: 3 tabs, 150 ms search, favourites, 8 recents, custom items, export/import | R2:336, DV:149 | IMPLEMENTED | app/library/library_service.cpp, library_overlay.h:28, ui_prefs.h:23-24 |
| Aliases and display order | CS:264 | IMPLEMENTED in code; missing when installed | library_service.cpp:63-75 |
| Today's dua: card | DV:152, MC:400 | **PARTIAL** | Card works. `setMaghribProvider` (app/library/today_dua.h:44) is never called, so after maghrib the card still uses the daytime Hijri day while the wall shows the next one |
| Today's dua: auto-open | DV:152 | **MISSING** | The label promises «فتح دعاء اليوم تلقائياً عند الإقلاع» (app/settings/strings_ar.cpp:110), but the flag only controls the card (today_dua.cpp:49) |
| Unreviewed decks marked | DV:201 | **PARTIAL**: phone yes, wall no | remote/web/app.js:626; no "reviewed" in app/ |
| Tracker: rakahs, after-midnight isha, Friday, tasbih 34/33/33, hadith, display-only, imam picker | R1:306, R2:337 | IMPLEMENTED | core/tracker/prayer_select.cpp:10-16, app/tracker/tracker_overlay.cpp:94-110 |

### Phone, launcher, updates, packaging

| Item | Spec | Status | Evidence |
|---|---|---|---|
| Server: 24 commands, device re-checked on every message, Host/Origin, CSP, private IPv4, port fallback, IP refresh | CS:267-268, DV §2 | IMPLEMENTED; **not in the app** | remote/server/commands.cpp:36-62,88-99; http_head.cpp:11,119-122; remote_server.cpp:87-196 |
| Pairing secret 2 min, 5 code attempts | DV §2 | IMPLEMENTED | remote/server/limits.h:40-41 |
| Phone page: 4 tabs, two-tap close/reset, announcement, cities, time sync | CS:267 | IMPLEMENTED | remote/web/app.js:90-105,578-585,704-806 |
| Wall pairing screen, hotspot guidance | R2:335, MC:402 | **PARTIAL**: shows "stopped" until wired; the installer's firewall=declined result is never read | app/pairing/backend.h:46, mithnah.nsi:236 |
| Launcher restart, backoff, rollback | DV:100,104 | IMPLEMENTED; app side not wired | launcher/core/supervisor.cpp |
| Weekly restart | DV:104 | **MISSING** (only exit code 76 is defined) | launcher/README.md:106 |
| Update signing, https only, no downgrade, resume, quiet time, USB scan | MC:401, DV:97-98 | IMPLEMENTED as a library, not wired | core/update/feed.cpp:39-44, package.cpp:73, quiet_time.h, usb_scan.h |
| Installer keeps data, cleans old Run values | MC:403 | IMPLEMENTED by reading | mithnah.nsi:198-199,256 |
| Operator guide | DV:182 | **MISSING**: the old guide is still there, describing the old installer (~170 MB, QR first) | docs/FOR-MOSQUE-OPERATORS.md |
| Qt LGPL licence text and source offer in the package | not a listed spec item | **MISSING** | None staged by tools/ci/stage.ps1 |
| Electron/IPC items | MC:392,399,404,406-407 | Not applicable (native app) | |

## Old defects

| Source | Not reproduced | Reproduced or still open |
|---|---|---|
| MC C1-C7 | C1, C2, C4, C5, C6 | **C3** in part (auto-open promised, not done); **C7** in part (PIN does protect close, but the toggle does nothing) |
| MC M1-M10 | M4-M10 | **M1** in part: stop event not handled, so the launcher kills the app after 5 s. **M2**, **M3**: code exists, not wired |
| CS 1-23 | 2-11, 13-23 | **1** in production only (no server in the app). **12** event dates unchanged, waiting for a religious reviewer (by ruling); e.g. imam-hadi-shahadah is still 12/3 |
| DO 1-20 | 1-12, 14-20 | **13** marja is data now, but unused |
| R1 1-21 | 1-9, 12-21 | None found |
| R2 1-28 | 1-5, 7, 9-21, 23-26 | **6** (same as C7), **27** (update panel not wired), **28** (tour absent) |
| ND wall/main items | PIN, undo, search folding, truncation, confirm dialogs | Operator guide; human content decisions (ND:111-116) |

"Not reproduced" for items marked Electron-only means the mechanism no longer exists. I did not write a test per defect.

## Not wired end to end (`app/main.cpp:64-82`, `app/shell/app_runtime.cpp`)

| Piece | State |
|---|---|
| Phone server | Not created. `WallBridge` has only a test fake (remote/server/testhost/fake_wall). `PairingHub::setBackend` and the connected-devices source are unset |
| Updater | No state machine, `setUpdateBackend` unset, exit code 75 never issued, no switch |
| USB updates | `scanForPackages` has no caller; no drive-arrival event, no Arabic prompt |
| Launcher heartbeat, healthy signal, quit event, exit 76 | `launcher/client/heartbeat_client.h` not included by the app |
| Shared time source | Wall makes its own, RAM-only; phone time proposals go to a null backend |
| Legacy import and logo copy | No caller |
| `content/data`, `content/tz` | Not staged |
| Session resume | **Wired** |
| Today's dua | Card wired; auto-open and maghrib not |

## Prioritized gap list for Phase 7

**P0: an installed copy does not work**
1. **Heartbeat.** Start via the launcher; no beat arrives; the app is killed at 120 s, repeatedly, and the splash is never hidden (supervisor.cpp:107,160-172). Wire beat, healthy and quit.
2. **Stage `content/data` and `content/tz`** in tools/ci/stage.ps1:13-46 (used by ci.yml and release.yml). The default method Jafari still computes times without them, but `Auto`, events, the mosque zone, city search, aliases and today's dua are lost. Add a CI check on the staged tree.

**P1: before any mosque uses it**

3. **Storage (critical reviewer A's B1): CONFIRMED by reading.** Main file corrupt and last-good unreadable with a non-transient error: core/storage/atomic_file.cpp:154 skips it because `sawCorrupt` is set, and :161 reports "corrupt". core/config/config_store.cpp:133-148 then restores a daily backup or resets to defaults, although last-good may be intact.
4. **Launcher (critical reviewer B's B1): CONFIRMED by simulation.** During an update trial, if the launcher wakes more than 5 s after the 60 s deadline and a beat was already seen, supervisor.cpp:162-168 moves only `lastBeat`. The deadline stays in the past, so it loops without pause, floods the log and does not roll back unless the app reports healthy or exits. On Windows this needs CPU starvation, not sleep, because the clock excludes sleep (supervisor.h:34).
5. **Forgotten-PIN reset.** Today a lost PIN, or a broken secrets file, locks settings and quit with no way out.
6. Phone server wiring, with pairing-in-constructor fixed first (app/pairing/pairing_overlay.cpp:34; FIX-QUEUE item 1, still present).
7. Legacy import before `ConfigStore` loads; otherwise upgraders lose their settings.
8. Windows CI green. W2 exempts only `core/third_party` (.github/workflows/ci.yml:292), while vendored code also sits in app/third_party/qrcodegen. That is the reported cause and fits the code, but I could not read the failing job's log.

**P2: promised behaviour**

9. Toggles that do nothing: autoLaunch, kioskLock, qiblaDisplay, ramadanCountdown. Implement or remove.
10. Today's dua auto-open, and its maghrib provider.
11. Updater state machine, USB prompt, auto-update switch, update pill.
12. Persistent last-seen time, real build time, phone time confirmation.
13. Marja suggestion, "ليلة …" wording, month-start data.
14. Logo refresh on the wall after saving or removing.

**P3**

15. Help sources, unreviewed mark on the wall, undo list of 10, UI for maghrib delay and madhab, weekly restart, first-run tour, firewall hint on the pairing screen.
16. New operator guide, licence texts, soak test (no tests/soak).
17. Nits: onboarding says «منارة» (app/onboarding/strings_ar.cpp:16) but the app's default name is «مئذنة» (core/config/schema.cpp:21). `MITHNAH_DATA_DIR` and `MITHNAH_CONTENT_DIR` remain although DV:156 drops environment variables; the launcher itself uses the first.

## Files written
- Nothing in the repo; `git status` is clean at dd3dab2.
- My build, logs, simulation and screenshots: `/tmp/claude-1000/s/303728979244/scratchpad/completeness-critic-J7U4op/`, plus the small pointer file `/tmp/claude-1000/s/303728979244/scratchpad/.cc-critic-path`.
- **My mistake:** my first build command used `/tmp/claude-1000/s/303728979244/scratchpad/b`, which another worker had already created. It overwrote `build.log` and `ctest.log` there, and I cannot restore them. The other files there are root-owned and kept their earlier timestamps. If someone needs those two logs, that run must be repeated.

## Verified vs assumed
- **Measured:** Linux build and 95/95 tests, both staged-layout runs, both launcher simulations, CI job results, deck/event counts.
- **By reading or grep only:** every other row, including the storage finding and the stale logo.
- **Assumed:** that the real Windows launcher behaves like the simulation in P0-1. I did not run it on Windows or Wine.

## Open items for the director
1. Placebo toggles: implement or remove, one by one.
2. First-run tour and weekly restart: build or drop formally.
3. Is UI needed for maghrib delay and madhab? DV:138 keeps them; R2:349 calls the delay UI droppable.
4. Should settings import accept exports from the old app? It refuses them now.
5. Event dates, the ی review list and incomplete texts still need the religious reviewer.

## Not checked
- Any run on Windows or Wine, on real hardware, or with the real installer; memory, CPU and soak behaviour.
- ASan and the three-time-zone suite. I ran only the plain Release suite.
- The Playwright phone suite, and any real phone.
- The W2 failure text, and the final result of the linux job in run 49005566150.
- Correctness of religious content, event dates and prayer times beyond the repo's golden tests.
- Line-by-line review of the update package, zip and crypto code, strict_json/schema_validator, and the wall painter.
- The test pack I used is a small one; I did not check the full `content.pack`.
- ND sections on old CSS, old docs and the old release process, beyond the items listed.

