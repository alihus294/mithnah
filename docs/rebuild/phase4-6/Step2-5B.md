## Status

Work order 5B (phone page and contract tests): PASS against the strict mock wall, PARTIAL against the real remote-testhost, because the testhost is a snapshot of 5A's uncommitted tree. Two local commits, not pushed: `41eab3b` (page, tests, mock) and `54180cc` (testhost adapter, real-library data, READMEs). `origin/rebuild` already shows `41eab3b`, so the main session or another agent pushed that one. `54180cc` is local only.

| Check | Result |
|---|---|
| node:test units (`unit/*.test.mjs`: core.js logic + static CSP/size/forbidden-API rules) | PASS, 19 of 19 |
| Playwright, strict mock wall, Chromium (Pixel 7) + WebKit (iPhone 13), final run | PASS, 124 passed, 0 failed, 0 skipped (2.7 min) |
| Playwright, real `remote-testhost`, same two profiles, final run | PASS, 74 passed, 0 failed, 50 skipped (2.1 min) |
| Size report | PASS: total 67,681 B (44.1 % of the 150 KB budget), gzip 20,041 B |
| Zero external requests | PASS on both backends; also enforced by an autouse fixture in every test |
| CSP | PASS: no violation event or console message in any test; the page runs under the exact S9 header |

Of the 50 skips, 25 specs × 2 profiles need mock-only hooks (hold or inject pushes at a chosen rev, mute a socket, stop and start the server, make the wall's clock or prayer data deterministic). They are `requireMock` or `test.skip`. Notable skips on the testhost:
- Wrong-code lockout and rate-limit UX.
- 4409 replaced and the 4503 `server_full` wait.
- The `ifRev` conflict path.
- The out-of-order per-topic push rule.
- Duplicate-key frame rejection by the page.
- Hostile text shown as text.

## Evidence

Tail of the final testhost run (`tests/e2e/run-testhost.sh`):
```
  50 skipped
  74 passed (2.1m)
```
Tail of the final mock run (`tests/e2e/run.sh`):
```
  124 passed (2.7m)
```
Size report:
```
app.css           7528 B   gzip   2225 B
app.js           36057 B   (gzip 10.5 KB)
core.js          11297 B   gzip   4061 B
index.html       12730 B   gzip   3188 B
total            67681 B   gzip  20041 B   budget 153600 B (44.1 %)
```
The app.js row is approximate: the first row is from an earlier run, and I read app.js's size off the total.

What the checks of the work order cover, all passing on both backends unless listed as mock-only above:
- **Pairing:** by `#p=` fragment, by 6-digit code (ASCII, Arabic-Indic and Persian digits), wrong code with attempts left, closed pairing, malformed fragment, resume after reload, revoked token.
- **Fragment handling:** the fragment is removed from the address bar and history at once, the pair token is not in storage or cookies, and the device token is never in a URL.
- **Every control:** slideshow next, prev, first, last, goto (clamped), blank (explicit `on`) and close. Tracker open, rakahs 2/3/4 (open vs setRakahs), next through tasbih, prev, reset and close. Close, reset, clear announcement and forget use two taps.
- **Library:** tabs, paging by 60, folded search (unvoweled "كميل" finds the voweled title), unreviewed badge, open on the wall.
- **Announcement:** edit and save (invisible characters stripped, trimmed), 240 code-point limit, draft kept against pushes, clear.
- **Settings and location:**
  - Hijri correction.
  - City search.
  - Far-move confirmation sends `confirmFar` only after a yes.
  - Manual coordinates with Arabic digits.
  - `time.sync` proposes only, with a wall clock advanced by 10 min giving `wall_confirm`.
  - Forget this phone.
- **Revoke:** pairing screen at once, no retry loop.
- **Reconnect:** a real testhost restart on the same port and data folder; the phone resumes and follows the new epoch.
- **Page properties:** targets of at least 52 px, base font at least 18 px, no horizontal overflow, no geolocation or wake-lock calls, no inline script or style, no `style=` attribute in the live DOM.
- **Protocol conformance:** the mock validates every frame the page sends against `ClientMessage`, and every frame it sends against `ServerMessage`, with ajv. Any violation fails the test.

## Files written (all absolute under /home/ali/work/mithnah)

- `remote/web/index.html`, `app.css`, `core.js`, `app.js`, `README.md`.
  - Flat file set the 5A embed glob picks up: `index.html` is served at `/`, the others at `/<name>`.
  - Plain ES2015, no build step, no font, no external request.
  - Tabs: home, controls, library, settings.
- `tests/e2e/`:
  - `package.json` and `package-lock.json`, with `@playwright/test` pinned to 1.66.0, plus `ajv` 8.20.0 and `ws` 8.23.2.
  - `playwright.config.mjs`.
  - `run.sh` (mock) and `run-testhost.sh` (real testhost).
  - `size-report.mjs`.
  - `.gitignore` and `README.md`.
  - `harness/`: `mock-wall.mjs`, `walls.mjs`, `fixtures.mjs`, `data.mjs`, `testhost.mjs`, `testhost-supervisor.py`.
  - `specs/`: `pairing`, `home`, `controls`, `library`, `settings`, `reconnect`, `page` (`.spec.mjs`).
  - `unit/`: `core.test.mjs`, `static.test.mjs`.
- Tarball SHA-256 and licences of the pinned npm packages are in `tests/e2e/README.md`. The ajv set is recorded in `remote/protocol/README.md` section 11.

## Facts verified vs assumed

Verified by running them:
- Page behaviour on Chromium and WebKit mobile profiles.
- Page against the testhost built from the 5A tree. That tree was copied to `/tmp/e2e-src` on 2026-12-12, rebuilt once more shortly before the final run, and built in `mithnah-qt-dev` as the `remote-testhost` target.
- The testhost accepted the page's frames under `checkOutgoing` (it validates its own output).
- Mock library data was aligned to the testhost's `builtInPack` (73 visible duas, 2 ziyarat, 1 taqib, tasbih, 1 custom deck; page counts as the testhost's paginator gives them).

Not verified, or assumed:
- **5A is not committed.** `remote/server` and `tests/integration/remote` were untracked when I built, and still changing. A later 5A commit can change behaviour; rerun `tests/e2e/run-testhost.sh`.
- The page was never run on a real phone or against Windows CI. CSP `connect-src 'self'` matching `ws://` worked on Playwright's WebKit; the open item 3 real-device check on older iOS Safari is still owed.
- The testhost tests only run on Linux docker. Nothing here runs on Windows or Wine.
- The page's size limit is judged on raw bytes (the server serves them uncompressed).
- CI wiring is not done: I did not touch `.github/workflows` (6C's). `tests/e2e/run.sh` and `run-testhost.sh` are the entry points a job would call; they need docker and `mithnah-qt-dev`.

## Open items for the director

1. **Push `54180cc` and re-run against the committed 5A.** I did not push (my rules forbid it). Pushing is for the main session.
2. **Mock-only skips on the testhost.**
   - Several could be neutral now: 4409 replaced (3 pages, same device) and `server_full` need 5A's real limiter; the tracker follow via `ctl wall tracker.*` (no `prayer`/`displayOnly` hooks exist).
   - The testhost also lacks a way to hold pushes. Say if you want 5A to add a control for any of these.
3. **Findings that bear on 5A or the README**, from running the real server:
   - **Page counts:** the testhost's paginator gives ceil(lines/2)+1 pages (kumayl 12), which is not the "one page for tasbih" layout. The tasbih deck had 2 pages there; the real paginator in the app (4-3) must give one.
   - **Default location:** the testhost starts in Iraq, not at Qatif, so location tests set their own base city first.
   - **Location rate limit:** 1/s, burst 2, as the README says. The page shows the wall's `messageAr` plus the wait; it does not auto-retry.
   - **City rows:** real cities have an empty `adminAr`; the page shows name plus country code.
   - **Rakah change while open:** `tracker.setRakahs` resets the tracker to rakah 1 on the real server; my page uses it only when the tracker is open.
4. **Page decisions to confirm** (these are mine, not in the README):
   - **Button debounce:** a button ignores taps while its own request is in flight (not a fixed 250 ms debounce).
   - **Navigation `ifRev`:** navigation commands carry no `ifRev` (to avoid conflicts from double taps); only close and reset do.
   - **Time sync:** `time.sync` is offered in settings and from the clock-warning banner. Outcomes are explained in Arabic and nothing is applied by the page.
   - **Default device name:** "هاتف" plus a random three-digit Arabic number, used only for fragment pairing.
   - **QR in a loaded page:** a QR opened inside an already loaded page re-pairs via `hashchange`.
5. **Dependencies and toolchain:** `ws` 8.23.2 (MIT) is a new dev dependency of `tests/e2e` only; it never reaches the shipped app. `ajv` 8.20.0 is shared with `tools/protocol`. The Playwright image and `@playwright/test` are both 1.66.0.
