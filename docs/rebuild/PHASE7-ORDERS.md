# Phase 4–6 verdict, rulings, Phase 7 orders

**Verdict: Phases 4–6 are accepted as components, not as a product.** An installed copy does not work today (P0-1, P0-2), and no Windows gate after W2 has ever run. Phase 7 is approved, conditional on Step 0.

What I read: `critic-completeness.md`, both critical reviews, the three `review-*.md`, `FIX-QUEUE.md`. I did not read the `Step*.md` writer reports. I also checked the seam files (`app/main.cpp` 97 lines, `app/shell/app_runtime.cpp` 107 lines, no adapters exist yet) and saw run 49010324678 still in progress.

## Your eight decisions

1. **Forgotten-PIN reset: build it.** A file `mithnah-reset-pin.txt` in the root of a removable drive, checked at app start and on drive arrival, only when a PIN is set or the secrets store is broken. The wall asks for confirmation by Enter on its own keyboard, then clears the PIN and the lockout counters. Never over the network; the app never writes to the drive. **Amended by ruling 634 (1.0.3):** the name `mithnah-reset-pin` counts on a folder or a file, also with `.txt` or `.txt.txt`, and every PIN prompt has a button that shows the steps.
2. **Quiet time: arm by marker.** Accepting it would break the owner's "never interrupt at a bad moment" rule.
   - The launcher applies a staged update only when `update\armed` exists and was written at most 10 minutes ago; otherwise it deletes the marker and starts the app.
   - Only the app writes the marker, when the quiet-time policy allows, then exits with 75.
3. **Toggles: remove all four from the wall and the phone page** (autoLaunch, kioskLock, qiblaDisplay, ramadanCountdown).
   - The keys stay in schema v3 as reserved and inert, with no migration; they move to the "no UI by design" list of the leaf-key test.
   - Behaviour is fixed: autostart always on; close always asks, with the PIN when one is set.
   - **Today's dua auto-open: dropped.** The label becomes "show today's dua card in the library". The maghrib provider is wired.
4. **Build or drop:**
   - First-run tour: **dropped**.
   - Weekly restart: **build**, exit 76 after 7 days of uptime, at the same quiet window as update arming. The soak cannot prove months.
   - "ليلة …" wording after maghrib: **build**.
   - Marja suggestion: **dropped**; the id stays in config.
   - UI for maghrib delay and madhab: **dropped**; imported values are honoured.
   - Auto-update switch: **build**, one row, default on, new optional key `update.auto` (additive, no schema bump).
   - Also dropped: update pill, month-start data loading, unreviewed mark on the wall, source line on library cards, library welcome strip.
5. **Old-app exports: accept them** through the existing legacy mapping. `settingsPinHash` in the file is ignored and never imported; the user's file is not modified.
6. **Devices: 8, no time-based expiry.** Pairing a 9th at the wall evicts the least recently used device and says so on the wall. This removes the dead-CMOS unpairing, the misleading "busy" reply and the 8/90 versus 16/180 mismatch together. Update the README.
7. **Small UI items:**
   - F5 is ignored while settings, library, pairing or help is open.
   - Page count follows Arabic grammar (صفحة واحدة، صفحتان، ٣–١٠ صفحات، ١١+ صفحة).
   - Edit and delete become text buttons («تعديل», «حذف»).
   - The settings backup becomes one file with config, custom items and favourites, never secrets.
8. **Stays with the owner or a religious reviewer:**
   - Event dates (imam-hadi, masumah, imam-sajjad, prophet-hijra), missing events, day-30 events in 29-day months.
   - Marja data, QatifShia isha from sunset.
   - Incomplete texts (arbaeen, al-hujja, jamia-kabira, asr taqib), the final ی list (11 files), hidden sura text and its source.
   - The 5 lines that start with a combining mark, ﷺ usage, hadith citation.
   - Hijri default and the new day from maghrib.
   - Auto-update default, code-signing certificate, and holding the production signing key.

## Other rulings

- **"Healthy" is defined:** first paint done, `content/data` and `content/tz` loaded, the pack index opened, config readable, and today's prayer times computed (or validly unavailable by the polar guard). The app reports healthy only then, so a P0-2-style package rolls back.
- **Rollback blocked at the second rename (I1):** retry every second; after 10 s start the old version in place from `app.old\` and finish the rename at the next start. The wall is never left dark.
- **Launcher orders versions (I4):** a staged version not newer than the installed one is refused and deleted. A package that fails to build three times is marked bad.
- **Clock:** build floor generated from the commit time; last-seen time persisted (hourly and on quit); one shared time source for wall, server and device store.
- **PIN gate writes:** a correct PIN with no earlier failures writes nothing; a wrong one saves once. Measure on the Windows runner.
- **Locked config:** the phone gets `busy`; one save blocks the UI thread at most 250 ms in total.
- **Licences are required, not optional:** Qt LGPLv3 text and source offer, plus the notices for fonts, GeoNames and each vendored library, read from their own licence files.
- **Goldens run in CI inside the repo's docker image**, not on the bare runner, because the comparison is exact.
- **My Arabic gate is not met yet.** A Sonnet reviewer opened part of the images; settings, onboarding, pairing, help and all Windows pixels were seen by nobody. An Opus vision review is ordered below.
- **Environment variables** `MITHNAH_DATA_DIR` / `MITHNAH_CONTENT_DIR`: accepted as test hooks, documented as such.
- **Scratchpad:** each agent works only in `scratchpad/<its-own-name>/` and deletes nothing outside it. Two reviewers damaged other agents' files this round.

## Orders

At most two building agents at a time; the waves below respect that. Every writer commit goes through GitHub CI before the next wave builds on it.

**Step 0 — runner (haiku/medium).** Read run 49010324678 step by step: every step after W2 that has never run (ctest, no-libm `nm`, PBKDF2, stage, W1/W3, installer lifecycle, footprint, load trace, splash/warm/cold). Report raw results. Only failures come back to me.

**P — packaging and CI (builder, sonnet/high), starts now, continued in wave 4.** Light locally; verified on GitHub CI.
- Files: `tools/ci/`, `packaging/nsis/`, `.github/workflows/`, `tests/soak/`, `tests/acceptance/`.
- Now:
  - Stage `content/data`, `content/tz` and the licence texts, with a check on the staged tree.
  - Goldens in the container.
  - `release.yml` rejects the known test keys.
  - `/D=` refuses a non-empty folder without our marker.
- Wave 4: the acceptance and soak scripts listed under "Done" below.

**Wave 1**
- **F7-A — core and remote fixes (critical-builder, opus/medium).** Two commits.
  - Files: `core/storage`, `core/config`, `core/security`, `core/log`, `core/content/{custom_store,pack_reader}.*`, `core/legacy_import`, `remote/server`, `remote/protocol/README`, matching tests.
  - Commit 1:
    - A-B1 with one test per store, including `custom_store` and the secrets retry.
    - `busy` mapping and the 250 ms cap.
    - Redaction of unkeyed forms.
    - PIN gate writes.
    - Inflation bounded with miniz.
    - `update.auto` key.
    - Old `.corrupt-*.bak` copies holding the PIN hash deleted after import.
  - Commit 2:
    - Decision 6.
    - `acceptError` recovery.
    - CSP gets an explicit `ws:` source for the validated host, with one test tying the wall and page strings together.
- **F7-B — launcher and update fixes (critical-builder, opus/medium).**
  - Files: `launcher/`, `core/update`, `tools/update`, matching tests.
  - Job:
    - B-B1 (trial window restarts, bounded).
    - I1, I3 (directory case, also in `mup.py`), I4.
    - The armed marker.
    - Bad marking after three build failures.
    - Relative path length limit in `mkupdate.py`.
    - Reviewer B's probes become regression tests.

**7-INT — the one seam owner (critical-builder, opus/medium), one agent continued across three commits.**
- Owns alone: `app/main.cpp`, `app/shell/app_runtime.*`, new `app/integration/` (launcher link, WallBridge adapter, pairing backend, update backend and controller, time source, USB watch, PIN reset). Everyone else only exposes setters.
- **Wave 2, commit 1:**
  - Heartbeat, healthy (as defined above), quit event, exit codes.
  - App-side single-instance guard.
  - `retryIfDue` timer.
  - Legacy import before `ConfigStore` loads.
  - Persistent time source.
- **Wave 3, commit 2:**
  - Server created and bound to the real `AppState`.
  - Pairing backend, device list, phone time confirmation.
  - Wall takes the shared time source; today's-dua maghrib provider; firewall result passed to the pairing screen.
- **Wave 4, commit 3:**
  - Update controller: check, download, stage, arm at quiet time, exit 75; reads `last-result.txt`; honours `update.auto`.
  - USB arrival, scan and Arabic prompt; update panel backend; weekly restart; PIN reset.

**Wave 2 — U1 (builder, sonnet/high).**
- Files: `app/wall`, `app/shell` except the seam files, `app/pairing`, `app/onboarding`, `app/help`, `remote/web`.
- Job:
  - FIX-QUEUE 1 first.
  - "ليلة …" wording; logo refresh.
  - Warnings and location line at least 20 px at 720p.
  - F5 rule; QuitDialog empty-PIN fix; toast above overlays.
  - One log line on a crash.
  - Help sources registered by each feature.
  - Brand «مئذنة»; firewall hint.
  - Toggles removed from the phone page.
  - Setters for the time source.

**Wave 3 — U2 (builder, sonnet/high).**
- Files: `app/settings`, `app/library`, `app/slideshow`, `app/tracker`.
- Job: decisions 3, 4 (switch row and label), 5 and 7; undo list of 10; stale page count after an edit.

**Wave 5 — DOC (builder, sonnet/high), no build.** New Arabic operator guide replacing `docs/FOR-MOSQUE-OPERATORS.md` (install, pairing, USB update, forgotten PIN, what each warning means), plus the residual-risk page below.

**Reviews**
- **CR-1 (critical-reviewer, opus/medium), after wave 1:** F7-A and F7-B. Scope: the fixed functions and their callers only.
- **CR-2 (critical-reviewer), after wave 4:** all three 7-INT commits, with a refuter pass on "the phone can never reach the PIN, the update arm, or the reset".
- **R-3 (reviewer, sonnet/high), after wave 4:** U1, U2, P, DOC.
- **VIS (critical-reviewer, opus/medium):** every golden set not yet opened (settings, onboarding, pairing, help, the 7 remaining wall images), plus Windows screenshots uploaded by the acceptance job.
- **FINAL (critical-reviewer as completeness critic):** only the gap list of `critic-completeness.md` and the evidence table below, not the whole spec again.

**Agents: 13** (1 runner, 5 writers with two of them continued, DOC, 5 reviews). Each writer pushes per commit, so a cut-off loses one commit at most.

## "Done" for the whole rebuild

All of this at one SHA, on GitHub runners.

| Evidence | Where |
|---|---|
| Linux: full ctest, ASan/UBSan, three time zones, goldens in the container | ci.yml |
| Windows i686: full ctest, W1–W6, no-libm on MinGW, PBKDF2 ≤ 500 ms, footprint thresholds, splash ≤ 1.5 s, warm ≤ 1 s, cold median ≤ 10 s | ci.yml |
| Real installer, launcher plus real app for 10 minutes: 0 kills, 0 restarts, splash hidden, healthy reported; method Auto shows five prayer cells and events; city search answers | acceptance job |
| Phone: a script pairs by code against the installed app and one command changes the wall; Playwright suite against the real app binary on Linux | acceptance job, e2e |
| Kill the app, and hang it by a test flag: restarted both times | acceptance job |
| Full package from a USB-style folder and delta package from a local feed, applied with the real app; config intact | acceptance job |
| A version that never reports healthy rolls back by itself, is marked bad and is not staged again | acceptance job |
| Launcher killed at three points mid-apply: next start completes or rolls back, `app\` complete | acceptance job |
| Staged but unarmed update is not applied by a launcher restart | acceptance job |
| The same installed pair under Wine with winver=win7 for 10 minutes | wine job |
| Soak A: real app offscreen through 2 simulated years on an accelerated clock, memory flat | manual workflow |
| Soak B: installed product on Windows for 5 real hours with scripted phone commands and slideshow; working-set growth ≤ 5 MB after the first 30 minutes, GDI and USER handles flat, 0 restarts | manual workflow |
| Which build runs what (ruling 135): the shipped installer runs install, the 10 minutes under the launcher, kill and hang, phone pairing and command, the firewall-prompt check, Wine win7 and soak B; the acceptance build (same SHA, CMake option MITHNAH_ACCEPTANCE_BUILD=ON) runs the USB package, the feed delta, the unhealthy-version rollback, the mid-apply kills, the unarmed check and soak A. CI builds both and checks that the two staged trees have the same file list and differ only in mithnah.exe; release.yml fails if the option is on and scans the release exe for the four acceptance switches and the test public key | ci.yml, release.yml, tests/acceptance/contract.json |
| CR-1, CR-2, R-3, VIS, FINAL: no blocking finding | reports |

## Residual risks to disclose to the owner

- Never run on a real Windows 7, 8 or 8.1 PC; proven only by build rules, import audit and Wine.
- Never run on a real weak PC; cold start and slow-disk timings are estimates.
- No real phone, router or mosque Wi-Fi tested; only emulated Chromium and WebKit. Old iPhones may not connect (reviewer's recollection about Safari before 15.4, unverified).
- Soak is 5 real hours plus simulated years, not months.
- No real power cut, antivirus lock or USB stick tested; Windows shutdown and cancelled shutdown are untested.
- Online update on Windows 7 is unproven. From memory, unverified: TLS 1.2 may be off by default there. USB update is the supported path.
- The LAN link is plain HTTP; someone on the same Wi-Fi who captures a phone's token can use it until that phone is removed.
- The installer is unsigned, so Windows will show a warning on first run.
- Religious content and event dates have not been reviewed by a scholar.

Bring me Step 0 failures if any, CR-1's result before wave 2 merges on top, and everything else at the end.

### Carried into 7-INT commit 3 (from rulings 104-105, U1 commit 9a11b5e)
- app/integration/phone_dashboard.cpp:194 uses `wall::timeWarningFor(bits)` (app/wall/wall_state.h): ClockDate → "clock_behind", ZoneOffset → "tz_mismatch", None → "none" (NoTimeSource is never returned for time bits).
- A test that the app never reports healthy without a time source (ruling 105).
- Ruling 112: the phone dashboard does not list the four removed toggles; a test against the page's settings list.
- CR-1d: the app's back-off at kMaxDiscards = 3 discards in a row is a required test of commit 3.
