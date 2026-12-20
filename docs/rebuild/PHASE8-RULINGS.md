# Rulings 316–612 (after 1.0.0's first release run; phase 8)

Continues `PHASE7-RULINGS-2.md` (rulings up to 315). The text of each ruling is as the director gave it.

Dates: the day shown is the day the director saw when ruling. For rulings 316–330 the exact day was not recorded; they fall on 2026-12-15 or 2026-12-16.

---

## 2026-12-15/16 — the v1.0.0 release run failed on ctest (run 49562409310)

316. **Cause accepted: the test is wrong for a keyed build; the product is right (ruling 14).** No shipped file changes. Correction to the report: `rehearsal.yml:127-128` only passes the public keys to `rehearsal.py prepare` to verify the feed. It builds nothing and runs no ctest, so the rehearsal is not affected.

317. **Fix (a), tests only; (b) is rejected** (it hides a test from the release build). In `test_update_package.cpp`, chosen at compile time by the generated macros:
     - no key configured: today's assertions, unchanged;
     - keyed build: `productionTrustedKeys()` holds exactly the configured slots, in order A then B, and no other; and a good package signed by the committed test key is refused under the production keys, with the "untrusted signature" code, not `kNoTrustedKey`.
     The test prints which branch ran.

318. **Yes to a keyed job in `ci.yml`.** A tag must never be the first time the release configuration is tested.
     - It configures as `release.yml` does: key slots A and B, and the feed URL flag.
     - The key pair is generated inside the job and the private half is thrown away. It never uses the committed test keys or the owner's variables.
     - It runs the whole ctest and fails unless the output shows the keyed branch of ruling 317 ran.
     - `release.yml` gets the same "keyed branch ran" check after its ctest. That is the only change to it.

319. **Tier:** one critical-builder (opus/medium), because update trust is the security core and a weak keyed assertion would hide a wrong trusted key. Review is by the critical-reviewer who read `core/update`, continued if alive. Then the path check of ruling 269, then push.

320. **R moves: R2 = the pushed head with this fix.** The version stays 1.0.0. R2 counts when:
     - full `ci` is green on R2 (acceptance, wine, e2e and the new keyed job included); the release workflow alone is not enough;
     - `FINAL-TABLE.md` gives the be723fe..R2 diff stat showing only docs, `tests/`, `tools/ci` and `.github`, and lists the failed release run as it happened.
     Soaks, reviews and the ruling 311 diagnostic carry over from S and be723fe (as in ruling 254). An e2e failure on R2 with the ruling 311 signature (1006 after a 4403 in the capture or log) is the known issue: one rerun, and it is recorded. Anything else comes to the director.

321. **Tag: recommend to the owner to move `v1.0.0` to R2** (delete the remote tag, re-tag annotated, push). It is his decision, asked now and executed only after ruling 320 is met.
     - For it: no release or draft was ever created, no asset exists, and nobody could have installed from it. Skipping to 1.0.1 would shift the whole plan of rulings 255 and 257.
     - Before re-tagging, confirm again that the failed run left no draft release and no assets.
     - The move is written in `FINAL-TABLE.md` with both SHAs.
     - If the owner says no, the alternative comes back to the director: a first release numbered 1.0.1.

322. **Order:**
     1. Fix and keyed job (ruling 319).
     2. Review, path check, push.
     3. `ci` green on R2; the FINAL-TABLE entries.
     4. The owner's yes; the tag moves.
     5. The release run. Its ctest must show the keyed branch ran. Then signing and publishing go on as in ruling 257.

323. **Point 1: option (a). The keyed job keeps the feed flag**, because the job exists to build the release configuration and dropping the flag would leave half of it untested. Conditions:
     - The guard `test_the_ci_workflow_keeps_the_feed_empty` parses the YAML. It allows `MITHNAH_UPDATE_FEED_URL` only inside the job `keyed-release-config`; every other job must still keep the feed empty (ruling 253 holds for them).
     - The value in that job is a literal on a reserved host, e.g. `https://feed.invalid/latest.json`. It is never the repository variable and never the real feed, so no CI test can reach the real feed. The guard asserts both: the host ends in `.invalid`, and there is no `vars.` reference to the feed in `ci.yml`.
     - The guard's own test gets cases for: the flag in another job (fails), the real URL or the variable in the keyed job (fails), and the allowed form (passes).
     - Scope grows by that one file, `tools/ci/test/test_check_release_feed.py`.

324. **Point 2: the deviation is accepted.** `release.yml` expects "keyed" when `KEY_FLAGS` is non-empty and "default" when it is empty. The unkeyed path behind `MITHNAH_RELEASE_WITHOUT_UPDATE_KEY=true` is an existing, deliberate allowance and stays. What matters is that the branch matches the configuration, and that a mismatch fails the run.

325. **`kBadSignature` for the test-signed package under production keys is accepted** as the "untrusted signature" code of ruling 317.

326. **Order from here:**
     1. The same critical-builder amends per ruling 323, and the `tools/ci` suite is run with its real output (184 or more tests, 0 failures).
     2. The critical-reviewer reads the whole change from 2a3b1e7; then the path check; then push.
     3. The first compile is `ci` on the push. That is acceptable because the tag does not move until ruling 320 is met. A compile error is a mechanical fix by the same builder, with the reviewer reading the delta. Any failed assertion in the keyed job comes to the director before a fix, since it would mean the keyed build does not trust what was configured.

327. **Findings 2 and 3 go in now, before R2. Finding 1 waits for 1.0.1.**
     - **2 now:** a release whose compiled-in key differs from the owner's variable can never accept an update, which means a manual reinstall on every wall. The check is cheap and sits in the release itself. After configure, `release.yml` requires the generated header to contain exactly `$KEY_A` and `$KEY_B` (an empty B means an empty slot), as ci's keyed job does.
     - **3 now:** `-D\s*` in the guard, with a test case for the spaced form.
     - **1 in 1.0.1:** the keyed ci job signs a small package with its fresh slot-A key before deleting it, and the product must accept it. It can wait because, with finding 2 in, the compiled key equals the variable the owner verified (ruling 252), and the first rehearsal proves acceptance with the real key end to end before any mosque is told (ruling 258). It joins the 1.0.1 list beside ruling 302; 1.0.1 stays tests and CI only.

328. **One more push, not two.** The same critical-builder prepares 2 and 3 locally now. Nothing is pushed until ci run 49570224242 on cbdcd02 has finished; it is not cancelled, since it is the first compile. A compile error from that run is fixed in the same commit (ruling 326). The critical-reviewer reads the delta from cbdcd02; the `tools/ci` suite is run with its real output; then the path check, then push.

329. **R2 is that pushed head, not cbdcd02.** Ruling 320 applies to it unchanged: full green ci including `keyed-release-config`, and the be723fe..R2 diff stat showing no shipped file.

330. **A failed assertion in the keyed job on cbdcd02 still comes to the director before any fix** (ruling 326). So does a release-run failure of the new header check after the tag moves: that would mean the configure did not compile what the owner set.

Record: R2 = 4312785; v1.0.0 was moved to it, signed with key A and published.

---

## 2026-12-17 — the usability audit (owner: is the app right for elderly, non-technical people?)

331. **Approved as a read-only audit of 1.0.0 as published (tag v1.0.0 = 4312785).** It runs beside the 1.0.1 work and delays nothing. No file is edited, and nothing is committed or pushed in this task.

332. **Scope: the nine surfaces, but judged by journey, not surface by surface.** An elderly novice meets tasks, not files. Four roles: the worshipper reading the wall from a distance; the operator on a normal day; whoever installs; the operator when something goes wrong. Journeys:
     - J1: USB stick to a wall showing the right times (installer, SmartScreen, admin or firewall prompts, onboarding);
     - J2: pair a phone;
     - J3: one everyday change from the phone, and one from the wall's own settings;
     - J4: power cut or restart, with nobody touching anything;
     - J5: no internet, or a wrong PC clock;
     - J6: an update arrives (what is seen, and what must be done);
     - J7: an error appears (the catalogue: does the message say what to do, in plain Arabic);
     - J8: reading the wall (text height against screen height, contrast, Arabic rendering, crowding).
     Out of scope: redesign proposals, and anything about content correctness.

333. **The rubric is fixed before dispatch and sits verbatim at the top of every prompt.** The coordinator's rubric, plus:
     - whether the wall needs a keyboard or mouse at any point;
     - anything to remember or type (codes, PINs);
     - time limits (pairing code expiry, overlays that close by themselves);
     - reading load per screen;
     - one term per concept, and consistent numerals;
     - feedback after every action;
     - meaning carried by colour alone;
     - phone pages at a large system font (130-200 %) and at 360 px width.
     Each finding is recorded with these fields:
     - severity: Blocker (cannot finish alone) / Major (finishes with help, or is likely to err) / Minor (friction);
     - evidence kind: MEASURED (a number: px, contrast ratio, step count) / READ (path:line) / INFERRED;
     - a path:line or a screenshot name;
     - fix size S/M/L, and whether it touches shipped source or docs only.

334. **Split and tiers: five agents, all sonnet/high, read-only (the `reviewer` type).** The UI is non-critical, and this is judgement, so not haiku.
     - A: J1 plus the operator guide (installer, SmartScreen, onboarding, FOR-MOSQUE-OPERATORS.md).
     - B: J8 and J4 (wall display sources and the existing goldens; it computes contrast and relative text height).
     - C: J2, J3 phone side and the phone half of J7 (`remote/web`). It may serve the pages with the mock wall and take Playwright screenshots locally if node is there; otherwise it writes "not shown".
     - D: J3 wall side, J5, J6 and J7 (settings and overlays, the errors catalogue, update and offline behaviour).
     - E, after a barrier: one refuter for all Blocker and Major findings pooled (CONFIRMED / REFUTED / UNCERTAIN, with path:line). Minors are not refuted.
     The coordinator makes the surface map with Glob/Grep and gives each agent its exact paths. No scouts and no judge.

335. **Screenshots: existing evidence only.** That means the goldens, the e2e and Wine CI artifacts, and C's local phone captures. No new CI run and no new harness in this task. A surface with no picture is marked "no screenshot; judged from source".

336. **It runs as a workflow** (the standing opt-in): A-D in parallel, a barrier, then E. Every agent has an explicit model, effort and schema. Before dispatch, the owner is told the count (5) with one line each.

337. **The coordinator merges the results and writes the answer; the director rules on the ranking** and on what is a 1.0.2 candidate and what is later, before the owner sees it. 1.0.2 already has five items; a UI change also costs goldens and acceptance, and that is weighed then.

338. **Honesty conditions on the answer to the owner (in Arabic, in chat; a file only on a later ruling):**
     - no single yes or no: one verdict per role and journey;
     - REFUTED findings are dropped; UNCERTAIN ones are shown as uncertain; INFERRED ones are labelled;
     - what the audit cannot show is said plainly. This is an expert read of code and pictures, not a test with people. Whether an elderly operator really manages can only be shown by watching two or three of them do J1-J3 without help. That is recommended to the owner as his action, with a one-page script offered;
     - strengths are listed only where there is evidence, by the same rule as gaps.

339. **No fixes in this task, not even docs.** The result goes to the owner first; which gaps are worth a release is his priority call. After his answer, each accepted item comes back to the director for its tier and release.

340. **Ranking, by what the mosque suffers, not by fix size:**
     1. **Wall dark or blocked with nobody there:** G1 (the sign-in screen after a power cut) and B2 (a stick left in gives a keyboard-only prompt at every start). B2 moves up from G4: ruling 240 tells installers to use a stick, and the wall has no keyboard.
     2. **Wrong times shown as right:** G5 (B3, D6, D4). For a mosque this is worse than a dark wall.
     3. **Reading the wall:** G2. The five times are the product, at 3.3 % of screen height.
     4. **Errors that do not say what to do:** G3.
     5. **Phone:** G6. C1 is a feature that fails silently.
     6. **USB and update feedback:** D7, D8.
     7. **Install guide:** G8.
     8. **Typing and PIN:** G7.

341. **One check before the owner sees it (read-only, the coordinator's):** does the B2 prompt time out by itself and let the wall show? Give the path:line. If it never times out, B2 is listed under rank 1 as "the wall stays blocked", and its fix is a 1.0.2 candidate. If it does time out, B2 is 1.0.3.

342. **Recommend to the owner, now, docs only (needs his yes; no release):**
     - G1: auto sign-in, and BIOS power-on after AC loss;
     - "take the stick out after installing";
     - A3 (the UAC prompt names "Windows Command Processor"; a non-admin account needs a password) and A4 (antivirus quarantine);
     - A5 (the guide names things that are not on screen);
     - A1 split in two: **a one-page printable Arabic card now** (install, pair, after a power cut, who to call), placed on the stick and as a release asset; shipping the guide inside the installer is later;
     - D9, only if the phone can already set the mosque name and the announcement: the card says "type it from the phone".
     Tier after his yes: DOC or a builder (sonnet/high), then R-3 and the path check.

343. **Recommend as 1.0.2 candidates, small and shipped, beside its five items:**
     - C1, C3, D2, D3, B11;
     - D4's false "confirmed", only if its plan shows size S (a message that says something untrue outranks a missing one);
     - B2, by ruling 341.
     D3 needs the owner to say who "support" is. B11 costs a golden at 1366×768. If the owner accepts more than about seven items, 1.0.2 is split, and the five existing items go first.

344. **Recommend for 1.0.3, named "reading and recovery":**
     - G2: B8-B10;
     - the rest of G5: B3, D6, D5;
     - D1, D7, D8, C7;
     - G7: D10, and D9 on the wall;
     - notable minors: C20, B13, D20, B4, A12 and the terms (A9/C13/D17).
     G2 changes the look of the wall. It starts with a short layout proposal as pictures, which the owner sees before any build, and then goes to the director for tiers. C7 comes first inside 1.0.3: large phone fonts are exactly this audience.

345. **The answer to the owner (Arabic, in chat), in this shape:**
     - **The verdict by role.**
       - Install on the happy path, and the phone's daily use: good, with evidence.
       - The worshipper reading the five times from a distance: not yet.
       - The wall recovering by itself after a power cut or a bad clock: not yet.
       - When something goes wrong: an elderly operator will need help.
     - **The ranking of ruling 340**, with the sizes.
     - **Evidenced strengths**, briefly.
     - **C6 as uncertain.** The six downgraded items are not presented as major.
     - **What was not shown:** nothing ran on Windows, there was no distance test, and no real users.

346. **Two owner actions to recommend, since no agent can do them:**
     - One hour on a real PC: pull the power and watch what comes back (G1, B2); and see the UAC and SmartScreen prompts as a user would (A3).
     - Watch two or three elderly operators do J1-J3 from the card without help. A one-page script is offered.
     The recommendation is to do both before any mosque is handed a stick. The decision is his.

347. **Ruling 339 stands: nothing is fixed until he answers.** The rehearsal and 1.0.1 go on unchanged. After his answer, each accepted group comes back to the director for its plan and tier.

348. **B2 goes to 1.0.3, and "blocked for about 10 minutes at each start" is the wording for the owner.** *(Withdrawn in part by ruling 372: the fact it rests on was wrong.)*
     - In ruling 340's ranking, B2 leaves rank 1 and returns to rank 6 beside D7 and D8. The wall recovers by itself, so it is no longer "dark with nobody there".
     - The docs line "take the stick out after installing" stays in ruling 342. It is still the cheapest cure, and ten minutes of a blocked wall can cover a prayer time after a power cut.
     - The answer to the owner says the auditors' "no timer" was wrong and was corrected from the source. It is a READ correction, by the same honesty rule as ruling 338.
     - Nothing else in rulings 340-347 changes.

---

## 2026-12-17 — the owner: "meet with all the agents you need, with Fable, and fix them all"

349. **Releases. This amends rulings 343-344.** The scarce things are the owner's signings and the rehearsal nights, so the small fixes ride with 1.0.2 and are not split off.
     - **D0, now, no release:** the docs and the card (ruling 342).
     - **1.0.1:** unchanged, tests and CI only (rulings 255, 302, 327). One CI addition: `release.yml` attaches the printable card as a release asset.
     - **1.0.2:** the five existing items, built first, plus the small fixes: C1, C3, C20 (phone); D2, D3, B11 (wall); D4's false "confirmed" if its plan shows size S.
     - **1.0.3 "recovery":** G5 (B3, D6, D5, the rest of D4), D1, D7, D8, B2, C7, G7 (D9, D10), B4.
     - **1.0.4 "reading":** G2 (B8-B10), B13, D20, A12, the terms (A9/C13/D17), and every remaining visual minor, so the goldens are redone once.
     - If the owner has approved G2's pictures before 1.0.3's builders finish, 1.0.3 and 1.0.4 ship as one release.

350. **All 80 findings get a disposition.** First, the coordinator makes one table: finding, files, release, or "no change, because …". A remaining minor joins the batch that touches its files. A minor that needs a judgement comes to the director in one list, not one by one.

351. **Order and interleaving:**
     1. Now, in parallel: D0; the table of ruling 350; the two design meetings (drafting only, no code); plans for the 1.0.2 small fixes.
     2. 1.0.1 goes first and alone: its commits, tag, publish and the first rehearsal. No product commit sits under the 1.0.1 SHA. Product work may be committed locally on top once that SHA is fixed, and is pushed only after the tag.
     3. The rehearsal result comes to the director (ruling 258). If it fails, product work continues locally, but nothing is published until the director rules.
     4. 1.0.2: as ruling 257 step 5 (ci, acceptance, soak B once, sign, publish, rehearsal by delta and by full package).
     5. 1.0.3, then 1.0.4, each with the same gate.
     The guide and the card are updated in each release so that they match the screen (A5).

352. **Two design meetings, with Fable as the approver.** Each is 2 critical-builder drafts (opus/medium; "simplest" and "most robust"), one judge (opus/medium, fresh context), one merge (critical-builder), then the director's review as the verdict of record in place of the second judge. That is 4 agents per meeting, at most 2 rounds.
     - **M-G2, the wall layout:** the size of the five times against the clock; the text-size setting that the 150-px floor cancels; the warning rows; 1366×768 and 720p; with the event strip shown. Output: a numeric spec (percent of screen height at each resolution) and pictures.
     - **M-G5, the untrusted clock:** what the wall does and shows when the time cannot be trusted (dead CMOS while offline, clock ahead, zone-only mismatch); what it may remember across a power cut; and what must never be shown as confirmed. Wrong prayer times are this product's critical area.

353. **G2 pictures still go to the owner before any build (ruling 344 stands).** "Fix them all" approves fixing, not a particular look. It is made one easy decision: the recommended layout and at most one alternative, as pictures at 1080p and 1366×768 beside today's, and he answers yes / A / B. Nothing else waits on this. *(Amended by ruling 385.)*

354. **D3 without a number:**
     - no number is hard-coded;
     - wherever a message says "contact support", it shows the contact already configured (the one F1 has), by name and number;
     - when none is set, it says "اتصل بمن ركّب الشاشة" with the support code;
     - the contact is set from the existing settings, not in the first run, so onboarding stays one action;
     - the card carries a blank line "رقم المسؤول: ____" to fill by hand;
     - if the owner later gives a central number, it becomes a profile default in content, with no code change.

355. **Tiers, D0 and 1.0.2:**
     - D0: one builder (sonnet/high) for the guide and the card; R-3 reads; path check. Every statement about Windows that nobody has seen is worded as untested, or checked by the owner (ruling 346).
     - 1.0.2 item five and the other four existing items: as already ruled (rulings 257, 301, 305, 314).
     - Phone batch (C1, C3, C20, in `remote/web`): a builder (sonnet/high), after item five has landed, because both touch `app.js` and a file has one writer. A reviewer (sonnet/high) reads it.
     - Wall batch (D2, D3, B11): a builder (sonnet/high) and a reviewer (sonnet/high); B11 gets its golden at 1366×768.
     - D4: a critical-builder and a critical-reviewer (time trust).

356. **Tiers, 1.0.3:**
     - G5: critical-builder from M-G5's plan; critical-reviewer.
     - D7 and D8 (update): critical-builder; reviewed by the critical-reviewer of `core/update`.
     - D10 (PIN recovery, auth): a critical-builder drafts the plan, the director reviews it, then build and critical review.
     - D1 (about ten call sites), B2, B4, C7: builders (sonnet/high) on disjoint files; reviewers (sonnet/high).
     - D9: the plan first compares an on-screen keyboard against "type from the phone, plus a layout hint on the wall". The director picks before any build.

357. **Tiers, 1.0.4:** builders (sonnet/high) from M-G2's approved spec; a reviewer (sonnet/high); goldens regenerated in CI and read by the reviewer picture by picture. At the end, one completeness critic (reviewer, sonnet/high) checks the table of ruling 350: every finding is fixed with a path:line, or closed with a reason.

358. **Every phase runs as a workflow with explicit tiers** (standing opt-in). The usual rules apply: a plan drafted by an Opus worker gets the director's review; deterministic checks first; at most 2 fix rounds; the path check before each push; a release verdict by the critical-reviewers as before.

359. **Evidence rule for these fixes:** each one carries a test or a golden that fails without it. For the phone that means Playwright at 360 px and at 130 % and 200 % font (C7). For the wall it means goldens at 1080p, 1366×768 and 720p. A fix with no possible test says so and is read by the reviewer on source.

360. **What agents still cannot show (ruling 346 stands, recommended again):** the real-PC power-cut and prompt check (best done once D0 is written, to verify the card), and watching two or three elderly operators (best done after 1.0.4). Both are the owner's.

361. **Next director calls:** the D0 text if it has open wording points; the plans of the 1.0.2 small fixes; each meeting's merged plan; the first rehearsal's result.

### Work orders for 1.0.1

362. **1.0.1 holds (a)-(e), plus the version line.** `CMakeLists.txt:3` goes to 1.0.1; that is "the version bump" of ruling 255. It is the only shipped line that may change. The builder greps for any other place that carries the version and reports it; nothing else is edited without a ruling.

363. **(a) Contention test in CI (rulings 231(a), 223, 237).** Scope: wire the existing self-test `tools/ci/test/contention_plan.tests.ps1` into `ci.yml` on the Windows job that already runs `footprint.ps1`. The step must run and pass, never skip, and any failed case fails the job. There is no change to `contention_plan.ps1` or the footprint measurement unless the self-test fails; in that case stop and bring it to the director.

364. **(b) `test_remote_flood` hardening (rulings 28, 250, FINAL).** Known signature: three failures after 0769883, all on Linux, the non-readers did not get in, `pings: 0`; accepted as "test cliff under load", consistent but not proven.
     - Tests only. Nothing under `remote/server` changes.
     - First the cause, from the three failed logs listed in `FINAL-TABLE.md` (ruling 250's list): why the non-readers were not admitted. If it is the test's own budget or scheduling, fix that as in ruling 28 (enough tries, a growing random pause, a deadline of its own).
     - The assertions of ruling 28 stay as strict as they are: under the 400-thread attack a paired phone waits at most 1 s, and memory stays bounded.
     - If the cause is in the server, stop: it comes to the director and is not fixed in 1.0.1.
     - Evidence: the test is repeated in ci on Linux and Windows (`--repeat until-fail:N`, with N chosen so the step stays under about 5 minutes), and that is kept permanently.

365. **(c) Ruling 302.**
     - The frame and close capture moves into the regular `reconnect.spec.mjs`.
     - The spec waits for the debounced browse before the revoke.
     - Until 1.0.2's item five lands, the "expired" wording is accepted only when the capture shows the lost close frame (1006 after a sent 4403); otherwise the revoked wording is required.
     - Delete all of: `.github/workflows/diag-revoke.yml`, `tests/e2e/diag/` (spec, config, `slice-logs.py`) and `tests/diag/request-revoke.txt`.

366. **(d) Ruling 327 finding 1.** In `keyed-release-config`: before the private half is deleted, sign a small package with the fresh slot-A key, and the keyed build must accept it through `productionTrustedKeys()`. A package signed with the committed test key must still be refused. The private key is deleted in an `always()` step and never uploaded.

367. **(e) The card.** `release.yml` attaches `docs/card/card-ar.html` as a release asset and fails if the file is missing. D0 must be reviewed and committed under the 1.0.1 SHA first. The `tools/ci` tests that list the expected release assets are updated.

368. **Updating from the published 1.0.0: no new mechanism, three checks.**
     - `release.yml` already builds `Mithnah-1.0.0-to-1.0.1-delta.mup` against the published `Mithnah-1.0.0-full.mup` and checks it. The release run must show that step ran with base v1.0.0, not "no earlier release".
     - Read-only, by R-3 (it knows `rehearsal.py`), before the publish: now that the feed carries a delta, is the `.part` prefix that `prepare` places a prefix of the package a 1.0.0 wall will actually choose, and does the evidence say whether the delta or the full package was applied? If not, a `tools/ci`-only fix goes into 1.0.1.
     - In the first rehearsal, "applied by delta" is the expected path. A `base-mismatch` fallback to the full package that ends healthy is still a pass of ruling 242, but it comes to the director as a finding: it would mean the installer's files differ from the full package. *(Amended by ruling 415 for the two-wall workflow.)*
     This refines ruling 255: the first rehearsal is by delta; the full-package path from 1.0.0 is shown at 1.0.2, as ruled.

369. **Split and tiers. `ci.yml` has one writer at a time, so the two run in sequence.**
     1. Builder (sonnet/high): (a), (c), (e) and the version line. R-3 continued reads it.
     2. Critical-builder (opus/medium; the one who wrote the keyed job, continued): (d) and (b). One critical-reviewer, continued, reads both (update trust and the server's flood guard).
     Real-check line for both: run what runs locally (the `tools/ci` suite, the e2e unit tests, actionlint) and report the output. The C++ and ps1 steps first run in ci on the push, and each says so.

370. **Gate for 1.0.1 (ruling 257 step 3):**
     - reviews accepted; path check; push; full ci green on the SHA;
     - `FINAL-TABLE.md` gets the v1.0.0..R(1.0.1) diff stat, showing that the only shipped change is `CMakeLists.txt:3`. On that basis the soaks carry over and no new soak runs;
     - the owner signs; publish;
     - the rehearsal the next night, with its result to the director;
     - the "online update is not yet proven" line stays until that ruling (ruling 258).

### The judgement list of the audit table

371. **The table's assignments are accepted** (C4, C8, C11, C12 to 1.0.2; A15 and C6 to D0). In 1.0.2 they join the one phone batch of ruling 355, after item five, and each must be size S; one that turns out larger moves to 1.0.3 without a new ruling. C12 follows D2's rule: an error stays long enough to read, or until tapped. On the ten points:

     1. **D25 (splash without words): 1.0.3, as a picture, not as text.** The words are drawn into the splash image at build time, so the launcher shapes nothing. If the splash cannot show an image, it comes back to the director before anyone attempts the size-L route.
     2. **D18 (support code in Latin digits): no change; closed.** Reason: the code is read out to a supporter and searched in the logs and the catalogue, which are Latin. The card says "اقرأ الرقم كما هو".
     3. **B7 (crash-loop splash): 1.0.3, with D25, by the same means.** A second prepared picture says the wall is restarting and whom to call (the wording follows ruling 354, with no number baked in). The launcher is critical: critical-builder and critical-reviewer, as for ruling 257's launcher item.
     4. **B14 (the zero as a diamond): not a defect in itself; it becomes an input to M-G2.** The small zero is the weakest digit at a distance. M-G2's pictures must show a time with zeros (١٠:٠٠) at each resolution, and the spec says whether the digit font or size changes. No separate fix.
     5. **B17 (Bold weight): the same, an input to M-G2.** A Bold face is bundled only if the approved spec needs it for the five times, and only after the font licence and the size are stated. Otherwise it is closed.
     6. **C2 (one tap changes the city): fix in 1.0.3, under the "wrong times" theme.** A slip here changes the mosque's prayer times. The existing second-tap pattern of the destructive phone actions is used, and it names the city. Critical-reviewer, because it affects the times.
     7. **C5 (the typed-address fallback): 1.0.4, bounded.** Only the cheap part: a larger, grouped address and code, nothing shown that need not be typed, and a line on the card. Discovery without typing is not attempted; if the bounded fix is not enough, the rest is closed as accepted.
     8. **B5 (every config file corrupt, so onboarding reopens): accepted as a risk; closed.** It stays in RESIDUAL-RISKS at very low. The card's "after a power cut" part gets one line for it: "إن ظهرت شاشة الإعداد من جديد، اختر … أو اتصل بالمسؤول".
     9. **C6 (UNCERTAIN): one conditional line in D0** ("قد يظهر على بعض هواتف أندرويد …"), marked in the table as unverified. It goes on the owner's real-device list of ruling 346. It is not stated as fact.
     10. **A11: corrected in D0 now** (the firewall question returns after each reinstall). The installer change, which keeps the earlier answer on reinstall, stays in 1.0.4.

     The table is updated with these dispositions and the reasons for the closed rows (D18, B5, and B14/B17 as "decided by M-G2"). The counts are then re-checked: 80 rows, each with a release or a reason.

---

## 2026-12-18

### B2 corrected (the USB question never closes by itself)

372. **B2 returns to rank 1 and is a 1.0.2 item.** In rulings 348 and 371, the parts resting on "it closes after 10 minutes" are withdrawn; the rest of both stands. The source confirms the correction: `asking_` blocks the idle close (integration.cpp:92-96), and the prompt takes Enter or Esc only (usb_prompt.cpp:15-33). The corrections to the guide, the card, the table and the owner's message are right. The message to the owner states plainly that the earlier "about 10 minutes" was our error.

373. **The fix is both, and it amends ruling 146 for the USB question only.**
     - **A timeout that answers "no".** After 5 minutes with no key and no mouse input, the question answers "no" and closes, and the wall shows. Any key or mouse movement restarts the 5 minutes, so an operator who is answering is never cut off; that keeps ruling 146's purpose. The prompt shows that it will close by itself and when.
     - **It never answers "yes" by itself.** "No" is the safe answer for both kinds of question: no update is installed and no PIN is reset. The same stick asks again at the next start or on re-insertion, as today.
     - **On-screen نعم / لا buttons that take the mouse**, large, with the keys named in Arabic words beside them. Enter and Esc keep working.
     - **Untouched:** the Windows firewall consent prompt and the place-confirm overlay (rulings 146, 193, 202), and the test switch `answerUsbQuestionsYes`.

374. **Tests:**
     - `noIdleCloseDuringAQuestion` is replaced by: the question stays open while there is input; with none, it answers "no" exactly once at the timeout; "yes" is never emitted without a person; several queued questions each get their own timeout;
     - a click on each button;
     - quit during a question (ruling 144's bound);
     - a golden of the prompt with the buttons and the closing notice.

375. **Tier and order:** the critical-builder of 1.0.2's "USB wording near prayer time" item (7-INT continued), because it is the same files (`app/integration`) and a file has one writer, and because the prompt guards updates and the PIN reset. The critical-reviewer is CR-2 continued. It is built with that item, before the small wall batch of ruling 355. 1.0.2 now has the five existing items, B2, and the small fixes; the order inside it is: the five and B2 first, then the phone batch, then the wall batch.

### 1.0.1 part 2, advisories

376. **Advisory 2: yes, now. Advisory 1: report now, bound later.**
     - **(2) linux-asan gets the repeat** (`--repeat until-fail:5`, kept under about 5 minutes). One of the three known failures was in that configuration, so the hardening is not shown where it failed until it repeats there.
     - **(1) The test prints the tries per thread** (the maximum and the spread) in every configuration, in 1.0.1. **No failing bound yet.** A bound of 10 picked without measurements could make the very flake this item removes. The bound is set in 1.0.2 from the numbers of 1.0.1's ci runs (plain and asan, Linux and Windows), at about three times the largest value seen, and it joins 1.0.2's test list.
     - Same critical-builder, tests and `ci.yml` only; the critical-reviewer reads the delta; path check; then it rides in 1.0.1's push.
     - B2 does not hold up 1.0.1 (ruling 375). 1.0.1 is complete when D0's fix round is accepted and ruling 368's read-only check by R-3 on `rehearsal.py` (the delta prefix, and delta-or-full in the evidence) has been answered. Then ruling 370's gate applies.

### Verdicts of record on the two design meetings

**M-G5, the untrusted clock**

377. **APPROVED, with the open questions settled as follows.** Rulings 12, 85, 97 and 104 and README 4.3 are amended only as far as the list says.
     - R-0, R-b (acknowledge-only under Doubt), R4 (the stamp advances only with no warning), R11 (a 1-minute quiet window when not trusted), N3 and `useWindowsTime`: yes.
     - R-a (Unset shows no prayer times, only the sentence): yes. A date before the build is certainly wrong, and a missing time is safer than a wrong one. The owner is told in one line (ruling 387); he is not asked.
     - R-c perRun: yes.
     - Phase 0 wording: the three specific strings.
     - The calmer colour and dimmed digits: no; the approved danger styling stays.
     - `lastConfirmedUtcMs`: no.
     - F10: the panel's two times refresh every second with the new countdown; the code follows README 4.3.
     - D16 moves into Phase 3.
     - Phase 5 (jump detection) and Phase 6 (setting the time at the wall) are deferred, not in 1.0.3. RESIDUAL-RISKS gets two entries: "a clock that is ahead at power-on cannot be detected without a phone", and "no paired phone and no administrator password means the time cannot be set". The card says to pair a phone.

378. **R-c+ is approved in a changed form; the Phase 1 builder confirms it before coding.**
     - As drafted (a correction of 24 h or more is dropped at reload with no flag), a PC whose clock is a day or more ahead would come back wrong with no warning.
     - Instead: a correction of 24 h or more is kept at reload but comes back unconfirmed (Doubt), through the existing ruling 97 path. The times show with «الوقت غير مؤكد» until one tap (R-b) or «نعم».
     - Test: `largeCorrectionReloadIsDoubtNeverSilent`, with the clock behind and with it ahead.
     - If this conflicts with the coupling the plan keeps (F7), it comes back to the director and is not dropped silently.

379. **Two conditions on M-G5:**
     - **Phase 3's hardware gate:** a ci step on the Windows runner shows that `control.exe timedate.cpl` opens above the wall. Windows 7 and the UAC prompt stay "not shown" and go on the owner's real-PC list (ruling 346). The text steps remain as the fallback under the button.
     - **R9 (updates while the time is unset) is not dropped.** The critical-builder of `core/update` drafts a short plan for 1.0.3 and the director reviews it. The director's lean: no automatic arming while BeforeBuild is set, because "never near prayer" cannot be kept with a clock that is certainly wrong; USB and "install now" still work.

380. **The persistence hole does not jump into 1.0.2.**
     - It needs a dead battery, a phone correction, and a power cut within about an hour of it.
     - Its fix (the single write plus perRun) sits in the same functions as the rest of Phase 1, and its result is readable only with Phase 2's Unset screen.
     - Splitting it would mean two critical reviews of the same core-time code, inside the release that is also the first delta rehearsal.
     - 1.0.2 keeps only Phase 0 (D4, as already ruled). RESIDUAL-RISKS for 1.0.2 names the hole.
     - Phases 1 and 2 are the first work of 1.0.3.
     - The recommendation of ruling 346 becomes: no mosque is handed a stick before 1.0.3.

381. **Tiers and order for M-G5 (1.0.3):**
     - Phase 1: critical-builder, then critical-reviewer.
     - Phase 2: critical-builder, then critical-reviewer, because it decides whether times are shown. The director sees every changed golden.
     - Phase 4: builder (sonnet/high), then reviewer. It follows 1.0.2's phone batch on `app.js` (one writer).
     - Phase 3: after Phases 0 and 1; builder (sonnet/high) with a critical-reviewer.
     - Phases 1, 2 and 4 run in parallel.

**M-G2, the wall layout**

382. **APPROVED. R1-R7 are ruled yes, subject to the owner's picture answers.**
     - Q2: an upcoming strip may hide, only after secondary text has reached its floors, and never on the event's own day.
     - Q3: the 0.6 suffix, yes.
     - Q6: stacked 4:3, the two-line next block, the one-line strip and the cell geometry are later; the table records them as deferred with the 4:3 figures.
     - B17 is closed with no Bold (consistent with ruling 371.5).
     - The `QEXPECT_FAIL` route for the two red tests is accepted, because Phase 3 must remove them.

383. **Three conditions on M-G2:**
     - **B14 also covers the five times, not only the clock.** The cells show ١٠:٠٠ too, and at the smallest size. The dim-colon variant is drawn in the cells with no added width. If any cell treatment costs width and breaks the "at least 1.10× per step" invariant, it is dropped for the cells and the pictures say so.
     - **M-G5's states are inside M-G2's domain.** The sweep and the scenes include `clock-unset`, `clock-doubt` and `zone-only`.
     - **File order against M-G5.** M-G5 Phase 2 and M-G2 2B/3 both write `wall_state`, `wall_model`, `wall_painter`, `wall_strings` and the goldens. M-G5 Phase 2 lands first; M-G2 2B and 3 start on top of it. M-G2 1A, 1B, 1C, 2A and 2C may run beside it. The "before" goldens of 1A are taken after B11 and M-G5 Phase 2.

384. **Goldens and pictures come from ci, not from a local container** (there is no Qt on the work machine). Phase 3's golden update and the compare sheets are produced by a ci job as artifacts. The reviewer reads the pictures before they are committed.

385. **The owner's pictures. This amends rulings 344 and 353.** Real renders need the code, so the build happens first; nothing of it is merged into a release before his answer. Who renders: the Phase 3 builder's `test_wall_compare` in ci. The coordinator shows them. At most six sheets, «اليوم» | «المقترح», at 1080p and 1366×768:
     1. the everyday screen (10:00, strip, 'كبير'); it also shows the lost tile band and the zeros;
     2. the three text sizes side by side;
     3. three warnings with an upcoming event (the strip hides);
     4. the worst corner, in two variants for Q1: 150 with the emergency 132 (recommended), and 132 everywhere;
     5. the colon, in two variants for Q5, on the clock and in the cells;
     6. between fajr and sunrise, with «الموعد القادم» (Q4), plus the shahadah palette.
     His answer is one word for the whole, since every choice has a recommended default: «نعم» takes all of them; otherwise he names the sheet and A or B.

386. **Where M-G2 is built: one question to the owner.** The 1.0.4 code cannot sit on `rebuild` under the 1.0.2 and 1.0.3 tags (ruling 351.2), and ci needs a push.
     - Recommended: a second branch `g2-layout` from `rebuild`. It is never tagged, it is rebased on M-G5 Phase 2 when that lands, and it is merged into `rebuild` only after his picture answer and after 1.0.3's tag, or with it (ruling 349's last line).
     - If he says no: M-G2 starts after 1.0.3 is tagged, and nothing else changes.
     Record: accepted; `g2-layout` was created.

387. **Tell the owner, in one message:**
     - (i) After a certain clock reset, the wall will show a sentence in place of prayer times until the time is confirmed from a phone or in Windows; a weak PC battery is the usual cause.
     - (ii) The branch question of ruling 386.
     - (iii) The six pictures will follow.

388. **Tiers for M-G2, and the order.**
     - 2A and 3: critical-builder (opus/medium). This is not by area but because one allocator defect makes every wall unreadable; Phase 3 gets a fresh critical-reviewer before merge.
     - 1A, 1B, 2B: builder (sonnet/high).
     - 1C, 2C: focused-builder (haiku/high), with the named contrast tests as their checks.
     - Reviewers: sonnet/high per phase.
     - **Release order is unchanged:** 1.0.2 (the five items, B2, the small fixes, M-G5 Phase 0, B11); then 1.0.3 (M-G5 Phases 1-4 first, then the rest of "recovery", with R9's plan); then 1.0.4 (M-G2 and the visual minors), or one release with 1.0.3 if his answer is in by then.
     - For 1.0.1: ci green on b31998e, then ruling 370's gate.

### Pace with no users (owner: nobody uses it yet, no need to wait)

389. **The rehearsal cannot be forced "at once".** The wall arms only in its real window, 02:00-03:30 Riyadh, and ruling 259 stands: no clock is touched. That is what makes the rehearsal a proof. A forced dispatch works only when started between 22:30 and 02:15 Riyadh; at any other hour it ends "not tonight's window". The owner's "no need to wait" removes waiting for users, not the product's own window. So: publish 1.0.1 when ci is green, then dispatch inside tonight's start window, or let the schedule do it.

390. **Yes, 1.0.2 work starts now.** It is committed on top of the fixed 1.0.1 SHA (b31998e) and pushed after the v1.0.1 tag. It does not wait for the rehearsal. If the rehearsal fails, the work continues but 1.0.2 is not published until the director rules (ruling 351.3).

391. **Advice only.** "No mosque before 1.0.3" stays as one line on the handover page with its reason (ruling 380). The owner decides. Nothing is gated on it.

392. **Compress by running in parallel, not by merging more.**
     - 1.0.2 stays as scoped. It is almost fully specified, and it is the release that proves the delta and the full-package paths with real product changes.
     - 1.0.3 and 1.0.4 become one release if the owner's picture answer is in when "recovery" is green (ruling 349); otherwise two.
     - Each release is published as soon as its own gate is green. There is no pause between releases and no per-step ask to the owner, beyond the acts that are his alone.
     - Branches: `rebuild` carries 1.0.2; a branch `r103` carries the 1.0.3 work now; `g2-layout` carries M-G2. Each is merged into `rebuild` only after the tag before it.
     - Where two releases write the same file, the later piece starts after the earlier piece on that file is committed, and rebases on it.
     - Every check stays: reviews by tier, ci, acceptance, one soak B per release, the path check, and the rehearsal. The rehearsal is the only step tied to a clock: one release per night at most.

393. **1.0.2 work orders. Five lanes in parallel, one writer per file.** "Continued" means the earlier agent if it still exists; otherwise a fresh one given the files and the rulings.
     - **Lane L, launcher.** Relative data dir rejection (first-update list, item 1). Critical-builder, then critical-reviewer.
     - **Lane I, `app/integration`.** In this order, by one critical-builder: B2 (rulings 373-374); the USB wording near prayer time (ruling 231b: «بعد دقيقة تقريبًا» becomes "after the prayer" inside a prayer window); the logging of wait decisions (ruling 231c). Critical-reviewer.
     - **Lane R, remote.** Item five first, by a critical-builder with a critical-reviewer (rulings 301, 305, 314): the server's close handshake with a short bound for every close code; the page treating `closingReason` and `authReplyErr` as authoritative on 1006; the mock aligned; the regression test with a client frame in flight; the spec's wording assertion made strict again (ruling 302). Then the phone batch on `remote/web` (C1, C3, C20, C4, C8, C11, C12), by a builder (sonnet/high) with a reviewer, with Playwright at 360 px and at 130 % and 200 %.
     - **Lane W, wall and shell.** B11 first, because it is M-G2's gate: five cells at every width, the narrow filter removed, a golden at 1366×768. Then D2 and D3 (ruling 354). Builder (sonnet/high), reviewer.
     - **Lane S, settings.** M-G5 Phase 0, exactly as the approved plan writes it (the three "still" strings, the red-then-green test). Critical-builder, critical-reviewer.
     - **The city list off the UI thread** (ruling 126; measured 1078 ms): a builder (sonnet/high) if its files are disjoint from the lanes above; otherwise it joins the lane that owns the file. Test: the UI thread is never blocked more than 250 ms.
     - **Last, tests only:** the flood test's tries bound, from 1.0.1's ci numbers (ruling 376).

394. **Short plans to the director first, in one batch, for only these:** the relative data dir rule (what exactly is rejected and what the operator sees); the close handshake's bound and what happens when the client never answers; the city list threading; D3's placement. Everything else in ruling 393 is already fixed by its rulings and starts without a director call.

395. **The rehearsal must grow before 1.0.2 is published (ruling 255: two walls).** Today it installs only the previous release. A critical-builder (the one who did the rehearsal's round 2, continued), `tools/ci` and `rehearsal.yml` only:
     - two jobs: 1.0.1 → 1.0.2 expecting the delta, and 1.0.0 → 1.0.2 expecting the full package;
     - the marker is per tag and base;
     - the evidence names the package applied.
     Its plan comes to the director first, since it changes the marker rules of rulings 271-276. R-3 reads it.

396. **Gate for 1.0.2:** all lanes reviewed; the path check; push; full ci; acceptance; soak B once; the guide and card updated to match the screen; `FINAL-TABLE.md` entries; sign and publish; both rehearsal walls. The results come to the director.

### The owner's directive: one unified, coherent architecture

397. **"Ideal" cannot be proven, so the directive is met by a written definition of done, not by a claim.** Done means all four:
     - every rule of the architecture is written in one place, and each rule that can be checked by a machine is a ci check;
     - every finding of the pass has a disposition: fixed with a path:line, or closed with a reason;
     - a sweep round finds no new Major;
     - a completeness critic signs.
     What no agent can show stays listed plainly: real Windows hardware and real users (ruling 346).

398. **It starts now, not after 1.0.2.** The finding phase is read-only on the fixed SHA b31998e, so it conflicts with nothing. Every finder gets the list of what is already in flight (the 80-row table, the 1.0.2 lanes, M-G5, M-G2) and does not report those again.

399. **First, the rubric: one page, written by the coordinator, reviewed by the director before dispatch, and placed verbatim at the top of every prompt.** Six lenses:
     1. **Dependency directions** between core, app, remote, launcher, update and tools, against the architecture docs.
     2. **One mechanism per concern:** time, persistence and atomic writes, the config schema, logging, the errors catalogue (D1 is the known case), strings, theme tokens, timers and idle, paths and the data dir, HTTP, JSON.
     3. **One term per concept** across the wall, the phone, the catalogue, the docs and the code names.
     4. **Contracts across boundaries:**
        - remote server ↔ page ↔ mock;
        - the update package and feed: Python tools ↔ `core/update` ↔ ci;
        - launcher ↔ app (heartbeat, exit codes);
        - installer ↔ install-info;
        - config schema ↔ seed ↔ docs.
     5. **Dead code and leftovers:** Electron-era tests, workflows and docs (the root `tests/*.test.js`, `build.yml`, `test.yml`, the spike workflows, CONTRIBUTING, ARCHITECTURE, ROADMAP, SUSTAINABILITY).
     6. **Docs equal code.**
     Each finding carries: lens, severity (Major = a defect class follows from it, or two parts can disagree at run time; Minor = an inconsistency with no behaviour), evidence path:line on both sides, fix size, and whether the area is critical.

400. **Deterministic first, by the coordinator or by a script, before any agent:**
     - the include graph against the allowed directions;
     - the list of files no build target or workflow references;
     - every user-facing string table dumped to one file;
     - `tools/ci/hygiene.sh` as it stands.
     These lists are inputs to the finders, not jobs for them.

401. **Shape and tiers: 12 agents in round 1.** The owner is given the count with one line each.
     - **6 module finders (sonnet/high, read-only), lenses 1, 2, 5 and 6, each in its own module:**
       - core;
       - app shell and wall;
       - app settings and integration;
       - remote (server and web);
       - launcher with update and `tools/update`;
       - packaging, workflows, `tools/ci` and the docs.
     - **1 contracts finder (opus/medium, read-only)** for the three critical contracts: the update package, feed and signature; the remote auth protocol; launcher ↔ app. The non-critical contracts belong to the module finders.
     - **1 terms researcher (haiku/high):** from the string dump, a table of concept → every variant → where. It extracts only and gives no verdicts.
     - **After a barrier, 3 refuters:** 2 reviewers (sonnet/high) for the pooled Major findings, 6-8 each, and 1 critical-reviewer for the Major findings in critical areas and for all contract findings. Minors are not refuted.
     - **At the end, 1 completeness critic (critical-reviewer, fresh context).**
     - It runs as a workflow with explicit tiers and schemas.

402. **Then the director rules, before any fix:**
     - the ranking;
     - the glossary: one Arabic term per concept, with the researcher's table and the coordinator's recommendation; no owner question is needed unless two choices are truly equal;
     - which duplicated mechanisms are unified. The rule: unify where a defect class follows from the duplication, or where the cost is S-M with tests. A large refactor with no behaviour gain is recorded with its reason and not done just to look tidy.
     - A change with real alternatives (a shared contract source, a persistence layer) goes to a design meeting as in ruling 352.

403. **Fixes are routed by tier and ride the releases already planned.** A fix joins 1.0.3 or 1.0.4 when it touches their files; otherwise it goes in a 1.0.5 "coherence" release. Leftovers and stale docs are docs-and-tests-only and may land at once on `rebuild` after the v1.0.1 tag (`main` and the `legacy-electron` tag keep the old code). Critical areas use critical-builder and critical-reviewer; the rest use builder and reviewer; each mechanical deletion is checked by its diff and a green ci.

404. **What keeps it unified afterwards, and so is part of done:**
     - the dependency check runs in ci;
     - a glossary file is the single source, with a ci lint for the retired variants in strings and docs;
     - one set of shared vectors is run against both sides of each contract: the mock and the real server; the Python tools and `core/update`;
     - the architecture doc is rewritten to describe the code as built, with each rule naming its check.

405. **Loop bound:** round 2 covers only the areas the fixes changed and the areas where round 1 found a Major. It stops when a round finds no new Major, and there are at most three rounds. If a third round is still not dry, it comes to the director with the list before any fourth. The final report to the owner is the definition of ruling 397 with its evidence and the open list, without the word "ideal".

406. **The rubric is APPROVED with five edits; round 1 is dispatched once they are in.**
     - **Scope line:** the Electron-era material (`src/`, `build-output/`, the root `tests/*.test.js`, the old workflows and the root agent files) is listed as a leftover and is not audited. No finder reads inside it or reports on its content. The one exception is a reference from the rebuild into it, which is a finding.
     - **Three named questions from the deterministic results,** each given to the finder that owns the module:
       - `core/geo → core/legacy_import`: is a legacy importer a dependency of a domain module?
       - `remote/server` reaching 11 core modules directly: is there a missing facade, or is this as designed?
       - the test-only cycle through `remote/server/testhost/fake_wall.h:17`: does the testhost belong under `tests/`?
     - **Each finding states its evidence kind:** READ (both sides quoted) or INFERRED. A Major must be READ.
     - **No taste:** a finding must name the rule it breaks (a line of the "architecture as written", a ruling, or a contract) or the concrete disagreement. "Could be cleaner" is not a finding.
     - **Output:** one schema for all finders, with a stable id per finding (finder letter plus number), so the refuters and the final table can count them.

407. **The Electron tree: ask the owner one line; nothing waits on it.**
     - "Never modify `src/`" is his own explicit rule. His later general words do not name it, and no agent's ruling replaces a rule of his. Ruling 403 does not cover it.
     - The question, with the recommendation yes: "Remove the old Electron tree from `rebuild`? It stays on `main` and under the tag `legacy-electron`."
     - Round 1 does not depend on the answer; the deletion is a later fix step either way.

408. **Before any deletion, three deterministic checks by the coordinator, with the output kept:**
     - `src/` and the other leftovers on `rebuild` are identical to `legacy-electron`. If they are not, the differences are preserved first under a new tag (that tag is part of the one-line question).
     - Nothing in the rebuild reads them: CMake, ci and release workflows, `tools/`, tests and fixtures, the content build scripts, and the docs that link to them.
     - After the deletion, full ci is green.
     The deletion is one commit of its own, with no other change in it. It is a runner or the coordinator's own step, not a builder's.

409. **Two mechanical items, no further ruling needed:** the `.gitignore` line for `.claude/worktrees/`; and `docs/ARCHITECTURE.md` is rewritten only at the end of the pass (ruling 404), not now. Until then it gets one line at the top saying it describes the old application.

### Verdicts of record on the five 1.0.2 plans

410. **A gap to close: the rulings file in the repo stopped at 315.** That file is the director's only memory if the session is lost. Rulings 316 to the present go into the repo (this file, linked from `PHASE7-RULINGS-2.md`) in the next docs commit, and are kept current after each batch.

411. **Plan 1, the launcher data dir: APPROVED.**
     - Q1: a rejected flag exits 2 with the log line and no fallback (ruling 230). `<root>\data` is used only when the environment's APPDATA is unusable, as today.
     - Q1b: no UNC and no device paths.
     - Q1c: yes, in 1.0.2. The launcher refuses, the same way, to forward an app `--data-dir`. It is the same defect: the launcher snapshots one folder while the app uses another. The builder lists every caller first.
     - Tier: critical-builder, then critical-reviewer.

412. **Plan 2, the close handshake: APPROVED with three conditions.**
     - The builder quotes the Qt 5.15.2 lines showing the unhook is complete, and uses public API only (no private headers).
     - **Q2a: the weaker fallback is not pre-approved.** If the unhook cannot be done cleanly, it comes back to the director with the deterministic test's result and a 500-run loss count. The page rule (`effectiveClose`) ships in 1.0.2 either way.
     - **Connections in Closing are bounded.** They hold no pre-auth or authed slot, and there is a cap on how many may linger at once; beyond it the oldest is aborted. A test shows a peer that provokes closes and never answers cannot hold sockets; ruling 28's flood assertions stay green.
     - Accepted as written: a 1001 at quit may still reset; the mapping table; the strict spec with `wasClean` on the testhost; the dropped-frame mock test; the 3-tab test.
     - Tier: critical-builder, then critical-reviewer.

413. **Plan 3, the city list: APPROVED as option A.**
     - Q3a: a visible Busy, with the preload at pairing-open and at device authentication. Acceptance reports whether a Busy was ever shown in the normal flow. If it was, the phone batch adds one automatic retry after `retryAfterSec` on the location screen.
     - Q3b: the onboarding picker's own parse is not in 1.0.2. It is recorded as a coherence finding (two parsers of one file) and fixed in 1.0.3 by making onboarding use the same table.
     - Q3c: not pre-approved. If the warm search exceeds 250 ms under the cap, bring the number.
     - Tier: builder (sonnet/high), then reviewer (sonnet/high), as ruled in 393. The area is not critical, and the ASan destruction test is mandatory. Escalate only on a failed check.
     - Order: it may start now in its own worktree if Lane I is not writing `city_table.*` or `phone_remote.cpp`; otherwise right after Lane I. It is disjoint from plan 2 inside `remote/server`.

414. **Plan 4, D3: APPROVED with two edits.**
     - **No static provider.** `specFor` takes the contact as a parameter at its two call sites; a hidden global is the kind of second mechanism the coherence pass is hunting. If more call sites truly need it, the builder says which.
     - Q4a: yes, keep the settings hint as a second, muted line.
     - Q4b: C11 is not in 1.0.2. It needs a protocol and schema change, so by ruling 371 it moves to 1.0.3.
     - Q4c: D3 goes on top of 79c8884 (M-G5 Phase 0), in Lane W after D2, using the ci `update_goldens` mode.
     - Tier: builder (sonnet/high), then reviewer.

415. **Plan 5, the two-wall rehearsal: APPROVED.**
     - **Q5a: this amends ruling 368 from this workflow on.** In the `previous` job a `wrong_base` fallback to the full package is a failure (red, `-failed` marker, evidence as written). That job exists to prove the delta, and an "ok" marker would close the question for good.
     - Q5b: a latest release without its delta is a red plan.
     - Q5c: the legacy marker is honoured only for the literal tag v1.0.1 and only in the `previous` job, with a test. The exception is deleted in the first commit after v1.0.2 is published. If this workflow reaches the default branch before 1.0.1's rehearsal has run, the exception is not added at all.
     - Q5d: yes to the `only` input.
     - Rulings 271-276 otherwise hold per job.
     - Tier: critical-builder; R-3 reads.

416. **Order. All four may start at once, one writer per file:**
     - Lane L: plan 1.
     - Lane R: plan 2, then the phone batch without C11.
     - Plan 3: by ruling 413.
     - Plan 5.
     - Lane W continues: the `update_goldens` mode, then D3.
     - Lane I continues.
     - Nothing is pushed under the v1.0.1 tag's release run. After v1.0.1 is published, pushes to `rebuild` are free.

417. **Next director calls:** the coherence round 1 results; any Q2a or Q3c return; the first rehearsal's result; the 1.0.2 gate (ruling 396).

418. **Dispatch confirmed** (Lane L, Lane R with the stop on Q2a, plan 3 with its forbidden files, plan 5, Lanes W and I continuing). The rulings file is committed as `docs/rebuild/PHASE8-RULINGS.md`, linked from `PHASE7-RULINGS-2.md`, after the path check. From now on each batch of rulings is appended in the same commit as, or the commit right after, the work it orders.

### The first rehearsal, and coherence round 1

419. **The gate of ruling 242 is passed for the delta path** (run 50178688125, 1.0.0 → 1.0.1 on the real feed), on one condition the coordinator confirms from `evidence.md`: all six points of ruling 261 are quoted there, including "config unchanged" and the feed signature accepted, not only the hash.
     - Ruling 258 is then lifted. DOC replaces "online update is not yet proven" with what was shown and no more: "proven by rehearsal for 1.0.0 → 1.0.1 by the delta package; the full-package path is shown at 1.0.2; a mid-download cut and 'install now' are not shown on the real feed" (rulings 262, 263).
     - `FINAL-TABLE.md` gets the run and its evidence lines.
     - Q5c: the legacy marker now exists, so the exception of ruling 415 is added as ruled (the literal v1.0.1, the `previous` job only) and removed after v1.0.2.
     Record: the condition was met. The evidence has 8 PASS sections covering all six points (signature accepted, package=delta, sha512 equal to the feed's, armed inside the window by the window rule, start/apply/trial/healthy in order, version 1.0.1, config.json unchanged, the resume prefix never shrank).

420. **The critic's merges V1-V8 and V10 are all accepted.** The table is rewritten so each root cause is one row with one severity.
     - **One rule for "two copies, identical today":** Major only in a critical area (W1, R4, U3 stay Major); otherwise Minor (W4, W6).
     - W5/S5: one Minor.
     - K1/U4/P4: one Major.
     - S1/U2/K2: one Major.
     - C1/C2/W3/S7/R1: one Major.
     - C3/U1/P1: one Minor, with the rule cited.
     - P2/C17: one Major, keeping the silent `QSKIP` half.
     - W7/R11/C9/T9, C4/T11, S4/T24/T26 and S3/T38 are merged, so lens 3 is not counted twice.
     - U3's line numbers are corrected.
     - P3: G8 is answered by fact (the v1.0.1 release run was green). The defect class stays: a docs-only tagged SHA could not be released.

421. **Ranking, by run-time consequence:**
     1. **Package path and size rules** (K1/U4/P4, U3). Critical; the launcher, the last gate before apply, is the most lenient.
     2. **Time correctness outside TimeSource:** W2 (onboarding reads the raw OS clock), R3 (the Hijri base month computed two ways, with a shown disagreement after Maghrib), W1 (config → DayRequest written twice), R4 (the 60 s lifetime on two clocks).
     3. **Exit codes 75/76** defined three times (S1/U2/K2).
     4. **One city table** (the C1 cluster). The phone and the wall search in a different order today.
     5. **R2:** the phone's hand copy of the WallText rule does not match the ranges file.
     6. **Storage and paths:** S6 (four atomic-write mechanisms), S2 (five resolutions of the content and exe dirs; onboarding's differs).
     7. **Labels and names:** C4 (seven fields already disagree), the prayer-name tables and the midnight wording, S3, S4.
     8. **CI and leftovers:** P2/C17, P3.
     9. **The link cycle, idle, W4, W6.**

422. **Now, on `rebuild`, CI and tests only (no release needed):**
     - **P3:** every SHA that can be tagged gets a ci run: remove the path filter on the default branch, or run ci on tags. A test covers a docs-only head.
     - **P2/C17:** cut every dependency of the rebuild's ci, tools and tests on `src/`. The data a test needs is copied into `tests/fixtures`, and the `QSKIP`-when-absent becomes a hard requirement on the fixture. This is done whatever the owner answers; it is the precondition of ruling 408.
     - Tier: builder (sonnet/high), reviewer; path check.

423. **Into 1.0.3 "recovery", because they are critical and small, or sit in M-G5's own files:**
     - **Rank 1, path and size rules.** One written rule set, and one file of shared vectors run against `mkupdate`, `core/update` and the launcher (ruling 404). The launcher is made at least as strict as the device, and the builder refuses what the device would refuse. A critical-builder writes the plan, the director reviews it, then build and critical review.
     - **Rank 2:** W2, R3, W1, R4. The critical-builder of M-G5 Phase 1 takes them once Phase 1's files are free; critical-reviewer. Each gets a test that fails today.
     - **Rank 3, exit codes:** one plain header with the constants, included by the launcher and the app (constants only, nothing linked), with a test pinning the values that `rehearsal.py` reads. Critical-builder, small.
     - **The link cycle:** `mithnah_update` links the modules it uses, not the aggregate. It is built with the path-rules work, plus a ci check for link cycles.

424. **Into 1.0.4 "reading", with the glossary, so the goldens are redone once:** C4 (one label table), the prayer names and midnight (one table used by the wall, the phone and core), S3, S4, and all the T findings as ruled in 426.

425. **A 1.0.5 "coherence" release for the rest:**
     - **The city table**, size L: one table in `core/geo` (one parse, one validation, one search order, one haversine); `legacy_import` depends on it and not the reverse; app, onboarding and remote all use it. It starts from plan 3's code as landed (368d34f). The onboarding parse of ruling 413 (Q3b) moves here from 1.0.3.
     - R2 (the phone's rule is generated from, or tested equal to, the ranges file).
     - S6 (one atomic-write primitive in core; critical-builder, since it is what survives a power cut).
     - S2 (one resolver for the content and exe dirs).
     - Idle, W4, W6, and the verified Minors.
     - Its plans are drafted now; code starts when the files are free of 1.0.2 and 1.0.3 work. Branch: `r105`, by ruling 392's rule.

426. **Glossary process:**
     1. The coordinator drafts the glossary from T1-T38: one row per concept, with the Arabic term for the wall, the phone and the docs, the English name for code and English docs, and the retired variants.
     2. One reviewer (sonnet/high) verifies the locations of the variants.
     3. The director rules the whole list in one pass. The owner is asked only where two terms are truly equal.
     4. The glossary file lands at once with the ci lint in report-only mode. The strings change in 1.0.4. The docs and the card change at once. The lint becomes failing with 1.0.4.
     - Code identifiers are not mass-renamed. An identifier changes only where its name states something false; otherwise the glossary's "code name" column records it.

427. **No design meeting for any group yet.** The target shape of the city table and of the path rules is not in dispute, so each gets one plan by a critical-builder and the director's review. A meeting (ruling 352) is called only if a plan comes back with two real alternatives. S6 is the likeliest.

428. **Round 2 now covers the critic's gaps; it is read-only on the v1.0.1 SHA. 8 agents:**
     - **Finder (sonnet/high): `content/`** (G1). Scope: the deck schema against `deck.cpp` and `validate.py`; tz against `posix_tz` and `build-tz.py`; whether any row of `cities.json` trips one validator and not another; the profiles; the review `.tsv` files.
     - **Finder (sonnet/high): workflows and tests** (G2, G4). Scope: `soak.yml` and `rehearsal.yml` read in full; `tests/soak`, `tests/visual`, `tests/content`, `tests/acceptance`; the unopened `tools/ci` scripts, `tools/pe-audit`, `tools/golden`, `tools/env`; and the 38 "commit 3" leftovers.
     - **Finder (sonnet/high): docs against code** (G4). Scope: OWNER-HANDOVER, KEYS-PROCEDURE, RESIDUAL-RISKS and FOR-MOSQUE-OPERATORS in full. Checking every ruling against the code is not attempted: the tests are that record, and it would be unbounded.
     - **Finder (sonnet/high): mechanisms** (G7). Scope: the phone's colours against the theme tokens; the JSON write format across the core stores, remote and the Python readers; and who owns the log timestamp formats that `rehearsal.py` parses.
     - **Contracts finder (opus/medium)** (G3 and part of G1). Scope: every phone-settable field's range in the protocol schema against `core/config` and the server's validator, including code points against UTF-16 units; and whether the device enforces the deck's slide kinds.
     - **Researcher (haiku/high)** (G5): English terms in identifiers and English docs, as a table for the glossary.
     - **Refuters:** one reviewer (sonnet/high) and one critical-reviewer, for the new Majors. They also verify W8 and P11 now (G9).
     - **G6 is the coordinator's, deterministically:** every tracked file outside the rebuild's trees, each classified keep / leftover.
     - **G9 otherwise:** a Minor is verified by the area's reviewer in the same pass as its fix, not in a separate sweep.

429. **Round 3 is the one ruling 405 describes:** after the fixes land, it covers the changed areas and those where a Major was found. That is the last round inside the bound.

430. **Next director calls:** the path-rules plan; the glossary list; round 2's Majors; the city-table, S6 and S2 plans; and the 1.0.2 gate.

431. **Noted and confirmed, with no change to any ruling:** ruling 419's condition is met, so ruling 258 is lifted with the wording of ruling 419; plan 5 is in at 47d329b, and "both jobs neutral" is the expected state until v1.0.2 exists; ruling 408's first check passed (the trees are byte-identical to `legacy-electron`), so no extra tag is needed; one plan for path rules, exit codes and the link cycle is fine.

### Lane I accepted (B2, 231b, 231c): three judgement calls

432. **J1: yes, log at the gate.** Ruling 231c exists so that nobody has to guess why a wall waited (ruling 261: "the silent wait is fixed by 1.0.2").
     - At the `mayExit` gate: one deduplicated line "waiting (trigger): screen_in_use", naming what holds it (which overlay, the slideshow, or the USB question) where that is known without new plumbing.
     - The scheduled path's silent returns are logged too: "already armed tonight" once per night, and "auto-update off" once per start, never per tick.

433. **J2: keep the previous-line rule; it is a log of transitions, so A→B→A is three true lines.** One fix: `lastWait_` is also cleared when a package is staged or discarded, so re-staging the same version logs its wait again. No per-night key.

434. **J3, wording:**
     - «خلال ٥ دقائق» and «عند إعادة تركيب الفلاش»: yes.
     - The inside-window text is rewritten to say what happens and when, without "قريب" and without a sentence that can read as "the screen goes off": the update is installed after the prayer; the screen keeps working until then; it stops for about a minute while installing. The builder proposes the Arabic and the reviewer reads it against the 30-minutes-after-adhan case.
     - The closing notice is body size and not muted. It is the one line an absent operator needs. The golden is updated.

435. **The Enter guard goes into 1.0.2, in the same lane.** With queued questions, a held Enter can answer the next one "yes", and "yes" installs an update or resets the PIN. The prompt ignores auto-repeat and accepts Enter only after the key was released and one second has passed since the question appeared. A test holds Enter across two queued questions and expects the second unanswered. Critical-reviewer reads the delta.

436. **Rulings given ahead, to save a round:**
     - **Lane L, the environment's APPDATA.** The strict rule of ruling 411 applies to the flag. For the value taken from the environment, only an empty or relative value falls back to `<root>\data`; a UNC or a long APPDATA is used as today. A roaming-profile PC must not come up with empty settings after an update. A test covers a UNC APPDATA that keeps its folder.
     - **ci cancel-in-progress.** Runs on the default branch are never cancelled, so every SHA on `rebuild` ends with a result; other refs may keep cancelling.
     - **Plan 3's 250 ms check** may be a warning only until the first Windows number exists. By the 1.0.2 gate it is a failing check, or the number comes to the director (ruling 413, Q3c).
     - **Two phones alternating location proposals** can keep the USB question open: accepted, with one line in RESIDUAL-RISKS.
     - The docs list for the 1.0.2 docs step and the mechanical should-fixes are as proposed.

437. **Docker.** Results the three builders got from the local container are unverified and are not cited anywhere; ci is the record. The ban goes into the standard brief of every agent that can run commands, next to "no Qt locally".

### Coherence round 2 (60 findings, 8 Major, all confirmed), and Lane R's deviations

438. **Ranking of the eight Majors:**
     1. **M2**: the rehearsal's "no failed step" check matches a launcher event that does not exist. It guards the proof itself.
     2. **N2** (critical): the health gate's file list omits `countries-ar.json`, so a damaged package can pass the trial.
     3. **D1** (critical): the key policy says both public keys are built in, but `release.yml` accepts a release with A only, or none.
     4. **X2**: a phone may propose (0,0); the operator's «نعم» then ends as an internal fault.
     5. **X1**: 240 code points on the phone side against 240 UTF-16 units in `core/config`.
     6. **M3**: the parsed log lines have no owner and no producer-side test.
     7. **N1**: the deck id grammar written three times; the gate accepts what the device refuses.
     8. **Q1**: the glyph gate reads a spike copy of the font.

439. **M2: now, and it reopens one point of ruling 419.**
     - The 1.0.1 evidence's "no rollback or rejection" PASS came from this check, so that one point is unproven as recorded. The coordinator re-reads the saved launcher and app logs of run 50178688125 for the real failure events (`swap.undone`, `app.failed`, and any other the launcher can emit) and records the result in `FINAL-TABLE.md`. The other points (version 1.0.1, trial confirmed, healthy) stand on their own. If a failure event is found, it comes to the director and ruling 419 is suspended.
     - The fix: the check lists the launcher's real failure events, taken from the launcher's source, with a test that fails when the launcher gains an event the check does not know. `tools/ci` only; the rehearsal's critical-builder; R-3 reads. It must be on the default branch before v1.0.2 is published.

440. **Into 1.0.2, before its tag:**
     - **N2:** the health gate's list is generated from, or tested equal to, `tools/ci/stage-required.txt`. Lane I's critical-builder, critical-reviewer, a test that fails today.
     - **D1:** `release.yml` requires both A and B, each checked against the generated header (ruling 327). The single-key and unkeyed paths stay only behind their explicit override variables, and KEYS-PROCEDURE says exactly that. CI and docs only; the keyed-job critical-builder; critical-reviewer.
     - **D1, a fact to establish first:** the release logs of v1.0.0 and v1.0.1 show whether slot B was compiled in. If it was not, the variable `MITHNAH_UPDATE_PUBKEY_B` is set from the owner's public key B before 1.0.2 is built (a public value; the owner's standing yes covers it, and he is told), and the handover page says that walls on 1.0.0/1.0.1 trust A only until they take 1.0.2.

441. **Now, on `rebuild`, CI only:**
     - **Q1:** the glyph gate reads `app/fonts`. If the result differs from the spike copy's (a glyph missing in the shipped font), it comes to the director.
     - **N1, first half:** `tools/content/validate.py` is made as strict as the device's reader, so the gate can never pass an id the device refuses. The single grammar with shared vectors is the second half, in 1.0.5.
     - Tier: builder (sonnet/high), reviewer.

442. **Into 1.0.3:**
     - **X2 and X1**, in the remote lane with C11 (all three are protocol-and-config changes): (0,0) is refused where the phone proposes it, with a validation code and not `internal`; lengths are counted the same way on every side, the device's way, and the page counts as the device does. They are the first rows of the shared protocol vectors (ruling 404). Builder (sonnet/high); critical-reviewer, because the location decides the times.
     - **M3**, with the exit-code header (ruling 423): one table of launcher event names, owned by the launcher; a producer-side test that emits each; and the consumers' fixtures (rehearsal, acceptance, soak) are taken from real producer output, not written by hand.

443. **Lane R's deviations (bb30d9d):**
     - (1) `effectiveClose` in `core.js`: as planned.
     - (2) `token_revoked` → 4403: accepted; the protocol README is the authority and the plan's table was wrong.
     - (3) `maxClosing = 16`: accepted, provided it sits in `limits.h` with its reason and the test of ruling 412 (a peer that never answers cannot hold sockets) is green with it.
     - (4) `remote/protocol/README` §7 is updated in the same change, before the merge. Docs equal code is a rule of this pass, not a follow-up.

444. **Round 2 is closed on these terms.** Its 52 Minors follow ruling 428's rule (verified by the area's reviewer with the fix). Round 3 is ruling 429's.

445. **Two facts recorded; no ruling changes.**
     - **Ruling 439's re-read:** the launcher log of run 50178688125 has no failure event, checked against every event the launcher can emit. Ruling 419 stands in full. *(Corrected by ruling 454: the first report quoted a 7-line excerpt; the whole file, from the run's own artifact, is 13 lines.)*
     - **Ruling 440, D1:** the release logs of v1.0.0 and v1.0.1 both show slot B compiled in, equal to the owner's public key B. Walls on 1.0.0 and 1.0.1 trust A and B; no handover note is needed. D1 remains a fix to `release.yml` and KEYS-PROCEDURE only.

### Verdict of record on the plan for ruling 423 (package rules, exit codes, link cycle)

446. **APPROVED, all three items, with the answers and conditions below.** The order is the plan's: the link cycle, then the exit codes, then the package rules.

447. **Item 1, the package rules.**
     - **D1: yes.** On every vector the launcher equals the device in both directions, and the builder equals the device plus its own rules. Equality, not "at least as strict", is right: a launcher stricter than the device would refuse a package the device staged, and the app would stage it again.
     - **A second builder-only rule, B2: package paths are ASCII only.** Every one of the 822 real names is ASCII and no content needs otherwise. It is enforced in `mup.py` and in the owner's signing gate (`verify_package`), not on the device, so fielded devices are untouched.
     - **D2: option (a), made safe by B2.** The launcher's ASCII-only case folding stays, recorded as a deviation with its vector rows marked. With B2 nothing the owner can sign reaches it.
     - **D3: yes,** the 8.3 rule stays BMP-only, matching the fielded devices exactly.
     - **Q5: yes.** `verify_package` and `mup_tool check` enforce the full rule set, and `release.yml` runs that check on every package it builds, so each release is checked without regenerating the `released` vectors.
     - **Q4: not on the work machine.** The 1.0.0-only paths are listed by a ci step that reads the published 1.0.0 package, as the release and rehearsal workflows already do. If that cannot be done, the owner is asked before any local download.
     - Tier: critical-builder; critical-reviewer; ci is the build of record.

448. **Item 2, the exit codes.**
     - **Q3: yes,** 70 and 2 move into the header, so README section 4 is one table.
     - **M3 joins this item** (ruling 442): the header's neighbour is the one table of launcher event names; a producer-side test emits each; the consumers' fixtures come from real output.
     - The armed line stays byte-identical, pinned by the new test.

449. **Item 3, the link cycle.**
     - **D4: the graphviz script,** as planned; it is the check of record and it also carries the "no module links `mithnah_core`" rule. The CMake property may be added beside it if ci shows it works; it does not replace the script.
     - A cycle the check finds that the plan did not see is a finding for the director, not a reason to relax the check.

450. **Q6: items 2 and 3 go to a builder (sonnet/high); the critical-reviewer's verdict is kept for both.** They are fully specified, and a mistake is a compile or link error that ci shows loudly. Item 1 stays with the critical-builder. Escalation is by a failed check only.

451. **When, and one fact for the handover page.**
     - Item 3 starts now on `r103`; it touches no file of a 1.0.2 lane.
     - Items 2 and 1 start after v1.0.2 is tagged: they write files that Lanes I and L and the M2 fix still hold (`update_controller.*`, the launcher sources, `rehearsal.py`).
     - **The launcher is replaced only by the installer, never by an online update.** So every launcher fix (the data dir of 1.0.2, these rules, the splash pictures, the event table) reaches an already installed wall only by a reinstall from a stick. The handover page says so, and the advice of rulings 380 and 391 gains its second reason: the first mosque should be installed from the release that carries the launcher fixes (1.0.3 or later).
     - The rehearsal installs the previous release's launcher, so it never runs the new launcher code; the acceptance job, which installs the current build, is where the new launcher is proven. `FINAL-TABLE.md` words it that way.

### Lane R returned: the eviction rule for Closing connections

452. **Option (b): when the cap on Closing connections is reached, the server aborts the oldest Closing connection of the IP that holds the most, the same rule as pre-auth eviction (protocol README §7.3).** One rule across the server, and one LAN host cycling bad frames can no longer abort another phone's closing handshake.
     - Test: host X holds the cap's worth of Closing connections and keeps provoking more; a Closing connection of host Y (a revoked phone) still completes its handshake with 4403 and a FIN.
     - A tie between IPs is broken by the oldest connection. README §7 states the rule once for both phases.

453. **Noted and accepted:**
     - M2: unknown launcher events fail closed; `cleanup.failed`, `discards.failed`, `last_result.failed`, `backoff` and `swap.obsolete` count as failures, unless R-3 shows that one of them occurs in a healthy run. In that case it comes to the director; it is not dropped from the list silently.
     - D1: a build configured with B alone is refused.
     - Lane I: dropping the `noteActivity()` hook on place-confirm close is right; the residual of ruling 436 (two phones alternating) stays recorded.
     - Lane L (39346a9) and rulings 422 and 441 (3a5e15c) are accepted as reported.

454. **Correction to the record of ruling 445; no ruling changes.**
     - The "7 lines" first reported were the excerpt the order check quoted, not the file. R-3 caught it.
     - The whole `launcher.log`, taken from the run's own artifact (`rehearsal-v1.0.1-ok/logs/launcher.log`), is 13 lines: launcher.start, app.started trial=0, app.apply_update, update.staged armed=1, update.space, journal build, journal swap, journal trial, app.started trial=1, update.confirmed, trial.confirmed, stop, launcher.exit code=0.
     - Each is in the new benign table and none is a failure event. Ruling 419 stands on the real file.
     - From now on, a log claimed as evidence is read from the run's artifact, not from an excerpt another check printed; `FINAL-TABLE.md` names the artifact file.
     - Accepted as reported: M2 (c727447) and D1 (76310c2); the follow-up commit (the true 13-line fixture, the extraction guard, the note on legacy events, RELEASE.md's "Optional" for B corrected, missing PyYAML or pwsh failing under ci); and R-3's judgement that `cleanup.failed`, `discards.failed` and `last_result.failed` stay failures.

### The glossary (ruling 426, step 3): one-pass ruling on GLOSSARY-DRAFT (rows G01-G45)

455. **The glossary is APPROVED as drafted, except where rulings 456-459 say otherwise, and with every correction of the reviewer applied** (the settings line numbers shifted by 3; the «لل» forms in G04; M-G5's new «منطقة الوقت» as a retired variant in G14; G25 no longer linting the label it keeps; G43's weekday; G02's etymology sentence removed; the tanween count; the lint's false positives and negatives, and R-DIG's missed target). The lint is not turned on, even in report-only mode, until the reviewer has re-run it and found no false positive on the kept terms.

456. **Rows the director changes:**
     - **G05, the person who runs the screen.** Bare «القائم» is never used: in Al-Ahsa it is also a title of the Twelfth Imam, and «مضاف من القائم» on a prayer could be read that way. The role is always written in full, «القائم على الشاشة». The library's source label becomes «مضاف من المسجد». Bare «القائم» goes on the lint list. The owner is told in one line; this is avoidance of a risk, not a question.
     - **G11, the night cell.** The term is «منتصف الليل», the precise name and the phone's. The wall cell uses it if it fits M-G2's shared name size at 720p; M-G2 Phase 3 tests that. If it does not fit, «الليل» stays on the wall cell only, recorded in the glossary as that cell's short form. Either way the wall and the phone no longer differ by accident.
     - **G30, the computer: «الجهاز».** Not an owner question: the selection rule decides it (the screens say it on 14 lines and «الحاسوب» on none; it is the plain word; and with the phone now «الجوال» it no longer collides). On the phone page it is «جهاز الشاشة». The docs gloss it once at first use.
     - **G31: «إيقاف التطبيق»,** the full phrase; «إغلاق» stays for panels.
     - **G03:** «الصورة المربعة» at the first mention on a screen or page, then «الصورة»; «الرمز» only for the six digits. Only the two pairing lines that call the picture «الرمز» change on the wall.
     - **G09:** «التطبيق», on the wide count, as drafted.

457. **Rule P1 is replaced by the reviewer's wording:** the settings screen owns the field's label; the wording itself is chosen by the selection rule; if the settings text loses, the settings string is the one edited. For C4 this means one label table for every config field, including the sixteen that have no settings row; settings, help, the change list and the phone read from it.

458. **Concepts added:**
     - «أوقات الصلاة», not «مواقيت الصلاة» (the wall's word, and the plainer).
     - «دقة الموقع», not «دقة تحديد الموقع».
     - **The day count is a mechanism, not only a term.** One formatter, used by the wall and the phone, with the Arabic number agreement: one day, two days, 3-10 «أيام», 11 and above «يومًا». Tests at 0, 1, 2, 3, 10, 11, 23, 99 and 100. Today the wall shows «بعد ٣ يوم». It goes into 1.0.4 with the strings.

459. **G45, the address form: one question to the owner, because it is tone and the screens are level (33 plural, 36 singular).** Recommended: the singular («اضغط») in everything the app and the phone show, since the errors and the phone already use it on about 145 lines and it is shorter on buttons; the guide and the card keep the respectful plural, as a manual addressing its readers. The alternatives are all plural, or plural on the wall only. Nothing waits on the answer: the strings change in 1.0.4.

460. **From the moment the glossary file lands, every new or touched string follows it.** That includes strings written in lanes still open: M-G5 Phase 0's three "still" strings and «منطقة الوقت» are brought into line before the v1.0.2 tag (they are new in 1.0.2, so correcting them now costs no golden), and the M-G5 and M-G2 plans' proposed strings are read against the glossary by their reviewers.

461. **Order:** a builder (sonnet/high) applies rulings 455-458 to the draft; the reviewer re-runs the lint; the glossary lands on `rebuild` with the lint report-only; the guide and the card are reworded at once (docs builder, R-3, path check); the shipped strings change in 1.0.4 (ruling 424), when the lint becomes failing. Tests that quote old wording change in the same commits as the strings.

### The owner's two answers; the Electron tree; glossary details; ci gates

462. **Recorded: the owner's answers.**
     - G45: the singular («اضغط») in the app and on the phone; the guide and the card keep the plural (ruling 459's recommendation).
     - The Electron tree is removed from `rebuild`; it stays on `main` and under the tag `legacy-electron` (ruling 407).

463. **The removal: approved, with three changes to the proposal.**
     - **When:** right after v1.0.2 is tagged, not before, so a surprise in ci cannot hold the release.
     - **Two commits, not one.** The first only deletes: `src/` and the files classified as Electron-only in the G6 list, nothing else, so it can be reverted as one piece (ruling 408). The second fixes README:73-77 and any other doc line that points at the removed paths.
     - **Who:** the deletion is the coordinator's own step from the G6 list (or a runner's), not a builder's; there is nothing to design. A reviewer (sonnet/high) then checks the deleted list against G6, that `tests/fixtures/legacy-src` is kept, and that nothing in the rebuild reads a removed path (grep, then full ci green). Path check before the push.

464. **Glossary calls by the builder:**
     - «بعد يومين», «بعد ١٠٠ يوم» and the 11-99 form with the tanween spelled as the glossary's own tanween rule says («يوماً»): accepted. Where ruling 458 wrote the other spelling, the glossary's rule governs.
     - `nsi:93` under «الجهاز», «قفل الشاشة» for `kioskLock`, the phone heading «مواعيد اليوم» as a retired variant of «أوقات الصلاة», and the three guide lines as hits of G16: accepted.
     - Bare «إيقاف» on the lint list: only for menu items and titles. The button inside the dialog titled «إيقاف التطبيق» may say «إيقاف»; the lint must not flag it. The reviewer's re-run confirms.

465. **ci start gates: the gates are not loosened, and every attempt is recorded as it happened (ruling 227).**
     - M2/D1's cold gate (11981 ms on a runner whose control took 3.5 s, with no app code changed): one rerun is right.
     - Lane L's phase gate (112 ms against 100): one rerun; a second failure is a real regression and goes back to the builder, since the lane does change the launcher's start path. The data-dir check may move after the mutex only if the refusal still happens before anything is written.
     - Plan 3's extra `state.dashboard` on Windows: fix the cause. A background load that finishes must not push a state that did not change; the test is not relaxed.

466. **Glossary lint, the last block (G31 and G48):**
     - **(a) The PIN dialog's button (`app/shell/strings_ar.cpp:27`) is not exempt.** Its title is «قفل التطبيق», so nothing on that dialog names the action; the button takes the full phrase «إيقاف التطبيق». It is flagged in report-only mode and changed in 1.0.4. The rule of ruling 464 is therefore: bare «إيقاف» is allowed only on a button under the title «إيقاف التطبيق» (the confirm button «نعم، إيقاف» at :23, and the guide's quotation of it).
     - **(b) `:15`, «الإيقاف» in the menu-key help sentence, is flagged,** as the glossary says, and reworded with the full phrase in 1.0.4.
     - **(c) The day count above 100 follows the last two digits, not one rule for all.** With r = n mod 100: r = 0 gives «يوم»; r = 1 or 2 gives «يوم» (written with digits; the dual and «يوم واحد» are only for n = 2 and n = 1 themselves); r from 3 to 10 gives «أيام»; r from 11 to 99 gives «يوماً». So ١٠٢ يوم, ١٠٥ أيام, ١١١ يوماً, ٢٠٠ يوم. Tests at 100, 101, 102, 103, 110, 111, 199, 200, 202 and 354. This corrects the proposal, which would have given «يوماً» for 103-110.
     - The mechanical items are approved as listed (the schema example's exempt, the dead lint alternative removed, `final.tsv` regenerated, the wording check of the guide's line 3). The glossary text is updated to match rulings 464 and 466. After that the lint may land report-only (ruling 461, step 3).

467. **Start gates after the reruns.**
     - **Lane L:** accepted. Attempt 2 (run 50183592667) passed every gate with the purge proven; attempt 1's 112 ms is recorded as runner noise.
     - **M2/D1 (b368fb8): option (b), on one condition shown by a command, not by reading.** `git diff --stat 47d329b..b368fb8` over `app`, `core`, `launcher`, `remote`, `packaging`, `content` and every `CMakeLists.txt` is empty. With that output kept, the change cannot alter start time, and it is accepted on its other jobs. No third attempt.
     - **The start-gate check of record is the run on the merged `rebuild`,** and then on the 1.0.2 SHA, where every gate must pass. No gate is loosened.
     - `FINAL-TABLE.md` lists both M2/D1 attempts as they happened (a different gate each time; the control itself at 8476 ms in one pair; "cold not achieved").
     - If the merged run fails a start gate while its own control is erratic in the same way, it comes to the director before another rerun: that would be a question about the measurement's validity conditions, not about the product.

### 2026-12-18 — plan 3 (c27eec0) returned: the 250 ms check and `busy` on the phone page

468. **The 250 ms check: (a)+(b) as proposed is not enough, because today's numbers are vacuous.** Read from `tests/acceptance/acceptance.py` at c27eec0: the probe is opened after `pair_phone`, and pairing itself starts the preload (`phone_remote.cpp:119-123`). So the load runs before the probed window opens, the window `[t0, t1]` is about 0 ms long, and "blocked 0 ms" says nothing about the load. A hard `<= 250` on that window can never fail. The step gets a cold pass that puts the whole load inside the probed window.
469. **Cold pass (new, same step, same cap).** Stop the app and start it again under the cap, with no pairing screen opened. The phone and the probe come back with `auth.resume`. The probe starts pinging, and the search is sent at once, with no 1.0 s sleep. The window runs from the probe's first send to the search's final answer with items. The first command after the restart is what starts the load, so the whole load lies inside the window by construction.
     - Hard: longest probe gap in the window <= 250 ms.
     - Hard: `city_search_ms` (busy retries included) <= 5000 ms and at most 2 busy answers. 3000 would sit one runner hiccup above "one busy round" (2 s + the read), and ruling 467 has just shown what these runners do.
     - Recorded, not gated: the number of busy answers and each `retryAfterSec`.
     - **No cold number exists yet, so the first cold run's numbers come to the director whatever they are.** Under 10% of one core the background read and the wall's thread share one budget, and a correct off-thread load may still read over 250 ms. A first failure here is a question about the measurement and does not count as a fix round. Q3c stays: the limit is not raised by the builder.
470. **Normal pass (pairing, then the search 1 s later) stays, with real gates in place of the vacuous one.**
     - Hard: `city_search_ms` <= 3000 ms (your number).
     - Hard: `warm_search_ms` <= 250 ms. A request's own answer time bounds how long the thread was held, so this needs no probe.
     - The two probe numbers of this pass stay as notes. The `TODO` at lines 523-524 goes.
471. **Validity of the probe is checked, not assumed.** `longest_unanswered_ms` returns 0 when the probe got no answers at all, and that may be the whole story of the 1.0.0 reading.
     - The cold pass fails as "not measured" unless there are at least 5 answered probes in the window, at least one answered before the first busy, and no unanswered probe in the window. The gap is also counted from the last answer to the window's end.
     - The probe code of 1.0.0 is the same as today's (checked: `git show v1.0.0:tests/acceptance/acceptance.py`, lines 453-491), so the 1.0.0 reading is not explained by different code.
     - One runner task (haiku/medium): read `probe_replies` of the `city-weak` step in the 1.0.0 acceptance artifact and in run 50236539289. If it was 0 or near 0 (in either), the cause is known and the conditions above close it; `RESIDUAL-RISKS.md:24` is then corrected to say so. If the probe answered normally and still read 0 ms across a 1078 ms synchronous search, `state.get` does not measure the wall's thread: stop and bring it to me before building 469.
472. **A failure of 469 or 470 while the run's other timings are erratic comes to me before a rerun** (same rule as 467). The limits are not raised (Q3c stands).
473. **`busy` on the phone page: approved, in the same lane, builder sonnet/high, with these edges fixed.**
     - What is retried: only `location.searchCities`, `location.setCity`, `location.setCoords`, and only an error with `code: busy`, a numeric `retryAfterSec` and no `reason`. `busy` with `reason: "restarting"` and `busy` without `retryAfterSec` (onboarding, settings file locked) keep today's behaviour. No protocol change.
     - One pending retry per page. A tap on the same control during the wait does nothing. A tap on a different one of the three, or a new search text, cancels the pending retry and replaces it (the latest intent wins). Leaving the location screen cancels it. A dropped connection cancels it, and nothing is re-sent after reconnecting.
     - The control stays shown as in flight across the whole wait. Today `inFlight` is true only while a request is pending (`app.js:78-85`), and that ends when the busy answer arrives, so the state has to be extended over the wait. The neutral toast stays until the answer comes, not for 5 s.
     - Up to 5 sends in all, each after the wall's own `retryAfterSec` (clamped 1..10 s, as the acceptance helper does). Then the existing red error.
     - Text: «جارٍ تجهيز قائمة المدن…». It addresses nobody, so the singular rule does not bite. It goes into the glossary's string list and is subject to the glossary lint like any other string.
     - Tests (mock e2e): busy, busy, answer; five busy then the red error; drop during the wait; the same control tapped during the wait (nothing sent); a different city command during the wait (old retry gone, new one sent); `reason: "restarting"` not retried; busy without `retryAfterSec` not retried.
     - `remote/web/README` and the `busy` row of `remote/protocol/README.md` (the page's behaviour) updated.
474. **`test_int_remote.cpp:353`: fix as you propose.** Seed a known city's exact coordinates and assert. General rule from now: a test does not `QSKIP` on a precondition it seeds itself; that is a failure.
475. **Review and count.** The same reviewer re-reads only the diff; the page part gets a sonnet/high reviewer. The C++ core is not reopened. The coordinator states which fix round of the two this is (the earlier `state.dashboard` fix may already count as one); a measurement question under 469 does not count.

### 2026-12-18 — ruling 471's evidence: why the probe read 0 ms

476. **469 proceeds, with the probe rebuilt first. The coordinator's conclusion stands (the 1.0.0 "0 ms" is vacuous), but the cause is not "blocked by the search": the probe kills itself on the rate limit.** Read, not measured (the stamps were never saved):
     - `remote/protocol/README.md` 7.2: "All messages" is 10/s with a burst of 20 per connection, and a refusal from that bucket is sent with the frame not parsed, so it carries no `re`.
     - The pinger asks about every 20 ms. It spends the burst in about half a second (20 + about 5 refilled = 25), then its next `state.get` is refused without `re`, and `reply_to` waits 5 s for an id that never comes.
     - That gives 25 answers at v1.0.0 and 26 at c27eec0 in runs of different length, all before `t0 - 0.2`, and none in the window. A count that does not grow with the run's length is the mark of a cap by count.
     - A cold pass with the same pinger would fail 471 as "not measured" on every run.
477. **Probe rules for 469.**
     - At most 8 probes a second (one every 125 ms), on its own connection, so the bucket is never touched.
     - A probe counts as answered only when the reply is the state answer to its own id. Any error on the probe connection, `rate_limited` above all, makes the pass "not measured".
     - With a 125 ms interval the check stays "(gap between answers) minus interval <= 250 ms".
     - The stamps are saved in the step's artifact, so the next question of this kind is answered from data.
478. **The second anomaly (`city_search_ms` 0) is most likely the clock, not a buffered reply.** CI runs Python 3.12, where `time.monotonic()` on Windows ticks every 15.6 ms; a loopback round trip shorter than one tick reads 0, and 1078 is 69 ticks. The whole step moves to `time.perf_counter()`. The builder still confirms that the time is taken from the send to the reply with the matching id (`reply_to` already matches ids), and reports if a 0 survives the clock change.
479. **Documents.** `RESIDUAL-RISKS.md:24` is corrected to: the probe of 1.0.0 went silent on the rate limit before the search began, so "0 ms" measured nothing. A scout (haiku/low) lists every other test that polls faster than 10/s on one connection; each hit is reported, none is fixed without a ruling.
480. **Ruling 471's validity conditions change with the interval:** at least 5 answered probes in the window stays; the cold window is expected to be over 1 s, so that holds at 8/s. If the window is shorter than 700 ms the pass says "not measured" and comes to the director with the numbers (469).

### 2026-12-18 — ruling 479's sweep

481. **Notes, not residual risks, and no behaviour change for 1.0.2.** `RESIDUAL-RISKS.md` is for risks of the product; neither hit is one.
482. **Item 3 (`test_int_remote.cpp:1188-1202`): the reason is established.** The same test builds its app with every limit lifted in its options (`limits.allRatePerSec`, the bursts, `maxRefusedPer10Sec` and the rest set to 1e6, a few lines above the loop, about lines 1183-1186 at c27eec0). The clock is not involved. It is not "one refactor away" as long as those lines stay; a one-line comment at the loop pointing at them is enough.
483. **Item 2 (`raw_suite.py:358-371`, `keep_sending`): no change.** It sends after a pre-auth refusal on a connection the server is closing and reads no replies, so the bucket cannot change what it checks. One comment line saying so.
484. **Both comments ride in the plan 3 fix commit** (comment-only, no reviewer question). `tests/soak/soak_b.py:114` is paced by minutes and needs nothing.
485. **Rule for new tests, one line in the tests' README:** a test that polls on one connection stays at or under 8 messages a second, or lifts the limits in its options and says so next to the loop; a poller counts an answer only when it is the reply to its own id (ruling 477).

### 2026-12-18 — the docs step: the card's address form and the printable card

486. **The card is singular and stays singular. This corrects a fact in rulings 459 and 462, not the owner's answer.** Ruling 459 said the guide and the card "keep" the plural without the card having been read; `docs/CARD-AR.md` was already singular («اضغط», «اتصل») when the question went to the owner. His answer was "keep", and what the card has is the singular. It is a one-page crib read next to the screen, it quotes the screen, and the plural would lengthen every line of a printed page. Ruling 462's first point now reads: singular in the app, on the phone and on the card; plural in the guide. The owner is told in one line in the next summary; it is not a question to him.
487. **The guide is plural in its own voice; singular only inside quoted screen text.** Counted at 56e915c in `docs/FOR-MOSQUE-OPERATORS.md`: about 114 plural imperatives against about 16 singular ones («اضغط» 10, «اختر» 3, «اتصل», «افتح», «انتظر» one each). The docs builder reads those 16: a quote of what the screen says stays as the screen says it; the guide's own sentence becomes plural.
488. **`docs/card/card-ar.html`: approved as proposed.**
     - Reworded with `CARD-AR.md` in the same commit, singular, glossary terms («المسؤول», «الفلاشة», «الحاسوب» go).
     - Lint scope D gains `docs/card/card-ar.html`; the change is written in `GLOSSARY.md`'s block and in the lint's `DOCS` list, with a fixture case for it.
     - It is the file the release attaches (`release.yml:62-68`), so this lands before the v1.0.2 tag (ruling 396's docs/card line).
     - The reviewer compares the two files' text sentence by sentence in this commit. Two hand-kept copies of one text are a coherence finding: "one source for the card" goes on the 1.0.5 list (ruling 425), not into 1.0.2.
489. **Sweep for the same hole (scout, haiku/low, report only):** every file with Arabic text that is shipped, served or attached to a release and is outside the lint's scopes. `remote/server/fallback/index.html` is the first to check. Hits come back for a ruling.
490. **The rulings file.** The scratch copy (316–485, now with this batch) replaces the repo copy whole; ruling 451 is in it. It holds no machine path (checked by grep for machine paths and mail addresses), and the path check of ruling 269 still runs before the push. The "Open at the time of writing" tail was last refreshed at ruling 430: the coordinator either refreshes it from the current state or drops that section from the repo copy; it must not be pushed stale.
491. **The future-tense lines** (`OWNER-HANDOVER` 214/216, the UX table's B2 row, `RESIDUAL-RISKS` rows 92/95/96) and the D3 toast are finished after the rebase onto 5fd8bf2, as proposed. A line says "done" only for what is merged on `rebuild`; what is merged but not yet in a release says which release will carry it.

### 2026-12-18 — ruling 489's sweep: shipped Arabic outside the glossary lint

492. **The test for scope is "did we write this sentence for the operator", not "is it shown".** Wording we wrote follows the glossary. Proper nouns and religious text do not: the glossary has no authority over them, and a lint hit there would only teach people to ignore the lint.
493. **`content/data/methods.json`: in scope S now, report-only like the rest.** Its labels are interface wording (e.g. line 17). The lint reads named keys only (the Arabic label and description keys of that file), never every string value, and the key list is written in `GLOSSARY.md`'s block.
494. **`events.json` (`title_ar`) and `tasbih.json` (titles): one report-only run decides, they are not added on belief.** Occasion names and dhikr titles are mostly religious naming. The builder runs the lint over those keys once and brings the hit list:
     - hits that are our own wording (a generic word the glossary fixes, a spelling rule such as the tanween) → those keys join scope S;
     - hits that are only names or sacred wording, or no hits → they stay out, and the reason is one line in `GLOSSARY.md`.
495. **Out, with the reason recorded in `GLOSSARY.md`:** `cities.json`, `countries-ar.json`, `marjas.json`, every `nameAr` of the profiles (proper nouns) and `content/decks/*` (religious text). Their correctness belongs to the content review, not to the glossary.
496. **The profiles: a runner (haiku/medium) establishes how `content/profiles/*.json` reach the wall** (compiled in, staged, or packed), with the line that does it. Any key there that is our own wording follows 493; `nameAr` stays out under 495. If they turn out not to ship at all, that comes back as a finding of its own.
497. **Timing.** Scope changes land with the card's (ruling 488) in one lint commit, with a fixture case per new file. Rewording inside `content/data` waits for 1.0.4 with the other shipped strings (ruling 424), because it changes `content.pack` and the goldens; the scope is settled before the lint becomes failing there.

---

### 2026-12-18 — plan 3: the first cold-pass numbers (run 50266729332, 045782a)

498. **The stamps are valid and the silence is real; its cause is not known, and the stamps cannot tell two causes apart.** One silence of 983 ms that begins when the read begins and ends when it ends, with 1-2 ms answers after it, says "the wall did not answer while the list was being read". It does not say why.
     - **Cause B, blocked:** part of the read, its hand-off, or other work after the restart still runs on the wall's thread.
     - **Cause C, frozen by the cap:** the read is off the wall's thread, but the hard cap stops every thread of the process once the interval's budget is spent. A read that costs about 100 ms of processor time spends one interval's whole budget, and the process then stands still until the next interval, whichever thread wants to run. The synchronous 1078 ms of 1.0.0 fits the same picture. Ruling 469 named this possibility.
     - **Plain starvation by an equal-priority worker is ruled out by the code:** `city_table.cpp:55` already starts the worker at `QThread::LowPriority`, the worker touches nothing of the table, and `finish()` on the wall's thread only stores a pointer (read at 045782a). That reading favours C. It is a reading, not proof.
499. **One diagnostic round, one ci run, before anything else is decided. The plan 3 builder (sonnet/high), on a branch off `l102-city`, nothing merged, no change to shipped behaviour except one log line.**
     - **E1, the cold pass without the cap,** same runner, same probe at 8/s. A worker line in the log gives the read's own duration ("city list: ready in N ms"; it stays afterwards, support can use it). If the longest gap is about the read's duration, it is B. If the gaps stay at the 1-2 ms of the other stamps while the read took tens of ms or more, the wall's thread is free.
     - **E2, a control for the cap itself, test-side only:** under the same cap, with the city list already loaded and the wall idle, a second process inside the same job burns about 100 ms of processor time while the probe runs. If the wall goes silent for about a second because a foreign process spent the budget, the gap measures the cap and not the wall's thread.
     - Both save their stamps. The numbers come to the director whatever they are.
500. **What follows from each result.**
     - **E1 shows the gap (B):** plan 3 has not done its job on the cold path. The fix goes to a critical-builder (opus/medium): a sonnet builder and two reviews have missed it, which is the evidence the routing rule asks for. Verdict by the same reviewer.
     - **E1 clean and E2 shows the foreign silence (C):** the capped gap gate cannot be passed by any correct program, so it is a question about the gate's validity conditions and comes back to the director with both sets of stamps. The builder edits no gate. The director's expected direction, not yet a ruling: the proof that the wall's thread is free moves to the uncapped pass (gap against the logged read time), and the capped pass keeps its total-time and busy-count checks.
     - **E1 clean and E2 clean:** unexplained. One diagnosis pass by a critical-builder (opus/medium) with the three sets of stamps, before any fix.
501. **The 250 ms cold gate stands as a hard check** (Q3c). It is not raised and not turned into a note by anyone but the director, after the numbers of ruling 499. `l102-city` does not merge with it failing.
502. **1.0.2 and plan 3.**
     - Plan 3 is not a regression against 1.0.1 in any outcome: the normal path is clean (4 ms, 3 ms), and the cold path is no worse than the synchronous second of 1.0.0 and 1.0.1.
     - **Time box:** the diagnostic round plus at most one fix round. If `l102-city` is not green by then, 1.0.2 is tagged without it: `rebuild` at 0dc9d86 is green in every job, the lane moves to 1.0.3, and `RESIDUAL-RISKS` row 96 keeps its present wording with "1.0.3". Ruling 491 applies: no document says plan 3 is done unless it is merged.
     - Meanwhile the parts of ruling 396's gate that do not need the final SHA go on (the `FINAL-TABLE` draft, the docs, the M2/D1 attempts of ruling 467). Soak B, the acceptance run of record, signing and publishing wait for the final SHA.
     - **Schedule in words the owner can be given:** 1.0.2 is the nearest release. It is two to three full ci runs away from its tag (the diagnostic, one fix at most, the run of record on the final SHA), then soak B once, signing and publishing; the two rehearsal walls then run in their real night window (ruling 389). No step waits on a person.
503. **Two notes from the same run.** The normal pass's probe windows (4 ms and 3 ms) are "not measured" by design and stay notes (ruling 470). The page bug the new specs found (`setCity`/`setCoords` without `owner`/`el`) is recorded as found by the tests of ruling 473.

### 2026-12-18 — plan 3: the diagnostic numbers (run 50292183779, f814995)

504. **Case C is established: the capped gap measures the cap.** E2 shows a foreign 109 ms of processor time in the job silencing an idle wall twice for about half a second, and E1 shows every probe answered within 0-1 ms through the whole cold window without the cap. Cause B is not shown anywhere. Plan 3's C++ core is not reopened and no critical-builder is needed.
505. **The gate changes, by this ruling and nobody else's hand (ruling 501).**
     - **Capped cold pass:** keeps its hard checks on total time (<= 5000 ms) and busy answers (<= 2). Its probe gap becomes a recorded note that names the cap as the reason and cites this run.
     - **Capped normal pass:** unchanged (ruling 470: 3000 ms, warm 250 ms).
     - **Uncapped cold pass (E1 becomes a permanent part of the step): this is where "the wall's thread is free during the read" is proven.** One core and 512 MB kept, only the processor cap removed.
506. **The uncapped proof needs the read's own time, so E0 must work before the merge.** With 16 probes 125 ms apart and a read of unknown length, a short block on the wall's thread could fall between two probes; "longest gap 1 ms" is strong but not yet a proof.
     - The worker's line gives the read's duration D, and its log time gives the end; the start is the end minus D. The step takes one pair of wall-clock and `perf_counter` readings to place the probe stamps on the log's clock.
     - The probe runs every 60 ms for the first 3 s of this pass (inside the bucket: 20 burst plus 10/s), then 125 ms as now.
     - **Valid only if** D >= 80 ms and at least one probe was sent inside the read. Otherwise "not measured", and it comes to the director with the numbers. With a blocked thread the first probe inside the read would wait at least D minus 60 ms, so:
     - **Hard:** every probe sent inside the read is answered within 20 ms, and the longest gap in the whole window is <= 250 ms.
     - Why E0 was not found is diagnosed in this round (wrong file, or the line not emitted at that level). A line that the step cannot find is not a line support can use either.
507. **E2 does not stay in the suite.** Its numbers go into the step's own comment, the acceptance README and `FINAL-TABLE.md`, with one rule: under this cap no latency under about a second can be measured, for any step.
508. **Documents corrected with the same commit.** `RESIDUAL-RISKS.md:24` and row 96: the 1078 ms of 1.0.0 was measured under the same cap, so most of it was the cap's standstill and not the read; what a real weak PC shows is not known from ci. That stays an owner action already on the list (the hour on a real PC, rulings 346 and 360), now with "the first city search" added to what he watches.
509. **`coordinatesWaitForTheWall` (test_remote_server.cpp:669): the protocol document decides, and the builder shows the line.**
     - `state.dashboard` is a push. If `remote/protocol/README.md` promises nothing about what may arrive between the ack of `location.setCoords` and `location.decided`, the product order is right and the test's assumption is wrong: the test reads on to `location.decided`, tolerating `state.dashboard` only, and the README gains one sentence that a dashboard may arrive at any moment, between those two included.
     - If the README does promise that order, it is a product question and comes back before any change.
     - Either way the fix is proven, not hoped: one test forces the interleaving with the injectable loader (the list becomes ready between the command and its decision) and passes; and one page spec (mock e2e) shows the confirm flow survives a dashboard in between.
     - The builder also confirms that the ready-push is sent only when the dashboard really differs (`location.cityId` changed), not on every load.
     - This is the second time plan 3's ready-push has surprised a test (the Windows-only extra `state.dashboard` before). The reviewer greps the suites for other "next message is X" assumptions after a city command and lists them.
510. **Tier and box.** One fix round: the plan 3 builder (sonnet/high) for 505-509; the same two reviewers read the diff. It is the fix round of ruling 502's time box. If `l102-city` is not green in every job after it, 1.0.2 is tagged without the lane from `rebuild`, as 502 says. A "not measured" under 506 counts as not green for the box and comes to the director.
511. **Recorded:** the diagnostic branch carried a test fix by the coordinator (the fake servicer used `shlex` on a Windows command line). It goes to `l102-city` through the reviewer like any other change.

### 2026-12-18 — plan 3 merged; the go for the 1.0.2 gate

512. **Plan 3: accepted as merged, inside the box.** The uncapped proof is valid by ruling 506 (D = 146 ms, two probes inside the read, slowest 1.1 ms, gap 1 ms). The capped gap (477 ms) is a note. The log line at WARNING with its rule in CONVENTIONS §5 is accepted; so is the `isLoaded()` wait in place of tolerating `/logs/`.
513. **Go for the 1.0.2 gate, on conditions that are all commands or artifacts.**
     - ci 50355456323 on bd8f063 is green in every job, every start gate included (ruling 467: the merged `rebuild` is the start-gate record). *(Annotated by ruling 575: this run was on a noisy runner, control cold median 2227 ms, so by the rule of ruling 575 its differential gates are not measured. The tagged SHA was measured on a quiet runner.)*
     - **The SHA of record is the one that gets the tag.** If anything is committed after bd8f063 (the version line, `FINAL-TABLE`, a doc), full ci and the acceptance run of record are on that last SHA, and the diff from the last green SHA to the tag is shown and holds only what was named.
     - Before the tag, confirmed by grep or diff and not by memory: the version line says 1.0.2; ruling 460's strings (M-G5 Phase 0's three "still" strings, «منطقة الوقت») follow the glossary; `docs/card/card-ar.html` is reworded and in the lint's scope (ruling 488); no document says "done" for anything not on this SHA (ruling 491); the path check of ruling 269 passes.
514. **Start gates on erratic runners, so this does not come back each time.** Three lanes have now failed a start gate on a first attempt with the run's own control erratic. For the gate runs of 1.0.2: one rerun of the windows job is allowed without a call when the failed attempt's own numbers show the runner (a cold start several times the control's, or a spread like 112/28/25). Both attempts go into `FINAL-TABLE.md` as they happened. A second failure, or a failure with steady numbers, comes to the director. No gate is loosened. "Start gates that fail first and pass on rerun, three times in one day" goes on the 1.0.3 list as a finding about the measurement (candidates: more runs with a median, or a warm-up), with a plan to the director; it is not fixed inside this gate.
515. **Order: yours, with two changes.**
     1. `FINAL-TABLE.md` (both attempts of each flaky gate; the plan 3 numbers; E2's numbers and the rule of ruling 507).
     2. The acceptance run of record **and soak B in parallel** on the SHA of record; neither waits for the other.
     3. Tag v1.0.2, sign locally exactly as for 1.0.1 (no key ever in GitHub), publish.
     4. **Before the rehearsal, a check of what was published** (critical-reviewer, opus/medium, read-only): the feed's signature verifies with the compiled-in keys; every asset's hash equals `SHA256SUMS`; the delta's base is 1.0.1; the full package is present; the card asset is the reworded one; the release notes are in the glossary's wording and say that the launcher fix reaches an already installed wall only by a reinstall from a stick (ruling 451).
     5. The two rehearsal walls in their real window (1.0.1 → 1.0.2 by delta, 1.0.0 → 1.0.2 by the full package; ruling 389: publish before 22:30 Riyadh for tonight, otherwise tomorrow night). Then ruling 419's Q5c exception (the literal v1.0.1) is removed.
     6. **Electron removal and `r103` do not wait for the night:** they start right after the tag (rulings 463 and 392), removal first in its two commits with ci green, then `r103` rebased onto it. If a rehearsal wall fails, a fix for 1.0.2 branches from the tag, so nothing merged meanwhile is in its way.
516. **Tiers.** Runs and artifact collection: runner (haiku/medium). `FINAL-TABLE.md`: builder (sonnet/high), checked against the artifacts by a reviewer (sonnet/high). Signing and publishing: the coordinator's own step, as before. The published-release check and the reading of the rehearsal evidence: critical-reviewer (opus/medium). No other agent is needed for the gate.
517. **What comes back to the director:** the acceptance and soak results with the SHA; the published-release check; both rehearsal walls' evidence (read from the run artifacts, ruling 454); and anything that fails twice. Until both walls are read, DOC keeps the wording of ruling 419 for the full-package path ("shown at 1.0.2" becomes "proven" only then), and 1.0.3 is not published.
518. **For the owner's questions, the facts the coordinator may give:** the release he can install today is 1.0.1; 1.0.2 has no link until step 3 is done, and no link is given before the published-release check of step 4; 1.0.3 is the "recovery" release (rulings 349, 380) and is the one advised for the first mosque (ruling 391).

### 2026-12-18 — the pre-tag grep: ruling 460's strings

519. **`TimeWarnZone` changes now, with the other two.** Ruling 460 named «منطقة الوقت» itself, not only the new strings. The term has exactly three uses in what ships and what is documented (`strings_ar.cpp:215` and `:224`, and OPS:354; grep at bd8f063, the glossary's G14 row says the same), so one commit removes the old term everywhere. Leaving `:215` for 1.0.4 would put two names for one thing on one screen in a release whose own new string sits next to it. Ruling 461's "shipped strings change in 1.0.4" stays the rule for everything else.
520. **The three texts: approved as proposed.**
     - `TimeStillOld`: «هذا التاريخ أقدم من إصدار التطبيق فلا يمكن أن يكون صحيحاً. صحّحه أولاً»
     - `TimeStillZone`: «المنطقة الزمنية في ويندوز ما زالت تختلف عن منطقة المسجد»
     - `TimeWarnZone`: «المنطقة الزمنية في ويندوز تختلف عن منطقة المسجد، وقد يظهر الوقت بفارق ساعات»
     - `TimeStillWarn` stays. OPS:354 quotes the new line. The reviewer reads «منطقة المسجد» in the second half against G14 and says whether the glossary allows the short form; if not, it comes back before the tag.
521. **Shown, not said:** the lint's count falls from 296 by exactly the hits removed (G09, R-TAN, G14 ×2 and OPS:354), and a grep for «منطقة الوقت» over the lint's scopes returns nothing. Tests that quote the old text change in the same commit. Any golden that shows these lines is regenerated on ci and looked at before it is accepted.
522. **The gate after it (ruling 513).** This changes compiled strings after the green SHA, so the SHA of record is the commit that carries it, on top of 8ed9984 and 34b9fbc: full ci, the acceptance run of record and soak B are on that SHA. `FINAL-TABLE`'s 1.0.2 section names it. The coordinator applies the change; reviewer sonnet/high, as proposed.

### 2026-12-19 — «منطقة المسجد» (ruling 520's question)

523. **Option (a), with a rule that makes it narrow. No code change, no golden, and the tag does not wait on strings.** In these lines «منطقة المسجد» is not G20's "place": it is the second mention of the time zone in a sentence that has just named it. Spelling it out («…تختلف عن المنطقة الزمنية للمسجد») repeats the long term twice in one line on a settings screen and gains nothing for the reader.
524. **The rule, written into G14 (and one cross-reference line in G20):** «منطقة المسجد» is allowed only as the short second mention of the mosque's time zone, in a sentence that has already said «المنطقة الزمنية». It is never used alone, never as the first mention, and never for the mosque's place (G20: «الموقع»).
     - `strings_ar.cpp:215` and `:224` and OPS:354 meet the rule as they stand at 79df845.
     - `wall_strings.cpp:44` and OPS:251 do not: the short form comes first there, after «فرق التوقيت», which G14 already lists as a loser. They change in 1.0.4 with the other shipped strings (ruling 461), to: «المنطقة الزمنية في ويندوز لا تطابق منطقة المسجد. أوقات الصلاة قد تكون خاطئة — اضبط المنطقة الزمنية في ويندوز». G14's row stops citing `:44` as a kept example and lists it under 1.0.4.
525. **The lint gets the matching rule in 1.0.4, when it becomes failing:** a line with «منطقة المسجد» and without «المنطقة الزمنية» is a hit. Not before the tag: the glossary text is enough for 1.0.2.
526. **Before the tag:** the G14/G20 note rides in the same docs commit as the two `FINAL-TABLE` fixes and the other glossary notes. It touches no compiled file; the diff from 79df845 to the tag is shown and holds only `docs/` (ruling 513). The gate then goes on as ruled in 513-517 and 522.

### 2026-12-20 — 1.0.2 published and rehearsed; the Electron tree; the order of work for 1.0.3

527. **The 1.0.2 gate (ruling 396) is closed.** Read from the two saved evidence files, not from the summary: both walls show the signed feed accepted, the package's sha512 equal to the feed's, arming by the window rule at 02:00, start/apply/trial/healthy in order, no rollback or failed step, version 1.0.2, `config.json` unchanged, and the `.part` never shrinking; one by `package=full` from 1.0.0, one by `package=delta` from 1.0.1. With ci 50505131447 green on the first attempt (start gates included), acceptance of record 0/0/0, soak B clean, and the published-release check accepted, nothing of 513-517 is open.
     - What the director checked himself in the saved copies: `sha256sum -c SHA256SUMS` passes for the four signed files, and the notes as they now stand carry the line that the launcher fix reaches an installed wall only by a reinstall (ruling 451). The critical-reviewer's own verdict text is not among the saved files, so it is taken from the coordinator's report; it goes into `FINAL-TABLE` verbatim.
     - Two commands still to keep with the record: the public assets' digests listed again after the notes were edited, equal to `SHA256SUMS`; and one line confirming that 1.0.1 was also signed with key A alone (the notes say slot A; ruling 515 said "exactly as for 1.0.1").
     - Correction to ruling 515.5: the start window for a dispatch is 22:30-02:15 Riyadh (ruling 389), not "publish before 22:30". The 01:17 dispatch was inside it.
528. **Rulings 258 and 419, final wording for DOC and the handover page:** "Online update is proven by rehearsal on the real feed: by the delta package (1.0.0 → 1.0.1, 1.0.1 → 1.0.2) and by the full package (1.0.0 → 1.0.2). Not shown on the real feed: a download cut in the middle, and 'install now'" (rulings 262, 263). No more than that. The two "not shown" items stay in `RESIDUAL-RISKS`.
529. **The Electron removal: accepted for merge when full ci on its last SHA (f2508f4) is green.** The CONTRIBUTING sentence needs no second review; its one-line diff is kept with the record.
     - `spike-arabic.yml` and `spike-footprint.yml` **stay.** They are not in `legacy-electron`, so they are not Electron files and ruling 463 does not reach them. Whether they still run and what they read is a coherence question: a scout (haiku/low) reports it, and it goes on round 3's list.
     - **The root planning scratch (AGENT_*, AUDIT_*, SPRINT_*, PROJECT_*, `run_agents*.py`, `.a12.patch`, `.hermes` and the like) is the owner's question, one line, recommendation yes, nothing waits on it** (the pattern of ruling 407: his yes named the Electron tree, and these may be his own files). Before asking, a runner (haiku/medium) shows three things: each file is identical on `main` or under `legacy-electron` (nothing would be lost); nothing in the rebuild reads them; and whether any holds a machine path or anything secret-looking. A hit on the third is reported to the director at once, whatever the owner answers, because the repository is public (ruling 269).
530. **The post-release work: two commits, code and docs apart.**
     - **Commit 1, `tools/ci` and the workflow only:** `LEGACY_MARKER_TAG`, its test and its workflow note are removed (ruling 419's Q5c). It changes the marker rules, so the verdict is a critical-reviewer's (opus/medium); the edit itself is fully specified and may be the coordinator's or a builder's (sonnet/high). The rehearsal's own unit tests green.
     - **Commit 2, docs only:** `FINAL-TABLE` filled, `UX-AUDIT-TABLE:5`, every "not released yet" line, ruling 528's wording, rulings 512-536. Coordinator or builder (sonnet/high); reviewer (sonnet/high); path check.
531. **Order of the merges onto `rebuild`:** commit 1 and commit 2; then the Electron removal; then `r103`. `rebuild` is from now the 1.0.3 line (ruling 392).
     - `r103` is brought up by merging `rebuild` into it, not by a rebase, so the three reviewed commits keep their SHAs. The one conflict (`ci.yml`) is resolved by the builder of item 3 (sonnet/high), who wrote that ci step; the critical-reviewer of item 3 reads only the resolution; full ci green on `r103`; then it merges. The conflict was measured before commits 1 and 2 and the removal land: any conflict outside `ci.yml` comes back to the director.
     - `ci.yml` has one writer at a time from here on; several 1.0.3 pieces add a step to it.
532. **1.0.3: what is in it. Both lists so far were short; the table is the source.** `UX-AUDIT-TABLE.md` assigns 26 rows to 1.0.3 (read at `rebuild`). 1.0.3 "recovery" is:
     - **Time:** M-G5 Phases 1-4 (rulings 377-381), which carry B3, D5, D6 and the rest of D4; R9 (ruling 379); D15 and D26, which sit in the same files; W2, R3, W1, R4 (ruling 423).
     - **Update and launcher:** the exit codes with the event table M3, then the package rules (rulings 446-450; the link cycle is done on `r103`); the table's D7, D8 and D12; B7 with D25 (the splash pictures, table lines 108-110).
     - **Phone and protocol:** X1, X2, C11 (ruling 442); the table's C2, C7, C9, C10, C15, C16, C21.
     - **Wall, small:** the table's D1 (the error hint dropped on most surfaces; the settings toasts of ruling 535 are the same fault), B4, B6, D11, D14, D22.
     - **Plans first:** the table's D9 and D10.
     - **Tooling:** the start-gate measurement (ruling 514).
     - **What holds the release and what does not:** the Majors and the critical items above define the gate. A Minor row that is not green when they are does not hold 1.0.3; it moves to 1.0.4 with a line in the table.
533. **Lanes and tiers. At most three builders at once; each lane is one agent continued, not a new one per piece. This amends ruling 381 in one point:** Phase 2 no longer starts with Phase 1 but when Phase 1's interface is committed, because Phase 2 draws the states Phase 1 defines and a second critical-builder guessing them would be paid for twice.
     - **Lane T, time (critical-builder, opus/medium; critical-reviewer):** M-G5 Phase 1, confirming ruling 378 before coding; then W2, R3, W1, R4 and D26 in the same files, each with a test that fails today.
     - **Lane U, update and launcher:** the exit codes with M3 (builder, sonnet/high; critical-reviewer's verdict, ruling 450). Then, strictly after it on the same launcher files, the package rules (critical-builder, opus/medium; critical-reviewer). While the first is built, that critical-builder drafts the plans for R9 and for D7 with D8 (D12 rides with D8). **Their build slot:** the same critical-builder, after the package rules, since they sit in `update_controller` and `integration.cpp`. B7 with D25 comes last in this lane (critical-builder and critical-reviewer, as the table says).
     - **Lane P, phone and protocol (builder, sonnet/high):** X1, X2, C11 with the first shared protocol vectors (critical-reviewer, ruling 442); C2 (critical-reviewer, it changes the location); M-G5 Phase 4 with C16; then C7, C9, C10, C15, C21 (reviewer, sonnet/high). One writer on `app.js` throughout.
     - **Second wave, as files come free:** M-G5 Phase 2 (critical-builder; critical-reviewer; every changed golden to the director); Phase 3 with D15 (builder, sonnet/high; critical-reviewer; the `timedate.cpl` ci step of ruling 379) after Phase 1; Lane W for the small wall rows (one builder, sonnet/high; reviewer, sonnet/high), after Phase 3 where they share `settings_overlay.cpp` or `settings_model.cpp`.
     - **When they start:** Lanes T and P branch from `rebuild` now; none of their files is touched by the three merges of ruling 531. Lane U starts when `r103` is merged.
     - Scouts and runners only for facts and runs. No judge and no design meeting: every design here is approved or comes as a short plan.
534. **Plans that come to the director before any build:** R9; D7 with D8; D10 (PIN recovery, drafted by a critical-builder: auth); D9 (the comparison of ruling 356, drafted by a builder, sonnet/high); and the start-gate measurement (a builder, sonnet/high, from the failed attempts recorded in `FINAL-TABLE`: a median of several runs or a warm-up, with what each would have done to those attempts; the plan changes no limit). Everything else in 532 is specified by its ruling, its approved plan or its table row and needs no call unless it deviates.
535. **The two items from the published-release review.**
     - **The settings toasts without the contact line (`settings_overlay.cpp:262-277`): 1.0.3, inside the table's D1.** D1 is "most error surfaces show only the title", and this is one more surface of it. Errors the operator can fix alone (wrong file type, file too big) may stay title-only: the builder lists the split and the reviewer agrees it.
     - **«الهاتف» in `remote/web/index.html:208-210`: 1.0.4,** with the other shipped strings (ruling 461). If Lane P edits those lines for another reason they follow the glossary then (ruling 460); it does not go looking for them.
536. **The gate for 1.0.3** has ruling 396's shape: all lanes reviewed, the path check, full ci, acceptance of record, soak B once, the guide and the card matching the screens, `FINAL-TABLE`, sign and publish, the published-release check, both rehearsal walls (1.0.2 → 1.0.3 by delta, 1.0.1 → 1.0.3 by the full package). The handover page then names 1.0.3 as the first release advised for a mosque (rulings 380, 391): it closes the time-persistence hole, and its installer is the first to carry the launcher's path rules, event table and splash words (1.0.2's already carries the data-dir fix). Ruling 349's last line stands: if the owner has approved M-G2's pictures by then, 1.0.3 and 1.0.4 ship as one.

### 2026-12-20 — the phone batch that 1.0.2 never built

537. **Recorded as a miss of the gate, the director's included.** Ruling 355's phone batch (the table's C1, C3, C20) and ruling 371's additions (C4, C8, C12) were planned for 1.0.2 and never dispatched; ruling 396's gate had no step that compared the table's rows with the commits, and ruling 532 copied the table's old 1.0.3 column. Nobody uses 1.0.2 and its notes claim none of these rows, so nothing published is false. No patch release: they go into 1.0.3.
538. **Two families of ids have been colliding. From now on every mention carries its family:** `UX-` for a row of `UX-AUDIT-TABLE.md`, `COH-` for a coherence finding. Two errors already came from it:
     - **The table's C4 is not ruling 424's C4.** Rulings 424 and 457 speak of the coherence finding (one label table for the config fields). UX-C4 is the pairing-code message; nothing moved it to 1.0.4. By ruling 371's fallback it is in 1.0.3.
     - **"C11" in rulings 442, 532 and 533 is UX-C11,** the phone half of "the error says call support but not whom": ruling 414 (Q4b) moved it to 1.0.3 because the contact has to travel in the protocol and its schema, which is why 442 calls it a protocol-and-config change next to X1 and X2. The coordinator's note to Lane P's builder is corrected now. If that builder has already matched "C11" to a coherence finding, that finding is reported back by name; it is not built on this ruling.
     - The docs builder re-reads every table row whose reason cites a coherence ruling (420-426, 438-442, 455-458) for the same mix-up, and the two tables' ids are prefixed in the next docs commit.
539. **All seven are in 1.0.3. UX-C1 and UX-C3 are Majors and hold the release (ruling 532's rule); the other five are Minors and ride if green.**
540. **Lane P's order, replacing the list in ruling 533 (same builder, sonnet/high, one writer on `app.js`):**
     1. X1, X2, UX-C11 with the first shared protocol vectors: critical-reviewer (in work).
     2. **The missed batch.** UX-C1, UX-C20, UX-C8, UX-C12 in the page: reviewer (sonnet/high); UX-C12 follows D2's rule (an error stays long enough to read, or until tapped). UX-C3 and UX-C4 in `remote/server` and the pairing code: critical-reviewer, because they change what the pairing path tells the phone. Each row gets the test the table names; UX-C1's test fails today.
     3. UX-C2: critical-reviewer.
     4. M-G5 Phase 4 with UX-C16: reviewer (sonnet/high).
     5. UX-C7, UX-C9, UX-C10, UX-C15, UX-C21: reviewer (sonnet/high).
     Steps 1 and 2 may be reviewed as two diffs by the same critical-reviewer, continued, so the pairing and protocol context is paid for once.
541. **So it cannot happen again: the gate gains a reconciliation step, from 1.0.3 on.** Before the tag a runner (haiku/medium) lists, for every row the table and the rulings assign to the release, the commit that closes it; a row with no commit is either built or moved with a line in the table, by a ruling. The list goes into `FINAL-TABLE`. It is run once now for 1.0.2 as it shipped, over the whole table and the coherence list, not only the phone rows; anything else found missing comes back to the director.
542. **For the record, accepted as reported:** ruling 530's commit 1 (4d8459a, critical-reviewer accepted, 297 tests); ruling 527's two confirmations (the four public digests equal `SHA256SUMS` after the notes edit; 1.0.1 verifies with key A and is refused with B); ruling 529's facts (34 root files identical to `legacy-electron`, read by nothing, no secret found by pattern search). The machine paths in `agent_a-d.bat` and `AGENT_PROMPTS.md` are already public on `main` and under the tag, so removing them from `rebuild` cures nothing there: the owner's one-line question gains a second line saying so, and whether to rewrite `main` or the tag is his alone and is not recommended (it would break the "identical to the tag" proof for little gain: a user name and a folder name).

---

### 2026-12-20 — M-G5 Phase 1 as built (l103-t 0a58980); Lane P step 1 (l103-p 95c5742)

543. **The plan file matches the approved plan by content.** The director's own copy was lost with the scratchpad, so this is a comparison of content, not of files: `mg5-plan-final.txt` has the facts F1-F10 and the rules R-0, R-a, R-b, R-c, R-c+, R4, R11, N3 and `useWindowsTime` that rulings 377-381 name and answer. It is binding as amended by those rulings and by this batch. One statement in it is wrong and is corrected in 544: "there is no schema or protocol change".
544. **R-b on the wire: the schema is relaxed, no new outcome.** The page is served by the wall, so page and server never differ in version.
     - `time.synced`: `ignored` still requires |offsetMs| < 120000. `wall_confirm` and `suppressed` are allowed for any offset. The schema cannot see the wall's state, so README 4.3 carries the rule and a server test pins it: under 2 minutes the reply is `ignored` unless the wall's time is in Doubt.
     - The two invalid examples (`server-time-synced-small-confirm.json`, `-small-suppressed.json`) move to the valid set, described as "the wall's time is in doubt".
     - README 4.3, and the `time.synced` row of 4.2 which states the same 2-minute rule, are amended as ruling 377 already allowed: point 3 gains the Doubt exception (the panel then asks whether the time shown is right, and confirming moves nothing); "No nagging" becomes 10 minutes when the reading was Trusted at the decline and 1 minute otherwise.
     - **Who:** Lane P's builder, as step 1b, now, before step 2; `remote/` keeps one writer. The critical-reviewer of step 1 reads 1b in the same pass.
545. **ackOnly beyond core: it passes through `remote/server`, so the carrier is Lane P's, in step 1b.** Read at 0a58980: `remote/server/commands.cpp:488` calls `proposeFromPhone`, and `remote_server.cpp:796` holds the pending proposal and logs `event=time.confirmed`.
     - **Lane P, step 1b:** the pending proposal in the server keeps `ackOnly`, hands it to the wall's panel interface, and an ackOnly confirmation is logged under an event of its own, not `time.confirmed` (nothing moved). A server test covers both.
     - **Phase 3's builder:** the panel's sentence for an ackOnly proposal (the plan's «الجوال يؤكد أن وقت الشاشة صحيح. أتعتمد ذلك؟», subject to the glossary lint) and the toast by R-0. **Phase 4:** what the page says on a `wall_confirm` with a small offset.
     - **Gate line for 1.0.3:** R-b is complete (schema, README, server carrier and log event, panel, toast, page text) or 1.0.3 is not tagged.
546. **Accepted as built (questions 3, 4, 5, 7):**
     - The two-line guard in `settings_overlay.cpp:530-531`. Phase 3's builder is told; the file has one writer after that. The reviewer looks at one thing in it: it compares the literal `"time.clock_before_build"` where the same file uses `codes::` constants.
     - `confirmTime` pure virtual. It is better than the plan's default: no store can forget the correction silently (F5).
     - perRun on every write of a correction made while Windows' own time is before the build, «نعم» and ackOnly included. Stated as the invariant: it is a property of the write, not of the caller. One test per caller.
     - A newer app's `time.json`: the confirmed time holds for the run and the next start asks. It is never silent (`next.correctionUnconfirmed()` is asserted).
547. **Reload (question 6). perRun wins over the 24 h rule: accepted.** A kept correction after a battery reset would show a time that is late by the length of the outage, and one tap on «نعم» would confirm it.
548. **The 24 h rule asking at every start: accepted for the merge of Phase 1; whether it can be narrowed is a plan question, with no mechanism drawn here.** As built it is on the safe side (never silent). Its cost: a PC with a sound battery and a Windows clock days off shows «الوقت غير مؤكد» after every power cut and every update, to an operator who can only tap.
     - **Lane T's critical-builder brings one page, director's review before any build:** a way to tell "the clock was reset since the correction was confirmed" from "the same sound clock went on", so that only the first asks.
     - **The pass condition is F3a's case:** a reset board whose default date is after the build, confirmed early in one boot, power cut within the hour, and a second boot that reaches the app later than the first did (a disk check). A comparison of Windows' time now with the time saved misses exactly that; the director's first idea was of that kind and is withdrawn. Something that identifies the boot itself may do it; that is for the plan to show or refute.
     - The plan lists its cases (that one; a sound clock days off; Windows set back by hand; a 1.0.2 file; an app restart inside one boot), names what it cannot catch, and lists the tests.
     - **Default if the plan does not close F3a's case:** ruling 378 stays as built, and `RESIDUAL-RISKS` says "a correction of a day or more is asked about at every start".
549. **One owner for "how far the time is trusted" (question 10, third point): a core enum and one constexpr function in `core/time`,** next to the warning bits, mapping the bits to Trusted / Zone / Doubt / Unset in the header table's order. The wall, the settings panel, the phone dashboard and R11's own `trusted` all take it from there; none derives it again. Lane T adds it now, since Phase 2 starts on it; the 16-combination test of the plan moves to it.
550. **The rest of question 10:**
     - A timeout noticed late is judged by the trust when it is noticed: accepted.
     - `useWindowsTime()` under a zone mismatch: accepted in core as built. Phase 3 offers it only when a correction is in force. The critical-reviewer checks one consequence and reports it: a stamp written from a reading that still carries the zone warning, and whether fixing the zone afterwards then raises a false Doubt. If it does, it comes back with the trace.
     - A rollback to 1.0.2 ignores perRun: accepted as a residual risk with its line. It is the behaviour those walls had, and only a failed trial leads there. The key stays additive at schema 1.
551. **UX-D26 moves to Phase 2 (amends ruling 533).** The plan keeps the coupling of the two bits (F7); what the operator reads is the Doubt sentence, which Phase 2 writes. Test there: a lost or damaged time file shows the Doubt wording and never "the date is old". If Phase 2 finds it needs the bits apart, that comes back.
552. **W2 is Phase 2's as well.** Under Unset the onboarding card shows no prayer times; in their place the same sentence as the wall (R-a: a missing time is safer than a wrong one). Choosing the place still works. Doubt and Zone show the times as the wall does. It reads the state through ruling 549's function.
553. **R3: proceed. W1: accepted as proposed** (one definition in `mithnah_config`, the copy removed). "A test that fails today" is waived for W1 only: two identical copies cannot fail a behaviour test; the proof is that the second definition no longer exists.
554. **COH-R4: one owner and one clock.**
     - **The owner:** `core/time` defines the 60 s life of a proposal and the two quiet windows (`kProposalLifetimeMs`, `kDeclineQuietMs`, `kDeclineQuietUntrustedMs`). `remote/server/limits.h` (`timeConfirmMs = 60 * 1000`) stops carrying its own literal: its default is taken from the core constant, and a test fails if the two can differ in a shipped build. If a server test needs a shorter time, the builder says how both ends are shortened together, and that comes back.
     - **The clock:** the monotonic one, for every timer of a proposal, in `core/time` and in `remote/server` alike. The OS clock is the thing being corrected: with it, a decline followed by setting Windows back silences every phone proposal for as long as the clock went back. Test: the quiet window and the 60 s end on time after the OS clock is moved back, and after it is moved forward.
     - **Who:** Lane T does `core/time` and states the interface. The edit in `remote/server/limits.h` and `commands.cpp` is a work order to Lane P (step 2b, after Lane T's interface commit). Critical-reviewer for both.
555. **`RESIDUAL-RISKS`, now, one docs commit on `rebuild`** (coordinator or builder, sonnet/high; reviewer, sonnet/high): ruling 377's two entries (a clock ahead at power-on cannot be detected without a phone; no paired phone and no administrator password means the time cannot be set); ruling 380's hole, worded as present in 1.0.0-1.0.2 and closed when Phase 1 is released, not before; and ruling 550's rollback line when Phase 1 merges.
556. **The flood test (rulings 376, 393):** `flood_suite.py:109` gets its failing bound on tries now. The number first: a runner (haiku/medium) reads the tries printed by the ci runs since 1.0.1 (plain and asan, Linux and Windows) and gives the largest; the bound is three times that, rounded up (ruling 376). Then one small change with a deterministic check: focused-builder (haiku/high), reviewer (sonnet/high), merged on its own. It waits for no lane.
557. **Review of Phase 1: as proposed, one critical-reviewer once ci has compiled it, not before.** Nothing has been built with Qt yet, so ci is the first real evidence. The reviewer is given rulings 543-554 as the accepted deviations and may bring evidence against any of them; it also reads the changed assertion in `test_wall_controller.cpp` (ClockDate became None under the plan's stamp rule R4, which is not COH-R4) as a behaviour change, not as a test fix.
558. **Lane P step 1, accepted pending ci and the critical-reviewer.**
     - **P1:** no custom keyword that validators must enforce. `maxLength: 240` stays as the outer bound (a string of 240 UTF-16 units never has more than 240 code points). The real bound is written in the schema as an annotation only (`$comment`), naming the vector rows that pin it. One enforcing mechanism: the code, with `vectors.json`.
     - **P2:** accepted. Nothing before authentication carries the contact. The builder lists the pre-auth messages that say "call support"; each is worded so it does not promise a contact the page cannot show (the none-case sentence of 559).
     - The builder having read "C11" as UX-C11 before the correction is recorded; nothing to revert.
559. **P3, the sentence when no contact is written: both, in two lines, the first answering "whom do I call now".**
     - line 1: «اتصل بمن ثبّت الجهاز.» It is the card's sentence (`CARD-AR.md`, after a power cut), so the phone and the paper in the operator's hand say the same thing; ruling 354's «ركّب» is not the glossary's verb.
     - line 2, muted: the builder's sentence, «لم يُكتب رقم أو اسم للدعم بعد. اكتبه من إعدادات الشاشة ثم متقدّم». It keeps G04's «الدعم».
     - Both are subject to the glossary lint; the reviewer reads line 1 against G04 and G30 and against the catalogue's «تواصل مع من ثبّت التطبيق» (`messages_ar.cpp:153`), and reports if three wordings of one instruction remain: that is then a 1.0.4 string item.
     - **The wall's own none-case (`app/shell/strings_ar.cpp:46`) appears to lack line 1, against ruling 354.** That rests on one grep: UX-D1's builder confirms it and, if so, aligns the wall to the same two lines in 1.0.3 (its goldens change once, with D1's).
560. **Order and merges.**
     - Lane P: step 1b now (rulings 544, 545); then step 2 (ruling 540); step 2b (COH-R4's server part) when Lane T's interface is committed.
     - **Step 1b is on `rebuild` before Phase 1, or in the same merge.** Phase 1's files are core only, but once it is merged the server answers `wall_confirm` under 2 minutes in Doubt, which today's schema forbids and the test host checks. Lane P is free, so 1b goes first.
     - Otherwise the lanes merge apart, each when reviewed and green. `rebuild` is not a release; what must be whole is the tag (rulings 541, 545).
     - Id families (ruling 538), applied to this batch: W1, W2, R3, R4, X1 and X2 are `COH-` findings; D26, C1 and the like are `UX-` rows; R-b, R4, R11 and N3 without a prefix are the M-G5 plan's own rule names.

### 2026-12-20 — the zone hole; COH-R4's confirmation rules; ruling 548's page; plans R9 and UX-D7/D8/D12

561. **Q1 is a real hole in the time itself, and it holds 1.0.3.** A correction confirmed while Windows' zone is wrong carries the zone error; when somebody later fixes the zone, the wall is hours off with no warning. The two tests on `l103-t` state it exactly (`test_time_source.cpp:604`, `:629`: Windows on +0 in a +3 mosque, phone time confirmed, zone fixed: 3 h fast and Trusted). That it is in 1.0.0-1.0.2 is so far a reading of the same functions; ruling 563 shows it or refutes it.
     - **Not (a):** refusing the phone under a zone warning leaves an operator who cannot change Windows with a wall that is known wrong and no way out. Agreed with the coordinator.
     - **(b) is the floor, not yet the answer.** It turns a silent error into a question, but the question stands next to a time that is hours off, and one tap on «نعم» confirms it. It also has a case nobody listed: if Windows sits on a zone with summer time, a correction tied to the wall fields is wrong by one hour at every switch, so "a DST change must not raise a Doubt" would be the wrong rule for (b).
     - **(c) without the guess, the director's lean, to be attacked and not built on his word (ruling 548 was a lesson):** the coordinator's objection to (c) is right as (c) was put, because adjusting by the change of offset must assume what the person did. The guess is not needed: Windows' UTC instant does not move when the zone or summer time changes, and it moves by exactly the amount set when the clock is set. A time confirmed from a phone is therefore tied to that instant, not to the wall fields. A zone fix then changes nothing on the wall, with no question; a set clock moves it, as today.
     - **A state the lean must not hide:** with Windows' UTC right and only the zone wrong, the tied correction is 0 ms, and "no correction" today means "read the wall fields". So "tied to the instant, zero" is a state of its own, saved as such, and the rules that go by the correction's size (24 h, perRun, `useWindowsTime`) are restated for it.
562. **It goes through a plan and one independent reading before any build.**
     - **Draft: Lane T's critical-builder,** two pages at most: the case table over (Windows' UTC right or wrong) × (zone right or wrong) × (phone time, «نعم», `useWindowsTime`) × what happens afterwards (zone fixed, clock set, both, a summer-time switch; app running or not), for (b), for (c) as the builder first put it, for the tie to the instant, and for the tie with (b). Each cell: right, asked, or silently wrong.
     - **Pass conditions:** no act on Windows' zone alone turns a right confirmed wall wrong without a warning; no question is asked that the app can answer itself; a `time.json` of 1.0.0-1.0.2 that holds a correction is asked about once and then saved in the new form; a stamp written by «نعم» or `useWindowsTime` under a zone warning raises no false Doubt after a zone-only fix; the cells that stay wrong are named (the director expects "Windows' clock set while a correction is in force", the known N1, cured today by `useWindowsTime` and later by jump detection).
     - **The independent reading: a judge (opus/medium, fresh context, read-only) tries to break the table before the director's verdict.** This is a small design meeting in the routing rule's sense (a design question in the time core, one draft, one judge), and it amends ruling 533's "no judge" for this one item.
     - **Phase 1 does not wait for it.** Phase 1 neither opens nor widens the hole, and the two tests stay marked OPEN. The fix is a piece of its own in Lane T, before the tag.
563. **For 1.0.0-1.0.2: shown first, then written.** The two cases are ported to the test API of tag v1.0.2 (they are written against `l103-t`'s) and run in ci on a throwaway branch off the tag, the unit job only. If they show the same result there, `RESIDUAL-RISKS` gets the line for 1.0.0-1.0.2 and the guide gets one sentence now: after changing Windows' time zone, look at the wall's hour, and if it is wrong send the time from the phone again. If they do not, it comes back.
564. **Q2, COH-R4's confirmation rules: accepted.**
     - (i) Confirming saves the phone's time plus the monotonic time passed, against Windows' time at that moment.
     - (ii) An ackOnly question whose shown time has moved 2 minutes or more from the phone's answers `time.proposal_expired` (2003, «انتهت صلاحية اقتراح تصحيح الوقت»). Whether those words fit a question that proposed no correction is Phase 3's to settle with the panel.
     - The 60 s boundary: one rule, valid through 60 s inclusive; the server expires at `>`. One test at exactly 60 000 ms on each side.
     - A phone that agrees with a time that is both Unset and in Doubt being IgnoredSmall: accepted.
565. **Q3, ruling 548's page: do not build it. Ruling 378 stays as built.** The page is honest and its result decides: across a power cut the two cases cannot be told apart, and the power cut is the common case. A registry mark, two uptime counters and a ci matrix on Windows 7 and 11 to spare the question after updates only is not a trade worth making. `RESIDUAL-RISKS`: "a correction of a day or more is asked about at every start". The page's second question (a perRun time surviving an app restart) falls with it; ruling 568's hold is what protects that time.
566. **Order (amends ruling 560):** Lane P does step 2b straight after 1b, then step 2.
     - **Steps 1b and 2b go on a branch of their own off `rebuild`,** not on top of step 1: step 1's X2 e2e spec is red with its cause unknown, and Phase 1 must not wait behind it. If 1b or 2b needs something step 1 added (the vectors file), the builder says so and it comes back.
     - **Phase 1 and step 2b merge together.** A merge candidate of `l103-t` with that branch gets full ci, and that run is Phase 1's ci of record, since `test_remote_server` timeSync cannot pass on `l103-t` alone. The critical-reviewer reads each lane's diff.
567. **Plan A, R9: APPROVED WITH CHANGES.** "R9" is the M-G5 plan's rule (ruling 379); "COH-R9" in the repo copy is a mislabel and is corrected (A6: yes).
     - **A1: yes.** Automatic exits wait when a restart would lose the time.
     - **A2: yes, with no upper limit.** The weekly restart is a precaution against slow growth; soak B measured +0.41 MB in five hours and no handle growth. Against that stands a certain loss: a wall whose time was set from a phone comes back with no prayer times until somebody with a phone returns. Such a PC also restarts at every power cut anyway.
     - **A3: yes for now, Doubt and Zone install as today; it is read again when ruling 562's table is in.** Where a wrong zone makes the quiet window fall at the wrong hour, the wall's own prayer times are off by the same hours and the warning is on the wall; a dark minute adds little to that. Where the time is right in spite of the zone, the window is right. Holding every mis-zoned wall back from updates for ever would cost more than it protects. The exception is ruling 561's silent case, where no warning is up; ruling 562 is its cure, not this plan.
     - **A4: yes. A5: yes,** the grace repair with its test.
568. **Changes to Plan A.**
     - **`LostAtRestart` is asked of `core/time`, not computed in `integration.cpp`.** "This time will not survive a restart" is the perRun rule, and ruling 549 gives such answers one owner; the arithmetic `now.utc - correction < buildTime` in a second place would also go stale the day ruling 562 changes the anchor. Lane T adds the answer to the reading; plan A reads it.
     - **One name for the fault.** This plan says «تاريخ الجهاز غير صحيح»; the M-G5 plan's new wall line says «ساعة الجهاز غير مضبوطة». The wall, settings and the USB question name the unset clock with the same words; Phase 2's builder and this one settle them before either commits a string, and the glossary gets the entry.
     - The `RESIDUAL-RISKS` entry of section 8 ("a wall with a dead clock battery neither updates nor restarts by itself") is part of the build, not a follow-up.
     - **The health guard gets an owner and a gate line.** `missingForHealth` (`integration.cpp:571`) calls a wall with `prayers == NoData` unhealthy. Phase 2 adds the unset state that blanks the prayers; if that state counted as missing, a dead-battery wall taking 1.0.3 would fail its trial, roll back and bar the version, and neither acceptance nor the rehearsal would see it (their clocks are after the build). **Phase 2's builder, who introduces the state, writes the test** (an Unset wall is healthy; a wall with no prayer data is not) in the same commit; plan A's test 10 then guards it. **Gate line for 1.0.3:** that test exists and is green.
     - Starts after Phase 1 is on `rebuild`, as the plan says.
569. **Plan B, UX-D7, D8, D12: APPROVED WITH CHANGES.**
     - **B1: yes** (the existing toast). **B3: yes** ("ours" by name, folder or result code). **B4, B5, B6: yes** (24 hours of wall-on time, on the wall, no version number). **B7: yes** (commit B4 after Phase 2; D8 is a Major and holds the release). **B8: yes.**
     - **B2: yes, with one change. A stick already in at start is spoken about once, not after every power cut.** In a town with frequent cuts a forgotten bad stick would put a 28-second toast over the prayer row at every start, at the moment people look up for the time, until it is wallpaper. **Requirement:** the same refused file, still in at a later start, is logged and not announced again; a different file is announced; a stick put in while the app runs always speaks; whatever is remembered holds nothing read from inside an unverified file. Where and how it is remembered is the builder's choice, stated in the commit. Test: two starts with the same bad stick give one toast; a different file gives a new one.
     - **Two claims the plan states from reading, to be shown:** (1) the launcher's rollback restores the old ledger before the old version starts, so no false "updated" follows. The plan's tests 9-11 are app-side fixtures and cannot show what the launcher restores: it is shown by a launcher test or by the acceptance `bad-version` step (the ledger read after the rollback), and the builder says which. (2) The wall row keeps at least 20 px at 720p in the crowded case (the plan's test 15).
     - The new strings are subject to the glossary lint («ركّبه» for a stick is read against the glossary's verb).
570. **Tiers for the two builds.**
     - **Plan A, and B1-B3 of plan B: critical-builder and critical-reviewer, as proposed.** They are update arming, the scan's verdict and the ledger. One agent, the one who drafted both plans, continued.
     - **B4, the wall row: builder (sonnet/high) and reviewer (sonnet/high),** after Phase 2; every PNG to the director with Phase 2's. It draws a line from a state the critical-builder has already produced; nothing in it decides an update.
571. **Lane U's start (amends rulings 533 and 560).**
     - **B1 starts now,** on a branch off `rebuild`. By plan B's own file list its only overlap with `r103` is one line in `core/update/CMakeLists.txt`. The coordinator checks that list against the approved exit-codes plan (ruling 448): if `integration.cpp`, `usb_watch` or `usb_scan` is in it, B1 waits for that item instead.
     - When `r103` is merged: the exit codes with M3 (builder, sonnet/high), in parallel with B1.
     - Then, on the critical-builder: the package rules; plan A (after Phase 1); B2; B3. `update_controller` has one writer at a time: the exit codes first, then this sequence.
     - UX-B7 with UX-D25 stays last in the lane.

### 2026-12-20 — the merge branch for Phase 1 (deviation from ruling 566)

572. **Accepted: `l103-w` as built.** Ruling 566 kept 1b and 2b off step 1 for one reason, a red spec with an unknown cause. The cause is now known and lies in the test (the equator point is a far move, and the spec's `.first()` picked the hidden box), so the reason is gone and a rebuild by cherry-pick would buy nothing.
     - **Conditions, the coordinator's own:** full ci on `l103-w` with step 2b on top is green, the X2 spec included; that run is Phase 1's ci of record. Two critical reviews, one for Phase 1 with 2b, one for step 1 with 1b. If X2 is still red there, or step 1 is returned, the branch is rebuilt as ruling 566 says.
     - **One thing the step 1 reviewer is asked by name:** that the X2 fix (7a70075) changed the spec to answer the far-move question as an operator would, and did not weaken what the spec asserts about (0,0).
     - Step 2's rows stay on `l103-p` and merge after their own reviews.
573. **Recorded:** the exit-codes plan was recovered (`plan-423-recovered.md` in the scratchpad) and names none of B1's files; B1 has started, as ruling 571 allowed.

### 2026-12-20 — the start-gate plan (rulings 514, 534)

574. **The start-gate plan: APPROVED WITH CHANGES. Phase A is built for 1.0.3; phase B is not built now.** Read in full, sections 0-8. The plan does what ruling 534 asked: no limit moves, the rule is replayed against all 31 recorded measurements with the current rule reproduced exactly first, and it says plainly what it could not verify. Its strongest finding is not the false failures but the false passes: on a noisy runner a launcher 500 ms slower stays green in 4 of 11 runs today.
575. **The twelve questions.**
     - **Q1, Q2: yes.** The runner's state comes only from the control's cold median against ruling 72's own 1000 ms line. An over-limit absolute value is FAIL on a quiet runner and NOT MEASURED on a noisy one; a noisy "pass" of a differential is no longer a pass. This amends ruling 72 in two sentences ("always absolute on every runner"; "a noisy median at or below the limit is a conclusive pass"); its limits and statistics stand.
     - **Q3: 20 pairs.**
     - **Q4: red at the release check only,** with the two additions of ruling 576.
     - **Q5: phase A now; phase B is decided after 1.0.3, on data.** See ruling 577.
     - **Q6: yes.** A FAIL on a quiet runner comes to the director with its pairs and is never remeasured automatically.
     - **Q7: no change of statistic.** Each candidate would have rescued some past failure, and that is the wrong reason to choose one.
     - **Q8: 16 of 20.** The share of ruling 72 is kept and its count follows the pair count; "8" at 20 pairs would mean nothing. The branch has never fired, and the plan's replay shows the scaled one fails none of the 55 noisy concatenations.
     - **Q9: yes.** Ruling 514's two heuristics are withdrawn: the plan shows the first does not discriminate and the second is the launcher's own spread. From now: NOT MEASURED may be re-run on a fresh machine up to three times without a call; three in a row, or any quiet FAIL, comes to the director.
     - **Q10: out of scope;** the app-to-control ratio is printed as information only.
     - **Q11: C is closed as "undecided, leaning sampling variance".** One record is corrected with it: ruling 467 called Lane L's first attempt "runner noise" and accepted the lane on its second. The first attempt was on a quiet runner and the second on a noisy one, so the second proved nothing. Lane L's evidence is the five later quiet runs on an unchanged launcher source (-112 to -51 ms). The acceptance stands on that.
     - **Q12: yes.** The 4bc44e6 attempt goes into `FINAL-TABLE` with the words "omitted at the 1.0.2 gate". With it, ruling 513's citation of run 50355456323 (bd8f063) as "start gates included" is annotated: that runner was noisy. The release does not depend on it: 4a4cff9 was measured on a quiet runner and passed every gate.
576. **Two additions for ordinary pushes, so a real slowdown does not ride on warnings.**
     - **A NOT MEASURED that hides an over-limit absolute value is its own state in the printed line and the verdict file** ("over the limit on a noisy runner"), apart from a NOT MEASURED that is only the differentials. The first is the one that may be a real slowdown.
     - **A branch that changes `launcher/` or the app's start path is merged to `rebuild` only on a MEASURED, PASS run.** Other branches may merge on NOT MEASURED. An "over the limit on a noisy runner" on `rebuild` itself is re-run until it is measured (the coordinator's step, no call); what comes to the director is a quiet FAIL.
577. **Phase B (a separate start-gates job on up to three fresh machines): not now.** It changes the workflow's shape and moves the measurement to a machine other than the one that built the bits, to save machine-minutes that cost nothing on a public repository; what it saves in waiting is about one 55-minute rerun at one tag in three. The verdict file of phase A records the control's median for every run, so after 1.0.3 the noisy share is known from more than one week's 31 samples. Phase B comes back then with that number, or not at all.
578. **Releases already out.** The three tagged SHAs were measured on quiet runners with every gate passing: rows 16 (4312785, v1.0.0, control 480), 17 (b31998e, v1.0.1, 532) and 31 (4a4cff9, v1.0.2, 611) of the plan's table. So the hole in `Test-AnyFail` (it lets `inconclusive` and `cold_not_achieved` exit 0) let nothing through at a tag; the v1.0.0 row needs no further look. `FINAL-TABLE` says so in one line.
579. **Changes to the plan.**
     - One reviewer, not two: a critical-reviewer (opus/medium) reads the whole of phase A, since the rule and the release step decide together what may be released.
     - The release step fails closed in every doubtful case the plan lists (no artifact, expired, wrong SHA, malformed, `measured: false`), and the plan's unverified point (which attempt's artifact a download returns after "Re-run job") is settled by a real rerun on a throwaway branch before the release step is trusted, not by the `run_attempt` field alone.
     - The history fixtures of the plan's tests 13 and 14 are part of the build; they are what keeps the 1000 ms line honest if the runners change.
580. **Tier, slot, release.**
     - Builder (sonnet/high), the plan's author continued; critical-reviewer. Agreed as proposed.
     - **Slot:** phase A's edits to `ci.yml` and `release.yml` go in right after `r103` merges and before the exit codes, so that every later launcher merge is judged by the new rule (ruling 576). The work in `tools/ci/coldstart.ps1` and its tests touches no lane's file and starts now.
     - **In 1.0.3, before its gate.** Gate lines: the SHA of record shows `START GATES: MEASURED, PASS`, the release check reads it, and `FINAL-TABLE` carries that line for every gate run.
     - **Until phase A is merged,** the same rule is applied by hand: the coordinator reads the control's cold median in the windows log; above 1000 ms the run is not measured and may be re-run, at or below it a failure comes to the director.

### 2026-12-20 — the support number shown with its groups reversed

581. **Q1: yes, now, as its own small piece, in 1.0.3 and holding it.** A line whose only purpose is to say whom to call must not show the number wrong. Branch off `rebuild`; builder (sonnet/high), reviewer (sonnet/high); as proposed: one helper in `app/text` used by both places, the same vector rows as the phone's helper, line 1 of the none-case (ruling 559), and a test on the visual order in Qt (glyph positions), since libfribidi is not the renderer.
     - **Shown, not inferred:** one golden of the error toast with a number typed in three groups, at the three sizes. Until Qt has drawn it, "reversed on the wall" is a strong inference and the fix is unproven.
     - **The sweep is wider than `feature.cpp:33` and goes first to the pairing code.** Every place that shows two or more digit groups separated by a space, a dash or a slash, on the wall and on the phone: the pairing code, dates, times, coordinates, versions, the support code. If the pairing code is shown in groups and reads reversed anywhere, that comes to the director at once: an operator would type a wrong code. Each hit is fixed with the same helper or closed with a rendered picture showing it is right.
     - The rest of UX-D1 (the hints dropped on most error surfaces) stays where ruling 533 put it; its builder starts from this helper.
582. **Q2: yes to both, after one fact.** A runner (haiku/medium) establishes which of the two wall lines and the phone line exist at v1.0.0 and v1.0.1 (the toast's contact came with UX-D3 in 1.0.2). Then `RESIDUAL-RISKS` names the releases truthfully, and the guide and the card say now: write the support number without spaces or dashes. That sentence stays true after the fix and can remain.
583. **Q3: `l103-w` stays.** Ruling 572's fallback was for a return that put step 1 itself in doubt. One small commit on top, the same reviewer on the delta, full ci again: agreed.
584. **Q4: yes, `lostAtRestart` says true whenever the confirmed time lives only in this run,** whatever the reason: perRun, or a time file the app may not write (a newer app's). Ruling 568 tied it to perRun because that was the only case then known; the question the update rule asks is the one the coordinator states. `core/time` stays its one owner, and the header says "the time shown would not survive a restart". Test: a confirmed time over a newer app's file holds back the automatic exits.
585. **N2: no objection.** «اتصل بمن ثبّت جهاز الشاشة.» on the phone, as the glossary asks there; the card keeps its own words, where "the device" can only be the wall's PC. This amends ruling 559's line 1.
586. **Noted:** the zone plan (ruling 562) is with the judge and its author recommends a fifth candidate; the verdict follows the judge's report. UX-D7 (B1) is committed and awaits its hand-back.
587. **For the owner's question about the unified architecture, the facts as they stand (ruling 397's four conditions):**
     - Rules written in one place, the checkable ones as ci checks: partly. In place: the include graph, the glossary lint (report-only until 1.0.4), the link-cycle check, `vectors.json` for the protocol, the keyed-release check. Coming in 1.0.3: the package rules with shared vectors, the exit-code and event tables, one owner for the time's trust and for the proposal timers.
     - Every finding with a disposition: rounds 1 and 2 are ranked and assigned across 1.0.2-1.0.5; the 1.0.2 share is closed, and ruling 541's reconciliation now checks each release against its rows.
     - A sweep that finds no new Major: round 3 has not run; it runs after the 1.0.3 fixes land (rulings 429, 444).
     - A completeness critic signs: not yet; it is the last step, at 1.0.5 "coherence".
     So the directive is not met yet and is not claimed; 1.0.3 carries the critical part of it, and the release that can claim it is 1.0.5.

### 2026-12-20 — Phase 1 with 2b returned: B1 and the reviewer's notes; two small phone questions

588. **B1: yes, `{0, true}`. This amends the "without a question" half of ruling 377 R-c.** A correction made for one run is still dropped at the next start, but it leaves the question behind. Read in the Lane T checkout, where the change already stands (`time_source.h:54`): `trustOf` puts "before the build" first, so Unset still wins while Windows is before the build; a confirmation made once Windows is after the build is saved without the per-run mark (`saveCorrection`: `windows < buildTime_`), so the question is asked once and not at every start; and in Doubt a phone time that differs still asks at the wall, so the person can correct and not only confirm.
     - The three tests that assert "no question" change. The case that found it (Windows behind on a sound battery, off for longer than the error) becomes a test of its own in the real suite, not only the shim.
     - What it does not cure, said plainly in `RESIDUAL-RISKS`: in that case the question stands next to Windows' wrong time, and «نعم» makes that wrong time trusted. It is no longer silent; it is right only when a phone sends the time.
589. **N1: in this round, as the reviewer asks.** A failed write must not leave the new stamp in memory: a confirmation that returned an error changes nothing. Two separate commits (B1, N1), the delta to the same reviewer, full ci on `l103-w`: agreed.
590. **The partial detector: yes, in this release, by Lane T now, as a third commit of its own.** The requirement, not the mechanism: from the moment Windows' own time reads after the build while a per-run correction is in force, the wall neither shows the sum nor is Trusted. The lean, for the builder to confirm or refute: the same result as B1 gives at the next start (correction dropped, the question asked), so that one rule covers both. Tests: Windows repaired in the same run under a per-run correction (the 17-years case) ends in Doubt at Windows' time; the per-run correction is untouched while Windows stays before the build. The same reviewer reads it with the other two.
591. **N2 and N3 are the zone hole's family. Ruling 562's question is restated to hold all of it: one design, not a mechanism per case.**
     - **The question:** what may move the time a wall shows after a person has confirmed it? Only a person's confirmation at the wall. Not a change of Windows' zone or of the mosque's zone, by a person or by the calendar (condition 1 is widened as the coordinator proposes); not Windows' clock being set, by a person or by the internet time service.
     - **Rows added to the table, each split in two, "while the app runs" and "across a restart":** the mosque's zone corrected by `setZone`; summer time in the mosque's zone that Windows does not follow; the time service correcting Windows while a correction is in force; Windows repaired under a per-run correction (ruling 590 covers its running half).
     - **What a row may end as:** a green test, or, where the judge finds it cannot be told offline across a restart (as ruling 565 found once already), a named line in `RESIDUAL-RISKS` by a director ruling. Nothing in between: no row is left silent and unnamed. The time service syncing at boot before the wall starts, the calendar change while the PC is off, and a zone fix followed by a restart are the rows where that is likely.
     - **Order.** The judge's pass in flight is not stopped; it finishes on the plan it has. The plan's author (the same agent, continued; critical-builder tier) then writes an addendum for the added rows, and the same judge is continued for the addendum only. The director's verdict covers both together.
     - **For the author only, not in the judge's brief, a direction to test and not a ruling:** a wall runs day and night, so most of these happen while the app runs, where the monotonic clock sees Windows' clock move while real time did not. If that holds, ruling 590's detector is one row of the rule. Ruling 377 deferred jump detection to Phase 5; the addendum says how much of it this needs.
     - **A bound:** if the whole does not fit in `core/time` at about the size of Phase 1, the addendum says what it would cut, and that comes to the director before anything is built.
     - The reviewer's state table: please save it as a file in the scratchpad and give it to the author and the judge.
592. **N3, the two questions.**
     - **Yes, the 17-years case holds 1.0.3 by itself:** the Unset wall tells the operator to fix Windows, and doing so must not produce a confident wrong date. Ruling 590 is its fix.
     - **Gate lines for 1.0.3:** the way out exists on screen (`useWindowsTime` has a caller; Phase 3 is already in 1.0.3 by ruling 533, so this adds no work, only a line); every row of ruling 591's table is green or named by a ruling; the two pinned OPEN tests of ruling 561 are rewritten to the new behaviour, not deleted.
593. **N5: 1.0.3 for what a person sees, and it becomes a rule with a check.** Every date and time shown on a screen, and every decision about prayer or the day, comes from the time source, not from Windows' raw clock.
     - A scout (haiku/low) lists every raw-clock read outside `core/time` and the clock's own implementation, on `l103-w`, by pattern: `QDateTime::current`, `QDate::currentDate`, `QTime::currentTime`, `GetSystemTime`, `GetLocalTime`, `system_clock`, `std::time`, and any use of the clock interface's read outside `core/time`. My own grep on `rebuild` for the first seven finds only `settings_model.cpp` (1), `platform.cpp` (2), `run_probe.cpp` (2) and `launcher/win/util.cpp` (5), and not the sites the reviewer names, so the last pattern is the one that matters.
     - **Owner of the screen sites** (the place card's date, the tracker's Friday check and automatic prayer): Phase 2's critical-builder, with COH-W2 (ruling 552); critical-reviewer. If the tracker's reads sit in a file another lane holds, they go to that lane as a work order.
     - **Not assigned by this ruling:** any site in the update quiet window, the weekly restart or the launcher. Those are critical areas, the launcher cannot be changed online, and whether they should follow the corrected time is a design question. They come back to the director as a list, whatever the count.
     - **The check:** a ci step fails on a new raw-clock read outside an allowed list. Tooling, builder tier, after the sites are moved.
594. **N7: yes to both lines in `RESIDUAL-RISKS`.** A hardware clock that stands still or runs slow while the PC is off cannot be detected offline (an hour late after an hour's cut, silently). And "Windows' clock set while a correction is in force", named for 1.0.0-1.0.2 as it is, with the time-service case in it, reworded when ruling 591's design is released. **N4** (the one-shot timer rounded to whole seconds on Windows) goes to Lane P as proposed.
595. **Q-A: yes.** G04's exemption becomes `من ثبّت (الجهاز|جهاز الشاشة)`, for the reason already in the row: it names the one-time installer, not the support role. Both places change together (the table row and the TSV), and the row's note names the phone's sentence of ruling 585 beside the three it lists. The lint count on `l103-w` returns to 291; if it does not, the difference comes back.
596. **Q-B (UX-C12): option 2.** A tap on the contact line does not hide the message; a tap anywhere else on it still does. A close button would add a control and a word to every error for the sake of one line. Tests in both browser engines: a tap on the number leaves the message up; a tap elsewhere hides it; the number can be selected. A long press is tried once by hand or in the engine test and its result written in the commit, since copying is done that way on a phone. Lane P's builder and reviewer as they are.

### 2026-12-20 — The zone plan: verdict of record

597. **The zone plan: APPROVED WITH CHANGES, as the judge's design (his lines 1-10). It is Lane T's build order for 1.0.3.** Read in full: the plan, the judge's report, the earlier state of `core/time`. A phone time that moves the wall is tied to Windows' UTC (wall = UTC + k, k = 0 allowed and distinct from plain); «نعم», an agreeing phone and "no correction" keep the form they find; `useWindowsTime` ends in plain. This replaces the lean of ruling 562 and option (b): the judge's count shows (b) ends where today does for an operator who taps «نعم», and asks ten times as often.
     - **His four changes are all accepted:** the "unconfirmed" mark written at once when Windows' offset changes under a tied time while the app runs (the next start asks once); `setZone` never asks and never marks; the offset is not tracked while Windows is before the build, and a dropped per-run time drops k, d and the mark; the question shows times, not a bare «نعم».
     - **Also accepted: every confirmation is written to disk before the call returns,** and a failed write leaves the question up. This is the same rule as ruling 589, for the whole path.
     - **The file:** `schema` stays 1; `correctionMs` is rewritten as k − d with the new keys so 1.0.2 reads what it reads today; the three disagreeing, or one new key missing, is unconfirmed.
     - **Tests:** the judge's list "Tests that must exist" is the list, every line. The OPEN phone test of ruling 561 becomes "stays right"; the OPEN stamp test keeps its result.
     - **Build:** Lane T, critical-builder, after the three Phase 1 fix commits; two commits as the plan says (the tie with the file, then the questions); the same critical-reviewer. A deviation from a line of the design comes back before it is built.
598. **Z2: the contradiction in ruling 562 is real, and its fifth pass condition is replaced by the judge's wording:** "At most one question each time a zone disagreement ends, or at the first start after Windows' offset changed under a phone time; never because the mosque's place was corrected in the app."
     - **This also narrows ruling 591's first bullet.** "Only a confirmation at the wall moves a confirmed time" holds for a time a phone set. A time confirmed by «نعم» follows Windows on purpose, and when a zone disagreement ends under it the wall may move, with one question. The plan's question 3 (a first installation with a wrong zone gets one question after the zone is fixed) is accepted; onboarding itself never raises it.
     - **The zone warning stays in 1.0.3** (the plan's question 2), with its cost recorded in `RESIDUAL-RISKS`: on those walls the stamp does not move.
599. **Z3: confirmed, as ruling 592 already has it.** Phase 3 is in 1.0.3 (ruling 533), so the button is a gate line and not new scope. What is new is the order: the part of Phase 3 that carries the question and the `useWindowsTime` button may not be cut from 1.0.3 if Phase 3 runs late; anything else in Phase 3 may be, by a ruling.
600. **Z4: as the coordinator proposes.** A ci step on the Windows runner: UTC steady against the monotonic clock across `tzutil /s`, and the new offset seen inside a running Qt process. Builder tier, with a critical-reviewer's read because it is evidence for a time rule. `RESIDUAL-RISKS` names the restart behaviour of the hardware clock as not measured on any Windows, and says the mark is what covers it. The mark is removed only by a ruling after a real Windows 7 and a real Windows 11 PC have both been measured, power pulled included; that measurement holds no release.
601. **Z5: jump detection is 1.0.4, as its own item, planned now.** Reasons: it is not a regression (1.0.0-1.0.2 have it); the case the wall's own advice leads to is closed in 1.0.3 by ruling 590; and a detector that misreads sleep and resume would put a question on every wall each morning, which is worse than the narrow case it cures. In 1.0.3 it is the named line of ruling 594, and the question's two times with the `useWindowsTime` button are its cure by hand.
     - **This replaces the order in ruling 591:** the judge has covered N2(a) and N2(b), so there is no addendum and no second pass by him now. The plan's author (critical-builder, continued) writes the jump-detection plan instead, sleep and resume first, with what the Windows runner can measure of it; a judge reads it; then the director. It is drafted during 1.0.3 so that it is the first build of 1.0.4.
     - Ruling 592's gate line "every row green or named by a ruling" stands; the rows named here are: Windows' clock set under a phone time (by a person or the time service), UTC moved forwards with Windows off, and a wrong time confirmed at the wall.
602. **Z6: the split.**
     - **Lane T (critical-builder):** `core/time` and the file, and the interface the screen needs, committed first as with Phase 1 and 2: which question is up, the two times to show when they differ by 2 minutes or more, and for a plain wall whose disagreement ended the time before the change (d before the change is kept until answered).
     - **The screen: Phase 3's builder** (sonnet/high, as the plan has Phase 3), with the critical-reviewer. Two times when they differ, else one large time and "compare with a phone"; «نعم» never has the default focus, tested. Its sentences pass the glossary lint and come to the director with the changed goldens before merge.
603. **Lane T's question, `lostAtRestart` over a newer app's file: yes, false for a correction of 0, stated by outcome.** `lostAtRestart` is true exactly when the time the wall would show after a restart differs from the time it shows now; a question that returns is not a lost time. Today that is "a correction of 0"; once the tie is in, a tied time with k = 0 under a zone disagreement is not that case, and the builder writes the condition so that it stays true then. Tests: «نعم» and `useWindowsTime` over a newer file do not hold an update; a phone time over a newer file does. The critical-reviewer reads it, since it gates updates. This refines ruling 584 and does not withdraw it.
604. **B1 stands (ruling 588); it is not reverted.**

### 2026-12-20 — One clock for features: the default is turned around

605. **C1: yes, turn the default around, in 1.0.3, with COH-W2.** The finding is the architecture's, not the sites': a feature that asks for "now" must get the time the wall shows without having to remember. This is ruling 593's rule built as a structure instead of as a list of repairs.
     - **Three names, and no fourth.** The host offers features the corrected time under the plain name; the PC's raw clock under an explicit name (`osClock`, the name `arming.h` already uses); and elapsed time from the monotonic clock. The plain name no longer means the raw clock anywhere.
     - **Group A** moves by the rename and each site gets a look, not only a compile: the "not read" entries of the list (the help page, `location_logic.cpp:55`, `wall_controller.cpp:61`, `settings_model.cpp:112`) are read and their use written in the commit. `settings_model.cpp:323` loses its direct read; if a fallback without a time source is still needed it takes the injected clock.
     - **Group B is named site by site, in one table that comes to the director before the build, with this default:** an age, a lockout or a timeout is elapsed time (monotonic) within a run; where it must survive a restart it uses the raw clock and says in a comment what a set clock does to it. A stamp a person or support reads (logs, the diagnostic export, `exportedAt`) stays on the raw clock in this release, so that a log line still matches Windows' event log; if the corrected time is wanted there it is added beside it, not instead of it. Nothing in group B changes clock silently: a site not in the table keeps today's behaviour by being renamed to `osClock`.
     - **The secrets' lockout and the session's age are auth.** Their rows in the table, and any change to them, are read by the critical-reviewer as auth, and a change of their clock is its own commit with a test that a confirmation at the wall neither ends a lockout early nor ends a session.
     - **Size bound:** if the rename with group A is more than Phase 2's own size again, it is split off as its own piece behind Phase 2 and comes back for the order; it does not leave 1.0.3 without a ruling.
606. **C2: confirmed, nothing changes in group C.** The stamps the launcher compares (`armStagedUpdate`, `stagedAtMs`, the run probe, `platform.cpp`, the launcher's own reads) are the raw clock on purpose, since the launcher has no corrected time and cannot be changed online. They take the `osClock` name and are the first entries of the allowed list. Checked on `l103-w`: the decision "is it the quiet window" comes through `quietNow` (`integration.cpp:328`), which reads the time source, so the window and the prayer guard follow the corrected time. That stays so; a test pins it if none does.
607. **The check.** `clock.h:2` promises a ci grep that `hygiene.sh:29` only keeps for `core/`. It is widened with this work: direct OS reads fail anywhere outside `core/common` and the launcher; and `osClock` may be named only in the files of an allowed list kept beside the script, each entry with its reason. Builder tier, after the rename, in the same branch so that the check is green on the commit that introduces it.
608. **C3: yes.** Phase 2's critical-builder and the critical-reviewer, as in ruling 593. No second builder: the same hands are in these files for COH-W2, and the order inside the lane is the interface rename first, then COH-W2 and group A on top of it.

### 2026-12-20 — The cost of ruling 590; the 9111 hint; B2's amendments and order

609. **P1: (a). Ruling 590 stays as built, and its cost is named.** A Windows that is behind and ticks past the build while the app runs, untouched, turns a right wall into Windows' wrong time with the question up. It needs a PC that was before the build by less than the app's running time; it is not silent, and a phone puts it right. `RESIDUAL-RISKS` gets the line, in those words.
     - Not (b): it would show a date 17 years ahead, with a question, after the operator did what the wall told him to.
     - Not (c) in 1.0.3: telling a tick from a set clock is the monotonic comparison, and its sleep and resume behaviour is exactly what the 1.0.4 plan of ruling 601 must settle first. It becomes that plan's first row ("a per-run correction when Windows passes the build: tick or set"), so the test that pins today's cost is rewritten there and not deleted.
610. **P2: the new hint for 9111 is confirmed:** «لم يُثبَّت شيء. التطبيق يعمل كما هو. انتظر التحديث القادم، أو اتصل بالدعم.» It is true for a barred version older or newer than the installed one, uses «الدعم» (G04) and the singular. It passes the glossary lint and its screen's golden is re-approved with the commit; the reviewer checks that no other 9111 text (phone page, guide, card) still says «الإصدار السابق».
611. **P3: the three amendments to B2 are approved as requirements.**
     - The update controller exposes the USB staging's own outcome (code and version) and stages only the version the person confirmed; any other is refused, and the wall says so. A test swaps the stick while the question is open.
     - 9127 never hides 9101 or 9115: the more specific fault wins, tested for each.
     - No file check on the UI thread.
     - Lane U writes them into the plan; the critical-reviewer reads the amended section against these three lines before the build, since it is the update path. It comes back to the director only if the text goes beyond them.
612. **Order in Lane U: B2 first, then plan A.** B2 starts on `l103-u` once UX-D7 is accepted: it stands on UX-D7's files and strings, while plan A waits on ruling 603's commit, which is still with the reviewer. One agent, continued, one piece at a time; plan A is then built on top of B2, not beside it. Tiers as ruled in 571.

---

## Open at the time of writing (2026-12-20, refreshed at ruling 542; the remote `rebuild` and the tag `v1.0.2` at 4a4cff9)

Ids carry their family (ruling 538): `UX-` is a row of `phase8/UX-AUDIT-TABLE.md`, `COH-` a coherence finding. The rulings above keep the ids as they were written.

Rulings 543-612 supersede this list for the 1.0.3 lanes (R9 ruled in 567, the start-gate plan in 574, the zone plan in 597, one clock in 605).

Released: **1.0.2**, published 2026-12-19 (22:16 UTC) from `4a4cff9`. Ci run 50505131447 green on attempt 1, acceptance of record 0/0/0, soak B clean, the published-release check accepted, both rehearsal walls passed (1.0.0 to 1.0.2 by the full package, 1.0.1 to 1.0.2 by the delta package); the gate (ruling 396) is closed (ruling 527). The evidence is in `phase7/FINAL-TABLE.md`, with the reconciliation of ruling 541 for 1.0.2 as shipped. The default branch of the repository is `rebuild`.

In 1.0.2: the launcher lane (a data folder that is not drive-absolute is refused with exit 2, and so is a forwarded app `--data-dir`), the USB question lane (it answers «لا» by itself after 5 minutes, the Enter guard, "after the prayer" inside a prayer window, the wait log), the phone close handshake (plan 2), plan 3 (the city list off the UI thread, with the phone's busy retry), the wall lane (UX-B11 five cells at every width, UX-D2 reading time, UX-D3 the toast says who to call), the M-G5 Phase 0 time strings, COH-M2, COH-N2 and COH-D1, the CI and gate lanes, the `update_goldens` CI mode, and the approved glossary with its report-only lint. **Not in it, although planned:** the phone batch UX-C1, UX-C3, UX-C4, UX-C8, UX-C11, UX-C12, UX-C20 (ruling 537; all in 1.0.3, ruling 539), the flood test's failing bound on tries (ruling 376), and the time-persistence hole's line in `RESIDUAL-RISKS` (ruling 380); the last two were found by the reconciliation and come back to the director.

Open:

- **Awaiting merge, in the order of ruling 531:** commit 1 of ruling 530 (`LEGACY_MARKER_TAG` removed; 4d8459a, accepted in ruling 542; at the time of writing it was on the local `rebuild` and not yet pushed) and the docs commits (rulings 527-541); then the Electron removal (accepted for merge when full ci on its last SHA is green, ruling 529; the tip is `electron-removal`); then `r103` (the link cycle `mithnah_update` <-> `mithnah_core`, brought up by merging `rebuild` into it; one conflict, in `ci.yml`).
- **1.0.3 "recovery" (rulings 423, 532-541):** Lane T (M-G5 Phase 1, then COH-W2, COH-R3, COH-W1, COH-R4, UX-D26) and Lane P have started, on `l103-t` and `l103-p`, branched from `rebuild`. Lane P's order is ruling 540: COH-X1, COH-X2 and UX-C11 with the first shared protocol vectors; then the missed batch (UX-C1, UX-C20, UX-C8, UX-C12 in the page; UX-C3 and UX-C4 in `remote/server` and the pairing code, critical-reviewer); UX-C2; M-G5 Phase 4 with UX-C16; then UX-C7, UX-C9, UX-C10, UX-C15, UX-C21. UX-C1 and UX-C3 are Majors and hold the release (ruling 539); the other five ride if green. Lane U starts when `r103` is merged. Plans to the director before any build: R9 of the M-G5 plan (ruling 379), UX-D7 with UX-D8, UX-D10, UX-D9, and the start-gate measurement (ruling 534). The settings toasts without the contact line are inside UX-D1 (ruling 535).
- **The gate for 1.0.3** has ruling 396's shape plus the reconciliation step of ruling 541 (`docs/RELEASE.md`, step 2a), and names 1.0.3 as the first release advised for a mosque (ruling 536).
- **The goldens:** there is no golden for the UX-D3 toast in 1.0.2; the toast golden stays open for 1.0.3.
- **Not shown on the real feed:** a download cut in the middle, and "install now" (rulings 262, 263, 528); they stay in `RESIDUAL-RISKS`. Online update on Windows 7 is not proven.
- **Coherence round 3 (rulings 429, 444):** runs after the fixes land, over the changed areas and those where a Major was found; it also takes the question of whether `spike-arabic.yml` and `spike-footprint.yml` still run (ruling 529); not started.
- **The root planning scratch** (ruling 529): one line to the owner, recommendation yes, with the second line of ruling 542 (the machine paths in `agent_a-d.bat` and `AGENT_PROMPTS.md` are already public on `main` and under the tag; rewriting either is his alone to decide and is not recommended). Nothing waits on it.
- **1.0.4 "reading" (ruling 424):** the shipped strings in the glossary's words (the lint becomes failing here, with the rule of ruling 525), COH-C4 (one label table), the content-data rewording (ruling 497), `wall_strings.cpp:44` and OPS:251 («منطقة المسجد», ruling 524), the goldens redone once; M-G2 on `g2-layout`.
- **1.0.5 "coherence" (ruling 425):** the city table, COH-R2, COH-S6, COH-S2, the one source for the card (ruling 488) and the rest.
- With the owner: the real-PC check and watching elderly operators (rulings 346, 360); the six pictures (ruling 385).
