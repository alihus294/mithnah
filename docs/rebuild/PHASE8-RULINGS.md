# Rulings 316–891 (after 1.0.0's first release run; phase 8)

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

### 2026-12-20 — Ruling 609 reopened: when a per-run correction ends

613. **Z7: yes, in 1.0.3. Ruling 609's choice of (a) is withdrawn on the new facts, and ruling 590's condition is replaced.** A per-run correction ends when Windows' clock moves by 2 minutes or more against the monotonic clock between two readings, not when Windows reads after the build.
     - **Why now and not at 609:** I refused (c) to spare a rare, visible error. The reviewer has shown two silent ones on the same path, both reached by doing what the Unset wall says (the hour set with the year still wrong; a year set that is still before the build), and ruling 601 called that path closed. It was not. A silent wrong time after following the wall's advice is what ruling 592 holds the release for.
     - **Why the sleep objection of ruling 601 does not carry here:** a per-run correction is by its definition lost at every restart. If a resume is misread as a set clock, the wall does what it would do after a restart: Unset or Doubt, never a silent error. That is the same class of loss the operator already has, on the same kind of PC, and the app blocks idle sleep.
     - **Requirements, as tests in the real suite:** Windows ticks past the build untouched: the wall stays right and Trusted, and the next start asks (ruling 588). The hour set, year still before the build: Unset. A year set, still before the build: Unset. The full repair: Doubt at Windows' time, as ruling 590 had it. A move under 2 minutes, either way: nothing. A move of 2 minutes or more backwards: ends it too. The first reading of a run has no pair and ends nothing. Without a per-run correction in force the comparison changes nothing, tested.
     - **Build:** Lane T's critical-builder builds it from these lines; the reviewer's scratch copy is a reference, not the patch. Because the design is the reviewer's own, the builder is the independent read: it says in its report where it disagrees, and a disagreement comes to the director. The same reviewer then reads the delta.
     - **Not measured, and said so in `RESIDUAL-RISKS`:** sleep and resume on a real Windows. The line replaces the one ruling 609 ordered: "on a PC whose clock battery is dead, a time set from a phone may be dropped when the PC wakes from sleep; the wall then asks for the time again."
     - **Ruling 601 otherwise stands:** general jump detection, for every wall, is 1.0.4. Its plan now starts from this piece: what the comparison did on per-run walls, and the sleep and resume measurement that decides whether it may be widened. Ruling 601's sentence that ruling 590 closes the advice case is corrected by this ruling.
614. **Z8: write the drop at once.** It is the rule of ruling 597 applied to one more change: whatever alters the correction in force is on disk before the call returns, so that an older app after a rollback never adds a dropped correction to a repaired clock. The write happens once, on the event, not on each read; Lane T confirms that in its report, and if it costs anything on the read path that comes back. A failed write keeps the drop in memory and is tried again at the next flush; that remainder (a failed write, then a failed trial within the hour) is the one sentence added to ruling 550's accepted line.
615. **The merge order: no objection.** `1a62c65` and the glossary commit go to `rebuild` as Phase 1 with Lane P's step 1 when ci is green; rulings 590 as amended here, 603 and the zone work follow as the next batch. `rebuild` is not a release; the gate lines of rulings 592 and 597 hold the tag, not the merge.
616. **Noted for the record:** the zone hole is proven in 1.0.0, 1.0.1 and 1.0.2 by the diagnostic on the `v1.0.2` tag (run 50557529939). No release note is reissued for it: there are no walls in use, and the `RESIDUAL-RISKS` row and the guide's sentence of ruling 563 carry it until 1.0.3.

### 2026-12-20 — B2: three points beyond ruling 611

617. **B2-1: yes, an update prepared earlier survives the refusal of a swapped stick.** It passed the full check when it was staged, and a stick must not be a way to throw a good update away; it is how every other refusal already behaves. The confirmed version is compared inside `stagePackage`, before anything is published, so `core/update/staging.{h,cpp}` join B2's files. Tests: the swapped stick is refused and the earlier staged update is still there, byte for byte, and still arms in the quiet window; with nothing staged before, nothing is staged after. The critical-reviewer's verdict covers `staging.cpp` as update code.
618. **B2-2: code 9117 and its words are confirmed:** «تغيّر ملف التحديث على الفلاش» / «لم يُثبَّت شيء. أخرج الفلاش ثم ركّبه من جديد.» It is not counted as a bad download: the file was not bad, it was another one. Lane U checks that 9117 is free in every table that lists codes (app, phone page, guide), and the strings pass the glossary lint.
619. **B2-3: confirmed.** "9127 never hides 9101 or 9115" is a rule for the wall's message, the thing the person at the stick reads. The settings page goes on showing 9127 where it describes that version's history, and its tests stay. Ruling 611's second line is read so.
620. **The five guard tests first, in their own commit, green on today's code: right, and it is the order for the rest of Lane U's work on `update_controller`.** UX-D7's goldens come to the director before `l103-u` merges.

### 2026-12-20 — Phase 2's table for group B, the staged-at stamp, and what an Unset wall may still do

621. **The group B table is APPROVED as written (B1-B16), read in full.** Monotonic for B6, B7, B8 and B10; `osClock` for the rest. **B2 and B3 stay on `osClock`, against ruling 605's default:** nothing wrong is granted today, and an edit to auth code needs a reason this one does not have. The three tests that pin "set back" for B7 and B8 change with their rows; `jobKeptForEverIsTakenOver` stays.
     - **The lockout never gets the corrected time, and the code says why in a comment at the site:** the time-confirm panel opens without the PIN, so a phone time 15 minutes ahead would end a lockout. The allowed list of ruling 607 carries the same reason.
     - **Ruling 605's "session" is corrected:** `core/session` is the slideshow's resume record, not auth; the auth sessions use no wall clock. The three tests (a confirmation does not end a lockout; the resume record survives one; settings stay unlocked and a phone stays connected through one) satisfy ruling 605 and are built even though no clock changes.
     - **B15 is the dangerous row:** two clocks of one C++ type, and a time source fed its own output compiles. The host change and those sites are one commit, and a test fails if the time source's input is not the PC's clock (a correction applied twice is enough to show it).
622. **B16, «آخر اتصال»: (c),** the stored stamp shown shifted by the present difference of the two clocks, in the mosque's zone; `secrets.json` is not touched. It is wrong only if Windows was set since that visit, which is the named risk of ruling 594, not a new one. Under Unset the line shows no time.
623. **The narrow rename: yes.** Host, options, members and the stores' parameters; not inside `core/time` or the testhost. `WallClock` moves to `app/shell` and `AppRuntime` owns it, as the report says. The unused `now` of the help page is dropped. The phone's place card (`phone_remote.cpp:220`) is covered with COH-W2, since it is the same card.
624. **Under Unset:**
     - **The automatic occasion is Normal; the operator's own choice is kept.** A wrong date must not dress the wall for mourning or a feast. Tested, with a golden only if the builder finds the Unset wall differs by theme.
     - **The phone gets `status: unavailable` instead of prayer times,** so the page and the wall say the same. The server side is Phase 2's; the page's words are a work order to Lane P, with the shared vector, read by the critical-reviewer as protocol (ruling 533).
     - **NoData wins over ClockUnset.** The health guard fails only on NoData, and an Unset wall must not make a broken install report healthy. This is the other half of the 1.0.3 gate line "an Unset wall is healthy": both halves are tests.
     - The mapping goes through `trustOf()` (ruling 549), so an unknown bit is Doubt, not the plan's own table.
625. **The zone warning's sentence is approved:** «المنطقة الزمنية في ويندوز تختلف عن منطقة المسجد — راجعها من F3 ثم «الوقت»», with the tab's name taken from `timeTabName()` as the date warning does. «منطقة المسجد» stands as the second mention inside one sentence (ruling 524). It replaces the sentence ruling 524 set for `wall_strings.cpp:44` and brings that line from 1.0.4 into 1.0.3; it no longer says the prayer times may be wrong, which is right, because under a phone time (ruling 597) they are not. The guide's matching line (OPS:251) changes with it. It comes with the zone-only golden at the three sizes. The settings tab's «تاريخ الجهاز قديم أو غير صحيح» for a lost correction is Phase 3's half of UX-D26 and is on its list.
626. **`stagedAtMs`: ruling 606 is corrected, and the stamp changes clock.** The launcher does not read it; the app subtracts a raw stamp from the corrected time, so the 48 hour grace is off by the correction. With Windows in 2010 and a phone time it is over at once, and an update may then arm outside 02:00-03:30. Arming's own stamp stays raw.
     - **Requirements:** the stamp is written with the same time it is later compared with. A stamp that cannot be true (after the present time, or before this app's own build) counts as unknown, and so does a stamp taken while the time was not Trusted; unknown means only the night window applies, never the grace. An old ledger's raw stamp falls under the same rule with no migration.
     - **Tests:** Windows in 2010 with a phone time, staged, not in the window: waits. Staged 49 hours ago by the corrected time: arms by grace. A stamp in the future, one before the build, and one from an untrusted time: night window only. And the pin ruling 606 thought existed: the quiet window and the prayer guard decided on a corrected time, in the app's integration test. Phase 2's builder adds that last one, since it is his finding.
     - **Owner:** Lane U, its own small commit on `l103-u` after the guard tests and before B2's changes; critical-reviewer. Lane U also reports one thing it is not asked to change: what `quietNow` gives while the wall is Unset or in Doubt, and whether an update can arm then. That answer comes to the director with plan A, whose hold it sits beside.
627. **The check (ruling 607) covers `systemClock()` as well as `osClock`;** the crash handler (`platform.cpp:39`) is the one listed direct read outside `core/common` and the launcher, with its reason (it may not call Qt). `run_probe.cpp` uses `systemClock()` and is on the list.
628. **Goldens:** the nine new and three changed come to the director with the build, as ruling 533 has it. An Unset place card gets one golden, at 720p only.

### 2026-12-20 — Numbers in typed text; name and number in the contact; one instruction per message

629. **Point 1: yes, the announcement banner and its settings row are fixed in 1.0.3, and the names take the same helper.** A number the congregation reads from the wall and dials is the same defect as ruling 581's, with more readers.
     - **The rule is for telephone numbers, not for every run of digits.** In right-to-left text a list typed «الأيام 10 20 30» is drawn so that an Arabic reader reads 10, 20, 30: that is correct today and must stay. So the helper keeps the typed order only for what is a telephone number: groups of digits joined by single spaces or hyphens, an optional leading +, in either script. The builder proposes the exact bound (my starting point: two groups or more and seven digits or more in all) and it is fixed by tests, not by my number.
     - **Tests, as drawn text (golden or bidi-level, both for the wall and the phone page):** «للتواصل 055 123 4567», the same with +966, with hyphens, and in Arabic-Indic digits: the number reads as typed and the words keep their order. «الأيام 10 20 30», «من 5 - 6», a date and a time: unchanged from today. A text without such a number: byte-identical output, so no existing golden moves.
     - Digits keep the script they were typed in. No outer left-to-right isolate.
     - Builder tier on `l103-c`; the phone page wherever it shows the announcement is a work order to Lane P with a shared vector, so that both sides are held to one list of cases.
630. **Point 2: the alternative, now, on wall and phone together.** The support contact is drawn as a right-to-left paragraph with the number kept whole by the helper of ruling 629: the name first, then the number. One rule for typed text and for the contact is the form to have, and changing it before the review costs less than after it. The contact's tests: a number alone; an Arabic name with a number; a Latin name with a number; a number, then a name. The golden ruling 581 required is redrawn once, with this.
631. **Point 3: one instruction in a message, and the one that stays is the specific line.** The catalogue hint for a wrong PIN loses its clause about whom to contact; the line added after it says it, by case: the support line when a contact is written, «اتصل بمن ثبّت الجهاز.» when none is. The hint (`core/errors/messages_ar.cpp:155`) becomes «تأكّد من الرقم السري وحاول مرة أخرى.» The old quieter sentence goes. Reasons: the hint's «من ثبّت التطبيق» is a wording G04 retires, and with a contact written the hint would point at the installer while the next line points at the support.
     - The builder lists every catalogue hint that names whom to contact. If the list is short (about five), all are treated so in this commit; if longer, only the PIN one is, the rest go to 1.0.4 with the other shipped strings (ruling 461), and until then the added line is dropped where the hint already says it, as the coordinator proposes.
     - «الجهاز» in the wall's message and «جهاز الشاشة» on the phone page, each in its place: right as it is (rulings 559, 585, 595).
632. **Review:** `l103-c` goes to the reviewer once, after rulings 629-631 are in it and it has compiled in ci; the wall goldens that move come to the director with the list of which texts caused it.

### 2026-12-20 — No zone tracking under a per-run time

633. **Yes, subject to the reviewer's answer: while a per-run time is in force, the zone offset is not tracked and no mark is written.** This widens line 7 of the design in ruling 597 from "while Windows is before the build" to "while Windows is before the build or a per-run time is in force"; ruling 613 made the second case possible. A time that ends with the run leaves nothing that outlives it: the next start drops k, d and the mark and asks (ruling 588).
     - **The reviewer answers two things, with a test for each:** whether any sequence under a per-run time then shows a wrong time without a question (a change of Windows' zone, a change of the mosque's zone, and the summer-time switch, each while running); and what ruling 613's comparison sees when Windows' zone changes under a per-run time: if it compares UTC, nothing; if it compares the wall fields, a zone fix would end the per-run time. The second is allowed only as Unset or Doubt and is then written in `RESIDUAL-RISKS`; a silent wrong time in either answer brings the condition back to the director.
     - Built as one isolated condition, as the builder proposes.

### 2026-12-20 — UX-D10, the way back from a forgotten PIN: verdict of record

634. **The UX-D10 plan: APPROVED WITH CHANGES. Option (a), as recommended.** Read in full, sections 1-8. The refusals of (b), (c) and (d) are right and for the right reasons: (b) is a lockout on a clock (ruling 621) with new stored state that a rollback cannot read, (c) breaks "never over the network", (d) signs something the Windows account can delete anyway. The plan's best property stays a requirement: nothing changes in `core/security`, in `remote/` or in any stored file.
     - **Its questions.** 1: the name is shown on the screen; it is public already, and the person locked out is the one who needs it. The cost is written in `RESIDUAL-RISKS` as the plan states it (the screen tells a visitor the recipe; he still needs a stick, a second PC and an answer at the PC). 2: the folder, the bare name and `.txt.txt` are accepted; three names, root only, existence only; `PHASE7-ORDERS:9` is amended by this ruling from "a file" to that. 3: one optional sentence in `OWNER-HANDOVER`, the owner's choice at each mosque; nothing built. 4: the button is on the quit dialog too. 5: core stays as ruling 132 has it, with change (b) below.
635. **The changes.**
     - **(a) F1 is split out and comes first.** The question's two bodies (the one for an unusable store no longer promises the phones), the two guide lines, and a `RESIDUAL-RISKS` line for 1.0.0-1.0.2 ("with an unreadable security file, «نعم» removes every pairing although the screen says the phones stay"). The docs part goes into `docs-103` now. The strings and the choice of body are one small commit, placed by the single writer of `integration.cpp` at the first free slot, not at the end of the chain. **F1 is a gate line for 1.0.3; the card is not** (ruling 636).
     - **(b) «نعم» does what the body on the screen said, or nothing.** If the store's state at the answer is worse than the body shown (shown usable, now unreadable), nothing is removed and the question is put again with the other body. And before a "not usable" body is shown, the store is read again at that moment; where the app can already tell "busy" from "unreadable" without a change in `core/security`, it waits quietly for a busy one, within a bound the builder names. If telling them apart needs `core/security`, it is not done in 1.0.3 and the body's warning is what there is. Tests for both orders.
     - **(c) The look at the stick while the card is open is not on the UI thread,** as ruling 611 has it for B2, and it is the name check only.
     - **(d) The card does not stay on the wall.** It closes by the same idle rule as the prompt it was opened from, tested; a recipe left showing overnight is the visitor's gain the plan itself names.
     - **(e) The pad keeps the default focus on every prompt,** and Enter with digits typed submits the PIN, never opens the card. Tested with the keyboard on all four prompts.
     - **(f) Words.** The sentences are approved as written, subject to the glossary lint. «ملف الأمان» gets its glossary row, and the guide's «مخزن الرمز السري» changes to it in the same docs commit (G18 retires «الرمز السري» for the PIN). The no-contact line is ruling 631's.
     - **(g) The widened gate card (1000 to 1200 units)** changes four goldens that other branches may also touch; they are regenerated once, on top of `l103-c` and Phase 3, and come to the director with the new ones.
636. **Tier, order, release.**
     - **Critical-builder and critical-reviewer:** it is the way round a PIN. One builder, continued.
     - **The guard tests start now,** in their own commit, green on today's code (ruling 620's order).
     - **Order as the plan's section 7:** after `l103-c`, Phase 3 and Lane U's B2; one writer for `integration.cpp`.
     - **Release:** all of it is aimed at 1.0.3. But the card is last in a chain of three branches, and it does not hold the tag: if every 1.0.3 gate line is green and the card is not yet accepted by its reviewer, it moves to 1.0.4 as built, by a ruling, with F1 already in. Nothing else in 1.0.3 waits for it.

### 2026-12-20 — Phase 3's gate part: the question's sentences

637. **Sentences 1-5 are approved, with two amendments.**
     - **1, the third button:** «كلاهما خاطئ», without «لا،». The question is «أيّ الوقتين صحيح؟», which is not answered by yes or no. The rest of 1 as written, and the tab opens on that third button: right, it is the one answer that confirms nothing.
     - **4, the last clause:** «فصحّح الوقت في ويندوز» in place of «فصحّح ساعة ويندوز». «ساعة» reads as "the hour" as easily as "the clock", and the fix steps on the same tab already say «صحّح التاريخ والوقت». The rest of 4 as written; the two times in it are drawn so that neither is reordered inside the Arabic sentence, shown by its golden.
     - 2, 3 and 5 as written.
638. **The three deviations are accepted.** The Windows button follows the two times shown, not `correctionMs != 0`; a zone warning alone and "before the build" offer no «نعم»; the label is «وقت ويندوز صحيح» (G16). One condition to show by a test: while Windows is before the build, «وقت ويندوز صحيح» is not offered, since `useWindowsTime` refuses there with 2004 and a button that always fails is worse than none.
639. **The builder's question: keep it.** Ruling 602's sentence is read as "in every state that asks or warns, «نعم» never has the default focus". A Trusted tab with nothing in question may open on its single «نعم، صحيحان»: Enter there confirms what is already trusted and changes no time. The existing test stays, and one line in it or beside it says that the state is Trusted with no question, so the exception cannot widen unnoticed.
640. **Goldens** for the two-times question, the one-time question, the Doubt line and the after-zone-fix text come to the director after ci, at the three sizes, with the lint result for the new strings.

### 2026-12-20 — Updates and the weekly restart when the time is not trusted

641. **Point 1: yes, a gate line for 1.0.3: while the wall is Unset, no update and no weekly restart starts by itself.** An Unset wall has no time to decide "night" or "near a prayer" by, so an automatic restart there is a restart at an unknown moment, possibly during the adhan. Plan A carries it (its hold is for this state), in Lane U, with the critical-reviewer.
     - **A person's own act goes ahead under Unset:** "install now" on the phone and «نعم» to a stick. Somebody is standing there and has chosen the moment; the falsely computed prayer windows are not a reason to refuse him.
     - **In Doubt, and with only the zone warning: as today,** the night window and the prayer guard on the time shown. The time is probably right, a wall nobody answers must not stop updating for ever, and the update may be what cures it. The cost is written in `RESIDUAL-RISKS`: if the time in Doubt is in fact wrong, an update or the weekly restart can fall at a prayer.
     - **Tests:** Unset in the false window, staged: does not arm; the weekly restart does not fire; "install now" and the stick's «نعم» go ahead. The same wall after a time is confirmed: arms in the next window. Doubt in the window: arms.
     - The reviewer's confirmation for 1.0.0-1.0.2 becomes a `RESIDUAL-RISKS` line for those versions in `docs-103`.
642. **Point 2: yes, no grace in Doubt, in the same commit's delta.** The 48 hours are counted only while the time is Trusted at both ends: the stamp (ruling 626) and the present. In Doubt the night window alone applies. Test: a stamp taken while Trusted, the correction then lost with Windows ahead: no arming by grace.
643. **Point 3: confirmed.** Ruling 626 replaces what plan A had for an unknown stamp: it is not set to "now" at the first good tick; unknown means the night window only. One rule for the stamp, in one place.

### 2026-12-20 — UX-D9, writing text with no Arabic keyboard: verdict of record

644. **The UX-D9 plan: APPROVED WITH CHANGES, in two parts.** Read in full, sections 1-7. Its comparison is sound and its two findings stand: ruling 144's condition is false (the phone sets the announcement only, so no screen, card or guide line may send a person to the phone for the mosque's name or the support contact), and `validate` is never connected, so a refused text closes the dialog and what was typed is lost. `osk.exe` is dropped, for the plan's reasons.
645. **Part one, in 1.0.3, after Phase 3 merges: the plan's items 2, 3 and 4.** The line shown when Latin letters are typed; the announcement's hint by the phone's real state; and the dialog's four repairs (a refused text keeps the dialog and the text; the limit is said; an empty mosque name is refused; a text changed meanwhile needs a second «حفظ»). Tests T1-T6 and T10, red first.
     - **Words until part two exists,** as the coordinator gives them: «للتبديل إلى العربية اضغط زر البديل (Alt) مع زر التحويل (Shift).» and «الحروف الظاهرة إنجليزية. اضغط زر البديل (Alt) مع زر التحويل (Shift).» Nothing names «لوحة الحروف» before it can be pressed; that holds for the card and the guide as well.
     - **One amendment: the limit sentence is shown at the limit, not from 90%.** «وصلت إلى الحد الأقصى للنص» is false at nine tenths. If a warning before the limit is wanted it needs its own sentence, and I do not ask for one.
     - The other sentences of section 4 are approved as written, subject to the glossary lint. The Latin-letters line never blocks: a Latin name is legal.
     - Its questions: Q1 no (the name and the support contact from the phone lift a protocol verdict, and a phone-set support number changes whom the wall tells people to call; later, with a confirmation at the wall). Q5 yes, a work order to Lane P after `l103-p` merges. Q6 yes. Q8 is settled: singular.
     - Builder (sonnet/high) and reviewer (sonnet/high).
646. **Part two, the Arabic keys drawn by the app: approved as a design direction, built only after a layout on paper, and it does not hold the 1.0.3 tag.**
     - **First, before any code:** the computed layout at 1280x720 in x-large (five key rows, title, hint, field, the limit line, keys of at least 48 px) comes to the director. If it does not fit, the design changes on paper.
     - **Then built, aimed at 1.0.3,** but it never takes a builder or a reviewer from a piece that is a 1.0.3 gate line (ruling 533's limit of three builders stands), and if it is not accepted when every gate line is green it is 1.0.4's, as built. `RESIDUAL-RISKS` gets the line now, for 1.0.0-1.0.2 and until the keys ship: a mosque with no keyboard, or none with Arabic letters and no Arabic layout in Windows, cannot write its name on the wall; the first installation in Al-Ahsa needs no typing.
     - Its questions: Q3 onboarding and the dua editor in 1.0.4 or later. Q4 the digit keys give ASCII digits. Q9 keyboard order. Q7 sixteen goldens: the four states at the three sizes in normal text, and x-large at 720p; the fit test (T9) covers the nine combinations.
     - Builder (sonnet/high) and reviewer (sonnet/high); the goldens come to the director.

### 2026-12-20 — Start-gate phase A returned: two old holes

647. **B1 (a missing warm reading fails): right, and no ruling is changed by it.** A crash is not a measurement.
648. **B2: yes. This amends ruling 575's first point on which legs count.** A cold app leg whose purge is not proven and whose median is over the limit is not set aside: it gives FAIL on a quiet runner and `over_limit_noisy` on a noisy one. An unproven purge can only make a start look faster, so "over the limit" needs no proof, which is the script's own principle for the splash gate. Both legs unproven and within the limit stays `cold_not_achieved`. Its own commit, as built; replayed against the recorded measurements of the plan (the 31 of ruling 574) with the result in the commit, so that the claim "no cost" is shown and not only read from 14 logs.
649. **The two landing conditions: accepted, and the first is a rule.** The script and the workflow patch land in one merge. The re-run experiment of ruling 579 is done on a throwaway branch before the release step is trusted; until then START GATES is applied by hand, as ruling 580 has it.
650. **The check of 1.0.0-1.0.2's tagged measurements against both holes comes to the director with its result,** whichever way it falls. If a tagged release passed only through a hole, that is a line in `FINAL-TABLE` and in `RESIDUAL-RISKS`, not a re-release: the measurement was of a runner, and no wall is in use.

### 2026-12-20 — Ruling 631's fallback withdrawn; the telephone bound; two readings for Lane U

651. **Point 1: the dropping rule of ruling 631 is withdrawn, whole. It was my ruling and it was wrong:** I ruled on "hints that name whom to contact" without knowing that the dropped line is the one that carries the number. As built it hides the support number on exactly the errors that say to call the support, which is worse than 1.0.2.
     - **The rule now:** the contact line is always shown after a hint. A contact is written: the line with the number, whatever the hint says; a repeated word is the price of the number. None is written: «اتصل بمن ثبّت الجهاز.», always.
     - The PIN hint's rewrite of ruling 631 stays, and the catalogue test that no hint names the installer stays.
     - The 45 hints that name the support are reworded in 1.0.4 with the other shipped strings (ruling 461), so that hint and line read as one instruction.
     - A test per case on a hint that names the support: with a contact the number is on the screen; without one the installer line is.
652. **Point 2: yes, that message keeps its two lines (ruling 559).** It is the only place that tells the operator where a contact is written, so there the second line is information, not repetition.
653. **Point 3: the bound is accepted as built:** two or more digit groups joined by one space or hyphen, optional +, 7 to 15 digits in all; not a list of one- and two-digit groups, not a date, not years, not joined to a time; everything else byte-identical. The case that cannot be told apart (thousands written with spaces, «12 345 678») is kept as a telephone number, knowingly: the other choice reverses real numbers, which is the defect this fixes. It is a named row in the shared file with its expected result, so that nobody "fixes" it later by accident.
654. **Point 4a: the builder's reading is right, and ruling 567 A1 stands.** In ruling 641, "after a time is confirmed" means the wall has left Unset by a time that a restart will not lose: Windows' own clock put right. A phone's time for this run only still holds automatic exits, because the restart would throw it away and return the wall to Unset. The test as written.
655. **Point 4b: yes, change it. This amends ruling 642:** the grace is withheld in Doubt and Unset, at the stamp or at the present; a wall with only the zone warning keeps it. Both ends are read by the same clock in the same form, so the elapsed time is right, and ruling 641 already treats the zone warning "as today". A wall switched off every night must still be able to update. Test: only the zone warning, staged 49 hours ago: arms by grace.
656. **Point 5, noted for the record:** the tagged runs of 1.0.0, 1.0.1 and 1.0.2 went through neither hole of rulings 647-648; `FINAL-TABLE` gets that one line.

### 2026-12-20 — The mark and a confirmation in the same run

657. **The mark survives a confirmation made in the run in which Windows' offset changed; only an answer given at a later start ends it.** The mark is there for one thing, which nobody has measured (ruling 600): what the hardware clock does across the restart after a zone change. A confirmation before that restart says nothing about it, whether it is «نعم» or a new phone time. This is what ruling 598's wording already says, "at the first start after Windows' offset changed under a phone time", and the judge's model is corrected in this one point.
     - **Requirements, as tests:** offset changes under a tied time, the operator confirms in the same run (by «نعم», and by a phone time), restart: asked once, with both times when they differ by 2 minutes or more. Answered at that start: the following start asks nothing. A second offset change after the answer: marked again. A per-run time: no mark at all (ruling 633).
     - **The cost is one more question, once, for somebody who has just fixed a zone,** and it ends by ruling 600's path when a real Windows 7 and a real Windows 11 have been measured. `RESIDUAL-RISKS` words the line so.
     - **Ruled now so that the builder goes on.** The reviewer still gives the concrete silent sequence and the exact cost; if he finds that the surviving mark asks more than once, or asks on a wall that had no offset change, that comes back.
658. **Two zones that switch summer time an hour apart:** the reviewer's count of how often and where comes with his report. Until then it is what ruling 598 allows, one question when a disagreement ends; if it turns out to be twice a year on a real pair of zones, it comes to the director as its own point.

### 2026-12-20 — A stamp renewed at every start; B2's text

659. **Point 1: yes, in 1.0.3, a gate line, Lane U, its own commit before B2.** A wall with internet that is switched off every night stages the same package again at each start and sets the stamp to now, so it never reaches 48 hours and never sees the night window: it never updates by itself. 1.0.3 is the version that must carry 1.0.4 to such walls, so this is not optional.
     - **The requirement (the gate line):** staging a version that is already staged does not move a valid stamp, and a stamp is never replaced by a worse one (a good stamp is not overwritten in Doubt or Unset). The ledger's counts for that version are not reset by it either.
     - **Not staging again at all** what is already staged and verified is allowed in the same commit only if the builder shows that nothing that checks the package before it is installed is skipped by it (the verification at staging and the launcher's own check both still run on what lies on the disk), and that a damaged `staging\` is still noticed and staged afresh. If that cannot be shown in a few lines it is 1.0.4, and the stamp rule alone is what ships. The builder says which, with reasons; the critical-reviewer's verdict covers it. The operator's "check again" keeps today's behaviour.
     - **Tests:** staged, 49 hours ago, two restarts with the feed answering, 14:30, no prayer near: arms by grace. The same with the second restart in Doubt: the stamp is the first one still. A different version offered: the stamp is new.
     - **For walls on 1.0.0-1.0.2:** a `RESIDUAL-RISKS` line and one sentence in the release notes of 1.0.3 and in the guide: such a wall takes 1.0.3 by a stick, by the settings button, or by one night left switched on.
660. **Point 2: noted; the line goes into `docs-103` as the coordinator words it,** with the second fault (a raw stamp against the corrected time) beside it, both for 1.0.0-1.0.2.
661. **Point 3, B2's amended text: APPROVED, verdict of record,** read at `plan-d7-d8.md` 67-97, 145-149 and 180-190 against rulings 611 and 617-620. The check sits where it must, inside `stagePackage` after the signature has been verified and before anything is published; the signature check neither moves nor weakens; a mismatch changes no ledger field and is not an operator request; "busy" is an answer and never a toast. Tests 13a-13k cover the four requirements.
     - **With the reviewer's corrected sentence:** "AfterPrayer wins whenever the prayer window or the tracker holds; CloseSettings only when the settings are the only holder", with its test row.
     - **And his five notes,** each one line in the plan: the slideshow or a missing launcher as holder; a swapped file that is older or unsigned keeps its own code; "the phase before" includes its error code; integration sets its state before the call; 9117 in the fit test and the guide.
     - Lane U builds B2 after the commit of ruling 659. A deviation from this text comes back before it is built.

### 2026-12-20 — UX-D9: the computed layout

662. **Part two's layout: approved as the design, with the report's three changes.** Read in full. As drawn it does not fit; with the hint hidden while the keys are open, a message slot of two lines, and «حفظ» and «إلغاء» as keys of the bottom row, it fits at the three sizes in x-large under both font models, with the key height taking the remainder (54-63 px at 1280x720 against the floor of 48).
     - **The margin is thin and rests on arithmetic nobody has run,** so the first commit of part two is the fit test alone, in ci on the Windows runner with the real font: it prints the line pitch Qt gives (which of the two models it is) and asserts, at the nine combinations, that the card is inside the window and every key is at least 48 px. The widget is built once that test exists and is red for the right reason.
     - **The order of giving way, if the floor is ever missed,** is the report's: the message slot to one line, then the dialog's title to the smaller size while the keys are open. Never the keys below 48 px, never «حفظ» or «إلغاء» out of the window.
     - **One sentence for "changed meanwhile", the shortened one, in both parts:** «تغيّر هذا النص من جوال أثناء كتابتك. اضغط «حفظ» مرة ثانية لتستبدله، أو «إلغاء».» It replaces the longer one approved in ruling 645.
     - Still not holding the tag (ruling 646).
663. **The finding for part one: yes, it is part of part one, and it is a requirement of 1.0.3.** With ruling 645's hints the dialog without keys can be taller than the window at 1280x720 in x-large, and then «حفظ» and «إلغاء» cannot be reached by the mouse. Part one must not ship a dialog that part one itself made too tall.
     - **The rule:** the dialog measures itself. The buttons and the field are never cut. A message is what the person must act on, so when a message and the hint do not both fit, the message stays and hint lines go, last line first; with no message the hint is shown whole if it fits and shortened the same way if not.
     - **The test:** the card inside the window, both buttons inside it, at the nine combinations, with the longest hint and the longest message; it runs in ci with the real font, so the report's unmeasured line counts are settled by it and not by the estimate.
     - Same builder and reviewer as part one.

### 2026-12-20 — UX-D10's three points; the mark for an offset change before a phone time

664. **D10, point 1: confirmed.** «نسيت الرقم السري؟» can be selected by key only while the pad is empty; a typed digit takes the selection away, so Enter with digits always submits the PIN. This is ruling 635(e) built, and stricter than the plan. The mouse opens the card at any time.
665. **D10, point 2: left in D10, as the coordinator proposes.** The quiet re-read (at 1, 3, 6 and 10 seconds, for `storage.transient` only, then the "not usable" body) and the rule at the answer stay with the card and may move to 1.0.4 with it. 1.0.3's gate line is what ruling 635(a) made it: both bodies tell the truth. What remains until then is a file that is only busy when the stick goes in: the body shown warns that the phones go, and «لا» costs nothing. That sentence is the `RESIDUAL-RISKS` line if the card slips.
     - The re-read is off the UI thread, and the question is not shown twice for one stick while it waits.
666. **D10, point 3: yes.** Shown "not usable", readable at the answer: only the PIN is removed and the phones stay. Ruling 635(b) refuses a result worse than the body said; less loss than announced is not a broken promise. The toast after it is the "usable" one, so that what the screen says afterwards is what happened. Tested.
667. **Lane T, the two cases without a mark: closed in 1.0.3 by the one rule the coordinator proposes.** Within a run, once Windows' offset has changed, every tied confirmation after it carries the mark, whatever the wall's form was when the offset changed. It is ruling 657's reason unchanged: the mark is about the restart after an offset change, and case (a), the zone fixed first and the time then sent from a phone, is the most likely order of all.
     - **Tests:** (a) plain wall, offset changes, phone time confirmed in the same run, restart: asked once. (b) a marked time replaced by a per-run one that became lasting in the same run, restart: asked once. No offset change in the run, phone time, restart: not asked. A per-run time that stays per-run: no mark (ruling 633). Answered at the later start: the following start asks nothing.
     - "The run remembers" is memory of the run only; nothing new is stored beyond the mark itself.
     - **Ruled now; the reviewer's probe still decides one thing.** If he finds a sequence where this rule asks on a wall whose offset did not change, or asks twice, it comes back. If he finds a third unmarked sequence, the rule is widened to it by the builder and reported, without a new call, as long as it is the same rule.

### 2026-12-20 — The package downloaded again at every start; D10's re-read

668. **Point 1: the stamp rule alone is what ruling 659 asked for; "not staging again" is 1.0.4,** for the builder's reason: a damaged staged file would go unnoticed until the launcher. The gate line of ruling 659 is met by c9e4346 once the critical-reviewer accepts it.
669. **The repeated download: the cheap half is aimed at 1.0.3, not a gate line, subject to the reviewer's confirmation of the fact.** If the kept copy of the package has the size and the sha512 of the signed feed's entry, it is used in place of a download, and staging then runs exactly as today, so nothing that checks a package is skipped.
     - **Requirements:** the feed entry it is compared with is the one whose signature has just been verified, never a remembered one. A kept copy that does not match is not used and not trusted for anything; the download runs as today. The hash is computed off the UI thread. A copy that matches but then fails at staging is deleted and downloaded once, not tried again in a loop.
     - **Tests:** matching kept copy, feed answering: no package request is made, and the update is staged. Kept copy one byte off, and one of the right size with another hash: downloaded as today. A matching copy that fails staging: one download, then staged.
     - **Lane U, its own commit after B2; critical-builder and critical-reviewer,** since it decides which bytes are staged. If it is more than a small commit it moves to 1.0.4 without a call.
     - **For 1.0.0-1.0.2,** once the reviewer has confirmed it at `v1.0.2`: a `RESIDUAL-RISKS` line and one sentence in the guide, that a wall on a metered line downloads the update again at every start until it is installed, so on such a line the update is better given by a stick or installed from the settings button at once.
670. **Point 2: (b), and ruling 665's sentence is corrected.** `SecretsStore` is main-thread only, and the app must not begin to open the secrets file by a second road. The four reads go through `pinState()` on the main thread, each one try with no pause, driven by a timer at 1, 3, 6 and 10 seconds; the UI thread never waits or sleeps for them. That is what "off the UI thread" was for. It stays in D10, off the tag.

### 2026-12-20 — Three small points on the stamp and the downloads folder

671. **Point 1: the reviewer's reading is confirmed.** In ruling 659, "check again keeps today's behaviour" is about still staging again when the operator asks. The stamp rule has no exception: a valid stamp of the same version stays, also after "check again". That an update may then go up to 48 hours earlier than today, in one order of events, is the rule working: the 48 hours count from when that version was first ready.
672. **Point 2 (N1): 1.0.4, with "not staging again".** A stamp must say which version it belongs to; the cure is the ledger field, and a ledger change is not made at the end of this release for an early but verified update outside the prayer windows. `RESIDUAL-RISKS` gets the clause, no more. It is the first line of the 1.0.4 item, so that the two are designed together.
673. **Point 3 (N3): yes, in ruling 669's commit, under three conditions.** Finished packages of versions not newer than the installed one are deleted, and nothing else.
     - Never while the installed version is still on trial: until the launcher has confirmed it, nothing in `update\` is tidied.
     - The builder states, from the code, that nothing reads those files afterwards (a rollback, a delta's base, the kept copy of what is staged now); if anything does, that file is left and the reason is in the commit.
     - Only names of the two known shapes in `update\downloads` are touched; a file the app does not recognise is left alone. Test: an older package, a newer one, the staged version's kept copy, a `.part` and a stranger's file: only the first is gone.
     - If it is more than a few lines it goes to 1.0.4 with ruling 669's own escape.
674. **The reviewer's sentence for `RESIDUAL-RISKS`: yes,** with ruling 669's line: on a PC whose date was days behind when an update was first prepared, correcting the date makes the 48 hours seem to have passed, and the update may then install in the daytime, outside the prayer windows only.

### 2026-12-20 — The mark's rule restated; what the question may say after a restart

675. **Point 1: yes, the reviewer's wording replaces ruling 667's rule.** "Within a run, once Windows' offset has changed against the mosque's rules at Windows' own time, every confirmation after it carries the mark, plain ones included." Ruling 667 said "tied" and so left out the likeliest order of all: the zone is fixed, the wall asks, a phone agrees or somebody presses «نعم», the wall stays plain, and a restart that moved UTC would be silent. It also asked on walls whose mosque and Windows switch summer time together, which ruling 597's tests forbid.
     - **This widens ruling 598's sentence too:** "at the first start after Windows' offset changed" no longer ends "under a phone time"; it ends "against the mosque's rules, if a confirmation followed in that run".
     - **Tests:** the reviewer's prototype cases become the tests: case (a) in both forms (a phone that agrees; «نعم»), case (b), the eight summer-time cases with no question, and never two questions for one change.
     - **The cost, said once:** somebody who fixes a zone answers once then and once at the next start. It ends by ruling 600's measurement.
676. **Point 2: left out.** After a restart the question does not state a time "before the change": the app cannot know whether Windows' UTC moved, so the line could name a time the wall never showed, in the one question that is about the time. The wall's own time and "compare with a phone" remain. Within a run, where the app saw the change, the line stays as ruling 637 has it. Tested both ways.
677. **Point 3 (D2): `RESIDUAL-RISKS` in 1.0.3; the cure only if a measurement ever shows UTC moving.** Ruling 657's sentence is corrected: the mark ends with an answer at a later start of the app, which is not always a restart of Windows; an app-only restart (an update, the weekly restart) answered with «نعم», followed by a Windows restart, is not covered. It is wrong only if the unmeasured belief of ruling 600 is false.
     - **One measurement would settle rulings 600, 657, 675, this point and point 5 together.** It is ten minutes on a real PC: change the zone, restart, compare UTC with a phone; again with the power pulled. The coordinator puts it to the owner once, as an offer and not as a condition: if he has a Windows 7 and a Windows 10 or 11 PC at hand, the steps are written for him. No release waits for it.
678. **Point 4: accepted as it is.** 1738 pairs never ask, 120 once a year, 28 twice, and every one of them needs Windows set to a different zone from the mosque's, with the zone warning standing on the wall meanwhile. The question is true when it comes: the wall is an hour off at that moment. Al-Ahsa and every zone without summer time are untouched. The count goes into the plan's record, not into `RESIDUAL-RISKS`: it is the design working, not a risk.
679. **Point 5: not in 1.0.3.** A second candidate time (shifted by the zone change) needs the old offset kept in the file, which is a file change for a case that exists only if ruling 600's belief is false. It waits for the measurement of ruling 677.
680. **The two plain faults (the mixed instants in `zoneDiffMs`, and the in-run half of B2) need no ruling;** their fix goes back to the same reviewer. The rollback case among them (a sum one hour off for 1.0.2) gets its own test against 1.0.2's parser, as the judge's list has it.

### 2026-12-20 — Phase 2 and Phase 3: what an Unset wall still shows, and the new sentences

681. **Phase 2, point 1: yes.** While the wall is Unset the phone gets both arrays empty (today's events and the upcoming ones), and the page hides the Hijri date and disables the Hijri correction in that state. No schema change. An occasion or a Hijri day computed from a wrong date is the same error as a prayer time computed from it, and ruling 624 should have named them. The shared vector of ruling 624 carries the three together; Lane P's page work is one order, not two.
682. **Point 2: yes.** While Unset there is no dua of the day (the place shows what it shows when the day has none), and the tracker chooses no prayer by itself and offers both noon and Friday, so nobody is blocked by a date the wall does not have. Doubt stays as it is. Tested for each; this is ruling 593's rule seen from the other side: what the time source cannot give, no screen makes up.
683. **Point 3: the sentence, not a flag, and with the glossary's word.** «مواقيت الصلاة» is retired by G46; the page says «أوقات الصلاة»: «أوقات الصلاة غير متاحة الآن. إن كان وقت الشاشة غير صحيح فاضبطه أولاً.» It is true for a wall without a time and for a place where the times cannot be computed. A flag of its own would be a protocol change for the sake of one word.
684. **Point 4, the wall's texts: approved with one word made the same in all of them.** The Doubt line already says «وقت الجهاز»; the Unset line and the line in place of the times say «ساعة الجهاز» for the same thing. One word: «وقت الجهاز غير مضبوط — اضبطه من الجوال أو من F3 ثم «الوقت»» and «أوقات الصلاة تظهر بعد ضبط وقت الجهاز». The zone line (ruling 625), the Doubt line and «الوقت غير مؤكد» for the countdown as written. «ساعة» stays only where the thing itself is meant, the battery of the clock.
685. **Phase 3's new sentences: approved, with four amendments.**
     - **The phone step:** «صفحة الجوال», not «صفحة مئذنة»; it is the name the other screens use for it (ruling 645). And the step names the page's button by the label the page really has; the builder checks it against Lane P's page and the two change together if either does.
     - **The zone step does not quote a button of Windows:** «لتصحيح المنطقة الزمنية: افتح ضبط التاريخ والوقت، ثم غيّر المنطقة الزمنية إلى منطقة المسجد.» The label differs between Windows versions and languages and none was seen here; an instruction that names a button the person cannot find is worse than one that names the aim.
     - **A phone that only agrees says who looked,** as the coordinator proposes: «صاحب الجوال «%1» يقول إن وقت الشاشة صحيح. أتوافق؟»
     - **Full stops and the like are the lint's;** «تعذّر فتح ضبط التاريخ والوقت. افتحه كما هو مكتوب تحت الزر» ends with one.
     - The rest as written: the button and the text under it, the two "after the correction" lines, the battery line, the panel's difference and time-left lines, the title, «نعم، الوقت صحيح», the toast and the lapsed sentence.
686. **Point 5, the builder's own choices.**
     - **The two-times screen drops the Doubt line: yes.** The question itself says the time is in doubt.
     - **The date: yes to showing it with each time only when the two differ in the day, on one condition:** the date is still visible once on that screen at every size. Two times on the same wrong day must not be offered with no date in sight; «كلاهما خاطئ» is only an answer for somebody who can see what is wrong. If the tab already shows the date above the question, that is enough and a test says so.
     - **The proposal panel drops its title when it would be taller than the window: yes.** The buttons and the difference never yield. The fit test covers the nine combinations for both.
687. **Pictures:** Phase 2's after its ci; Phase 3's after `l103-c` has merged, as the coordinator says, so that the stamps are drawn in their final order once.

### 2026-12-20 — A matching copy when the disk could not be written

688. **Yes: `update.io` is excepted from ruling 669's deletion and retry.** A kept copy that matched the signed feed's size and sha512 and then failed at staging only because the disk could not be written is a good file; it stays and is used at the next check, and the settings show the disk error, not a network one. Every other failure of a matching copy keeps ruling 669's rule (deleted, downloaded once). One condition and one test row, same lane, same reviewer: matching copy, staging fails with `update.io`: no request is made, the copy is still there, the error shown is the disk's; the next check with the disk writable stages it without a download.
689. **Noted for the 1.0.4 ledger item (ruling 672), which now has three lines:** a stamp that names its version; the launcher confirming V1 while V2 is staged must not wipe V2's stamp and counts; and `readStaged()` filters a barred or not-newer staged version itself and does not leave that to the launcher alone. The third touches which version the app offers to arm, so the item is the critical-builder's with a plan first.

### 2026-12-20 — Phase 3 returned: four points

690. **Point 1: yes. Where only the zone warning stands and nothing is in question, «وقت ويندوز صحيح» is not offered.** This narrows ruling 638: the button follows the two times only on a screen that asks which is right. A wall a phone put right, with Windows on another zone, shows two different times by design; one press there would make it wrong by the zone difference and take the right time off the screen. It stays on the two-times question and under Unset once Windows is after the build, so ruling 592's on-screen caller remains. Test: zone warning alone, a tied time, Windows' fields three hours off: no such button, and no key reaches `useWindowsTime`.
691. **Point 2: the fit, set here once. These are the assertions; they are not relaxed afterwards without a ruling.** "In view" means inside the window when the tab opens, without scrolling, at the three window sizes and the three text sizes.
     - **Two times:** in view are the question with the date in its own line, both times with their labels, and all three answers. «كلاهما خاطئ» keeps the default focus, and opening on it must not scroll the question out: the two "is right" answers stand beside each other when the width allows, with the third below them. Nothing else on that tab has a claim to be in view.
     - **Doubt with one time:** in view are the question, the date and the time, and both answers. At normal and at large text the first step is in view as well. The long note under the launcher may be scrolled to.
     - **Whenever anything lies below the view, the screen says so,** by the means the tab already has; a person must not have to guess that there are steps further down.
     - If ci's run shows that one of these cannot be met at 1280x720 in x-large, what yields is brought to the director with the numbers; the builder does not choose.
692. **Point 3: the sentence says the wait that core really applies, and takes it from core.** After a lapsed question core is quiet for one minute when the time was not trusted and for ten when it was (`kDeclineQuietUntrustedMs`, `kDeclineQuietMs`). So «... أرسل الوقت من الجوال مرة أخرى بعد دقيقة.» where it is one minute, as the coordinator proposes, and «... بعد عشر دقائق.» where it is ten; not a literal that goes stale if the constant moves. A test for each state that can reach the sentence.
693. **Point 4: yes, both steps, the zone step first.** Doubt together with a zone warning shows the zone step and then the phone step, with the one launcher serving both. A wrong zone is what makes a later «نعم» worth little, and a person shown only the phone step would leave the warning standing.
694. **The two the coordinator would accept: accepted.** The settings close after ten minutes without input also while the operator is in Windows' dialog; the wall keeps its warning, and the line "after the correction come back here" is still true after F3. The one-time guard lets a forward change of up to three minutes through: reading a time and choosing takes that long.
     - The plain faults need no ruling. Two of them are in critical ground and their fixes are read as such: `control.exe` is started by its full path in the system folder, and Enter after a refused answer confirms nothing until the time has been read again.

### 2026-12-20 — The page's rule and a far-north mosque in Doubt

695. **Ruling 681 stands as it is for 1.0.3.** The page hides the Hijri date and disables its correction whenever the wall says `unavailable` with `clock_behind`, and that also catches a mosque where the sun does not rise or set while its clock is in Doubt. No meaning is hung on an empty `upcoming`: a rule that reads a side effect breaks the first time somebody changes the side effect. The overlap is written as one comment at the rule (`core.js`, `clockUnknown`) and one row in the shared vector with its expected result, so that it is known and not rediscovered. If it is ever to be exact, it is a field of its own in the next protocol change, listed with the 1.0.4 protocol items; nothing is built for it now.

### 2026-12-20 — The phone's countdown when the wall does not count

696. **The page, in Lane P, in 1.0.3; no protocol change.** While `clockWarning` stands, the page keeps the next prayer's name and time and shows «الوقت غير مؤكد» in place of the countdown, and highlights no prayer: what the wall refuses to assert, the phone does not assert either. The server goes on sending `next`; a null there would take away the name and the time as well, which the wall still shows. A shared vector row with `clockWarning` set, and a page test in both browser engines: no ticking countdown, no highlight, the sentence present; without the warning, today's behaviour.
697. **The wrong word beside it is corrected in the same commit:** the page no longer calls the screen's clock «متأخرة» in every Doubt. The new sentence, with the glossary's word for the handset since a new string follows G01: «وقت الشاشة غير مؤكد. اضغط لاقتراح وقت هذا الجوال.» The button keeps its present name until 1.0.4, as the coordinator says. Where the page really knows the direction (the difference it has just measured against its own clock), it may go on saying so in the place that shows that difference; this sentence does not.

### 2026-12-20 — Plan A's texts

698. **Approved, with one sentence changed so that it is true in every case that reaches it.**
     - **Settings, the heading and the Unset line: as written.** «التحديث %1 جاهز، لكنه لا يُثبَّت وحده» / «وقت الجهاز غير مضبوط. اضبطه من «الوقت»، أو اضغط الزر أدناه في غير وقت الصلاة».
     - **The "lost at restart" line does not assert that Windows is wrong; it says what the app knows.** `lostAtRestart` is defined by its outcome (ruling 603): the time shown would not survive a restart. So: «الوقت المعروض الآن لا يبقى بعد إعادة التشغيل. صحّح التاريخ والوقت في ويندوز، أو اضغط الزر أدناه ثم اضبط الوقت من جديد». This answers the coordinator's doubt without waiting for the reviewer to find the case.
     - **The stick's question under Unset, and its added sentence for "lost at restart": as written.**
     - **The two toasts after «نعم»: as written.**
     - All pass the glossary lint, and the settings rows and the question fit at the three sizes and text sizes in the existing fit tests.
699. **The builder's choice: yes.** After "install now" the waiting line keeps the focus place without a ring, and Enter there does nothing; a second Enter must not land on the automatic-update switch. A test presses Enter twice and finds updates still on.

### 2026-12-20 — An arm that outlives the clock; a held Enter

700. **Point 1: yes. When the wall turns to Unset, an arm taken under a usable clock is dropped.** The person was told "after the prayer"; with no clock the app cannot keep that, and installing at the next tick could be inside the very prayer he was promised it would avoid. Ruling 641's "a person's own act goes ahead under Unset" is about an act made under Unset, by somebody who was told the app does not know the prayer times; it does not cover a promise made earlier. For an explicit «نعم» and for "install now" alike; the settings show the Unset line and the button again; a log line says the arm was dropped and why. Tests: armed five minutes before a prayer, the clock falls before the build, the next tick: nothing installs and the arm is gone; the clock comes back: nothing installs until the person asks again or the automatic rules allow it. An arm given under Unset is unaffected.
701. **Point 2: yes, one rule in one place, in 1.0.3: an auto-repeated Enter or Space never activates anything, on any screen.** Arrows, digits and letters repeat as before. Two reviewers found the same family twice in a day; a rule per row would be found a third time.
     - **The grep is done and no place wants a repeat.** The two screens that bind Space to "next" (the slideshow and the tracker) are covered by the rule on purpose: a held Space that runs through pages or rakahs is nobody's intention, and the arrows remain for fast paging.
     - **Where the rule stands:** after the router's step 4, so that a text field keeps its repeated Space (it is about activation, not typing), and it holds for step 5 as well, the widgets that own the navigation keys. The filter `usb_prompt.cpp` has of its own is removed in the same commit, and Phase 3 drops its row-by-row filter on top: one mechanism, not three.
     - **What it does not cure:** a second separate press. The two cures already ruled stay (the focus leaves after a refused answer; "check now" and "install now" are separate controls).
     - **Tests, one per kind of screen:** settings rows, dialogs, the PIN pad, onboarding, the tracker and the slideshow (Space pages once), the time question, the stick's question, the update buttons: a held Enter and a held Space each act once; a text field still takes repeated spaces; a held Enter that saves a text dialog does not reopen it from the row underneath.
     - **Who:** its own small branch off `rebuild`, in `app/shell`, merged before Phase 3 and D10. Lane U's critical-builder, free once plan A's last commit is in, and the critical-reviewer: the rule sits in front of the PIN pad, the time question and the update's «نعم».

### 2026-12-20 — Two edges of ruling 700

702. **Edge 1: accepted as it is, with the `RESIDUAL-RISKS` line.** A request given under Unset stays valid if the clock comes back and is lost again while it waits. The person asked under a warning that said the app does not know the prayer times; nothing later made that warning false for him.
703. **Edge 2: the small alternative, yes.** A press of "install now" counts only for what the screen showed. If the clock is Unset at the press and the line did not yet say so, the press refreshes the line and takes no request; the next press, made under the Unset line, counts. It is the same rule as Phase 3's for an answer about the time and ruling 700's for the stick, and three places with one rule is the form to have. A minute's window is short, but it is exactly the minute in which somebody at the settings sees the wall go wrong and presses. Test: clock lost, press within the minute: no arm, the line now says Unset; second press: armed as given under Unset. Same commit round, same reviewer.
704. **For the record:** under Unset the tracker opens with no prayer chosen (ruling 682 as built); start gates phase A merges with its workflow patch in the one merge (ruling 649).

### 2026-12-20 — A toast for a dropped request; the order in which the time tab yields

705. **Point 1, the words:** «وقت الجهاز غير مضبوط، فلن يُثبَّت التحديث وحده. افتح الإعدادات لتثبيته. يمكن إخراج الفلاش الآن.» The first two sentences are the coordinator's; the third is the one the other two toasts of this «نعم» end with (ruling 698), and it is true here as well: the update is prepared and the stick is no longer needed. Shown when the question was asked under a usable clock and the clock is Unset at the answer. Test with the other two, one per case.
706. **Point 2: the order in which things yield on the time tab, so that it can be built while ci measures. Ruling 691's assertions stand unchanged; this says how they are met.**
     - **(a)** First the tab's own heading and the spare spacing above the question.
     - **(b)** Then the three answers in one row where the width allows, with short labels that answer the question as it is asked, «أيّ الوقتين صحيح؟»: «وقت الشاشة» / «وقت ويندوز» / «كلاهما خاطئ». The long labels («وقت الشاشة صحيح», «وقت ويندوز صحيح») are used whenever they fit; the short ones are not a second wording but the same answer without its last word, and the lint sees both.
     - **(c)** Then the zone warning shrinks to its one-line name while a time question is open, with its step below the view, marked as the tab already marks what lies below. This holds for the one-time question in Doubt as well; ruling 693's order (the zone step first) is the order of the steps below, not a claim on the view.
     - **(d)** The question, the date, the time or the two times, and the answers never yield. The type size never yields: somebody who chose x-large cannot read smaller.
     - **(e)** If (a) to (c) are not enough in some cell once ci has printed the real rows, that cell comes to the director with the numbers; nothing further yields by the builder's choice.
     - The fit test asserts ruling 691 at the nine combinations with and without the zone warning, and its failure prints which of (a) to (c) were already applied.

### 2026-12-20 — Lane U's first pictures

707. **The six pictures of run 50562938210, looked at one by one at the three sizes.**
     - **"Not newer" (three): approved, final.** «التطبيق محدّث» / «الإصدار الحالي مثل الذي على الفلاش أو أحدث منه. أخرج الفلاش.»: nothing cut, right-aligned, the clock free.
     - **"Untrusted" (three): approved apart from the contact line, and not committed now.** Title, hint and «رمز الدعم: 9106» are right and uncut at the three sizes. The number's groups are in the old order because the branch does not yet have `l103-c`; the three are made again after it has merged, and the second look is at that line only.
708. **Observation 1, the message over the clock: accepted for 1.0.3 as the message's old place, and a 1.0.4 item in the layout work (M-G2).** With four lines the message covers the lower half of the time at all three sizes, for about 28 seconds by the reading-time formula (between 15 and 60 for any message). In 1.0.3 it is what 1.0.0-1.0.2 do, the person at the stick has just acted and must read it, and a tap ends it. In 1.0.4 the rule is that a message never covers the time or the next prayer; how (it keeps clear, or the two support lines stand side by side) is the layout plan's to say.
     - **One more thing in the same pictures, for the same item:** in all six the message lies over the right end of the «القائمة» button. It is old as well and nothing is lost by it for the seconds it stays, but the layout plan settles both at once.

### 2026-12-20 — Lane P: the countdown under a zone warning; one retired word; the two-tap window

709. **Point 1: the builder's reading is not confirmed. The page follows the wall, and the wall does not count down under a zone warning either.** Read on `l103-phase2`, `app/wall/wall_model.cpp:72`: the wall treats the zone warning, Doubt and Unset alike, shows «الوقت غير مؤكد» in place of the countdown and highlights no cell. Ruling 696's reason was that phone and wall say the same thing, and "while `clockWarning` stands" meant every value of it.
     - **And the premise does not hold in general:** under a zone warning the instants are right only on a wall whose time a phone set (ruling 597). On a plain wall the time is Windows' fields read in the mosque's zone, so with the zone wrong it is off by the difference, which is the reason for the warning.
     - **So in `tz_mismatch` the page shows «الوقت غير مؤكد» in place of the countdown and highlights nothing,** as in `clock_behind`; the zone's own banner stays. One more vector row and page test for that value.
     - **Whether a wall with a phone-set time may count down under a zone warning** is a fair question, for the wall and the page together, since only then is it true. It is listed for 1.0.4; nothing is built for it now.
710. **Point 2: yes.** The countdown on the `unavailable` path says «أوقات الصلاة غير متاحة» (G46), in 1.0.3, one line and its test.
711. **Point 3: 10 seconds, for every two-tap button of the page, from one constant.** Too short costs an elderly person a second attempt each time; too long risks little, since a tap elsewhere disarms. The tests that pin 4 seconds move to the constant, and one test taps elsewhere within the window and finds the button disarmed.

### 2026-12-20 — B3's sentence; the held key, two edges

712. **Point 1: approved in the coordinator's form, with its full stops:** «لم ينجح الإصدار %1 على هذا الجهاز. التطبيق يعمل كما هو. انتظر التحديث القادم.» The middle sentence is what the other messages of this family say (ruling 610), and somebody who reads "did not succeed" needs it most. If it does not fit the settings row at 1280x720 in x-large, the row wraps to a further line; the middle sentence is not the one that goes. The version in it is drawn so that its digits and dots are not reordered, shown in the row's golden.
713. **Point 2: confirmed.** A held Enter is stopped in a one-line text field as well. Ruling 701 placed the rule after step 4 to keep typing alive, and Enter in a one-line field is not typing but "save"; the Enter that opened a dialog must not also save it, and the «لا» of first run must not go on to choose a village. A held Space still types and a held Enter still breaks lines in a multi-line field. The rule is restated so: **an auto-repeated Enter never activates and never submits; an auto-repeated Space never activates.**
714. **Point 3: 1.0.4.** A held Space that opens a text dialog and then types spaces over the selected name loses nothing: nothing is saved without a fresh Enter and «إلغاء» restores it. The clean rule, that a repeat goes only where its first press went, is written beside ruling 701's in the 1.0.4 list; it is the general form and would replace both.
715. **Point 4: no ruling.** The reviewer looks, once ruling 705's toast is in, for any path on which «سيُثبَّت في أول وقت هادئ» is still shown when nothing will install by itself: a dropped request, or automatic updates off. If he finds one it gets ruling 705's sentence with its first clause fitted to the reason, and that wording comes here.

### 2026-12-20 — A prepared update that never installs; the order of the merges

716. **P1: yes, in 1.0.3, and it is a gate line, because the settings must not say an update "will install" when it never will.** With automatic updates off and a prepared update nobody asked for, the settings show the existing heading «التحديث %1 جاهز، لكنه لا يُثبَّت وحده» and under it: ««تحديث التطبيق تلقائياً» معطّل. اضغط الزر أدناه لتثبيته.»
     - The sentence names the switch by its own label and its state by the word the switch shows («معطّل», `Str::Off`), so that the person finds on the same page what the line speaks of.
     - When the clock is Unset as well, the Unset reason is the one shown: it is what he must mend first.
     - One condition, the fit test, a picture at the three sizes to the director. A `RESIDUAL-RISKS` line for 1.0.0-1.0.2 in `docs-103`.
     - Lane U, its own commit on top of afeac02; the same reviewer.
717. **P2: 1.0.4.** A request that survives a restart needs its own rules (how long it holds, ruling 700's clock, another version prepared meanwhile); with ruling 716 in, nothing false stays on the screen after the restart. Listed with the ledger item of ruling 689, since the request would live there.
718. **K1: as the coordinator proposes.** Phase 3's script on ci's real Windows, which opens that dialog already, presses Enter once in the app after the dialog has closed and expects it to count. If that is more than a few lines, it is a `RESIDUAL-RISKS` line (the first Enter after Windows' date dialog may be ignored; the second works) and a 1.0.4 item. It fails in the safe direction either way.
719. **The order of the merges: accepted,** `l103-w` with the docs, `r103` with `l103-links`, `l103-g` with its workflow patch, `l103-keys`, `l103-c`, `l103-t`, `l103-phase2`, `l103-u`, `l103-p`, then `l103-phase3` with its pictures, D10, D9. Each on its own green run, or the next built on top of the merge. Three things with it:
     - **`l103-u` is not whole until it has `l103-t`:** plan A's hold was built without `trustOf()` and `lostAtRestart`. The commit that wires them comes after `l103-t` has merged and is read by the critical-reviewer before `l103-u` merges; ruling 641's gate line is green only on that commit's tests, not on the acceptance of afeac02.
     - **From `l103-g` on, every branch that touches the launcher or the start path merges only on START GATES: MEASURED, PASS** (ruling 580); the others on their ordinary green run.
     - **After the last merge: one full run on `rebuild` and the nightly rehearsal on it, before the gate list of 1.0.3 is read.** D10's card and D9's keys are the two pieces that may be left behind by rulings 636 and 646; nothing else in this order may be, without a ruling.

### 2026-12-20 — Three readings of ruling 706

720. **Reading 1, level (a): confirmed.** The question screens have no heading of their own, so what yields first is the settings screen's subtitle line, the spacing at the top and by the tabs, and half the gap between the rows (6 down to 3). The tabs themselves and the gap's remaining half do not go further without a ruling.
721. **Reading 2, the zone warning's one-line name:** «المنطقة الزمنية في ويندوز مختلفة», as the coordinator's corrected lean has it. It says whose zone, keeps G14's term whole, and opens as the long sentence and the step do, so the person recognises the same warning shortened. If it does not fit one line at x-large, the builder's «المنطقة الزمنية مختلفة». It gets its note under G14 and is in the lint's scope.
722. **Reading 3: confirmed.** Under a zone warning the first step is the zone's and lies below the view by (c), so the test asks for no step in view there: only the question, the date, the time or times and the answers, and the mark that more lies below. Ruling 691's "first step in view at normal and large" holds for Doubt without a zone warning.
723. **Noted:** K1 is a `RESIDUAL-RISKS` line when `l103-keys` merges and a 1.0.4 item, for the builder's reason (ruling 718's escape).

### 2026-12-20 — Two edges of ruling 716

724. **Edge 1: confirmed as built.** With the switch off, "lost at restart" is shown before the switch's reason, as Unset is. The order is by what the person must know before he presses: that there is no time (Unset), that installing loses the time shown (lost at restart), and only then that nothing installs by itself because of the switch. The button below is the same in all three. A test per pair.
725. **Edge 2: 1.0.4, one line in the list.** A wall started without the launcher, or beside another wall, says «جاهز، ويُثبَّت في وقت هادئ» though that process installs nothing. None of our shortcuts or the autostart leads there; only somebody who opens the exe inside the app folder. The 1.0.4 line covers the settings sentence and ruling 715's toast together: a process that cannot install says so. `RESIDUAL-RISKS` names it in one clause.

### 2026-12-20 — A QR that expires while the name is typed; two old points of the time question

726. **Point 1: the reviewer's proposal, in 1.0.3, and it is a gate line: a failure 1.0.3 itself introduced does not ship.** The wall accepts the previous QR token for one more period when it was replaced by time alone. README 3.2 changes with it.
     - **The limits, each a test:** the previous token is accepted only if the rotation that replaced it was the timer's. It is dead once any pairing has succeeded with it or with the current one, once the pairing screen has closed, and once a second timed rotation has passed (so 120 to 240 seconds from the scan's point of view, never more). Only one previous token is ever kept. A wrong or dead token counts toward the limit of 5 per 10 minutes as today, and that limit is not loosened.
     - **Scope: the QR token only.** The six digits on the screen are not given a second period: the person typing them sees the code change in front of him, and a second live code would double what a guess can hit.
     - **Not (b) and not (c):** (b) is a protocol change for the same result, and (c) brings back phones named by a random number, which UX-C15 was made to end.
     - **How it is built:** the critical-builder writes README 3.2's new text first; the critical-reviewer reads it against these lines before the build, and it comes back to the director only if it goes beyond them. Then the code, with a page test in both engines that scans, waits past one rotation, types a name and pairs. Critical-builder and critical-reviewer; it is pairing.
     - `RESIDUAL-RISKS` gets one sentence: somebody who photographed the code has up to two more minutes, while the pairing screen stays open in front of the operator.
727. **Point 2 (L4): yes, in 1.0.3, same round.** The server ends its pending time question on `time.no_pending_proposal` as well, so a question already answered in the settings is not left answerable for up to 60 seconds. One line and its test.
728. **Point 3 (L6): yes, now.** A later proposal from a phone is taken over in place and keeps the first one's deadline, as README 4.3 says and as `location.setCoords` does. It agrees with ruling 597 and with Phase 3: the panel shows the newer time with what is left of the minute, and Phase 3's line «تنتهي المهلة بعد %1» tells the person how long that is. A panel that a phone can hold open for ever is the worse fault. The cost is real and accepted: somebody who corrects his proposal late has few seconds, and after a lapse the wall is quiet for a minute or ten (ruling 692's sentence says which). Tests: a second proposal at 50 seconds lapses at 60 from the first; a proposal every 30 seconds does not keep the panel up past the first minute. The critical-reviewer reads it, since it is the time question's timer.

### 2026-12-20 — Turning the switch on; a promise that assumes it is on

729. **Point 1: yes, in 1.0.3.** Turning «تحديث التطبيق تلقائياً» on, when nothing has been checked since the start, checks once, under the same guards as the start's check. Our own advice for 1.0.0-1.0.2 and ruling 716's line both send people to that switch; a switch that then does nothing until the next start, under a line that goes on saying «لم يُفحص بعد», would make the advice false. Tests: started with the switch off, switched on: one check is made, and the settings line changes; switched off and on again: no second check within the daily interval; switched on while a check or a staging is running: nothing new starts. Lane U's builder, one small commit, read by the same critical-reviewer with the rest of plan A.
730. **Point 2: as the coordinator proposes.** The guide gets half a sentence where it says the app will try again by itself: when automatic updates are on. The screen's «انتظر التحديث القادم.» stays: it promises no installation, and with the switch off ruling 716's line under the next prepared update says what to do.

### 2026-12-20 — One place that decides the online check

731. **Yes: one rule in one place.** `tick()` makes the check when automatic updates are on, nothing is running, and either nothing was checked since the start or the daily interval has passed. The separate condition in `autoEnabledChanged()` goes.
     - **The line still changes at once, without a second rule:** turning the switch on runs the same tick step immediately instead of waiting up to a minute for the next one. One decision, called from two moments; a person who has just turned the switch on and reads «لم يُفحص بعد» for a minute would think it did nothing.
     - If the start's own check is by now the same decision as well, the builder says so and folds it in; if it has a reason of its own (an order at start that the tick does not have), it stays and the reason is a comment. No more than that is changed.
     - **Tests:** ruling 729's three, with the immediate step in them; switched on during a stick's preparation: one check after it ends; switched on with nothing running: one check at once, not two (the immediate step and the next tick do not both fire).
     - 1.0.3, the same builder, read with the rest of plan A by the same critical-reviewer.

### 2026-12-20 — Lane T accepted: what stays, as named lines

732. **Lane T's zone work and Phase 2 are accepted as the reviewers have them; the six points below are accepted for 1.0.3 and each is a line in `RESIDUAL-RISKS`, written so that a reader can tell which case each number belongs to.** The builder's restoring of the first-run rule (a PC that has saved nothing stays untouched; a change is written at once only where a `time.json` exists) is right and needs no ruling: it is rulings 597 and 614 read together with the older rule, and a test pins the true first run writing nothing.
     - **1. A needless question at a start near a summer-time switch,** Windows' zone not the mosque's and both with summer time: up to 5 hours from the switch, 25 pairs of zones, at worst 4 a year. It only asks. The builder's "2 hours" is corrected to the reviewer's 5 wherever it is written.
     - **2. A corrected place near a switch under a phone's time** may leave one extra mark. No wrong time. Ruling 598's "never because the place was corrected" gets the words "except within hours of a summer-time switch".
     - **3. The one real miss:** Windows' date before the build from the first reading on, and date and zone both put right within one gap between two readings. No mark; wrong and Trusted only if ruling 600's unmeasured belief is false. One line beside D2 (ruling 677), and it ends with the same measurement.
     - **4. The "time before" line** may be off by a set of under 2 minutes or by several small ones. It is said within a run only (ruling 676), and it is information, not what is confirmed.
     - **5. Ruling 678's count is for plain walls only,** and the risk line says so. Under a phone's time, with another Windows zone and summer time on some side, a pair can ask 2 to 5 times a year, almost all for real changes of the difference: the design of ruling 597 working, and every such wall carries the zone warning that says how to end it.
     - **6. Ruling 598's sentence is narrowed, and left for 1.0.3:** "never because the mosque's place was corrected" is true of the zone question. A corrected place that moves a plain wall backwards can still ask through the last-seen stamp, as it could before; a question after the wall's time went backwards is not a false one. Whether the stamp should follow a corrected place is a 1.0.4 item, with the jump-detection plan (ruling 601), since both are about what the stamp may believe.
733. **For the record of the gate:** 60,000 random histories with no wrong time shown is evidence from a shim, not from Qt or Windows, and the gate record says so in those words. Al-Ahsa with the right Windows zone meets none of points 1, 2 and 5; that sentence goes into the release notes of 1.0.3 where the new questions are described, so that the first mosque is not told about cases it cannot have.

### 2026-12-20 — Phase 3's third review: three points

734. **Point 1: one sentence, true in every case, with the existing tail:** «تغيّرت الشاشة قبل لحظات. اقرأ الوقت مرة أخرى ثم اختر.» It replaces «تغيّر الوقت قبل لحظات…» (ruling 637, sentence 5) wherever the guard refuses a press; no second string. A changed time is a changed screen, and the person is told the one thing to do in both.
735. **Point 2: yes, in 1.0.3: a click or key that only wakes the window never answers a time question.** The guard starts at every activation of the window. It replaces the cases it covers (a change read while Windows' dialog was in front is the one found; there will be others of the same shape). The cost is one second after coming back from another program. `anOrdinaryRunningMinuteStartsNoGuard` changes only where it activates the window, and a new test does what the reviewer described: the clock is set in Windows' dialog, the wall reads it behind the dialog, the first click back does not confirm. The critical-reviewer reads it with the double-click fix, since both are the same guard.
736. **Point 3: ruled now, so that it is built before ci's numbers, and it adds one level to ruling 706 between (c) and (e).**
     - **(c2)** After (a), (b) and (c), the line of the time before the change moves below the answers. It is information and not what is confirmed (ruling 732, point 4); below the answers it is still on the tab and is marked as lying below when it is out of view.
     - The question, the date, the time or times and the answers still never yield, and the type size still never yields.
     - **If (c2) is not enough in some cell, that cell comes back with ci's real rows.** The model's figure for 1920x1080 at x-large (783 and 832 against 650) is far from the others in proportion; before anything further yields there I want to see whether it is the layout or the model.

### 2026-12-20 — The phone page's review: five points

737. **The shortest gap between the two taps, 1000 ms: right,** the same value and the same idea as the wall's guard (an answer counts only for what was read).
738. **Point 1: after a scan the name field is empty unless this phone carries a name a person typed before, and an empty name is refused; no fallback to a random name.** The name is how the operator later tells one phone from another when he must remove one; a phone called «هاتف ٤٢٧» fails him exactly then, and a fallback on the second tap would bring those back for everybody who taps twice. Two letters are enough, and ruling 726 has given the typing its time. The six-digit route the same.
     - **The sentence, and a rule for every such sentence:** a sentence that names a button quotes the button's label as it is on the page today. So: «اكتب اسمك أو اسم الجوال، ثم اضغط «ربط».» When the button is renamed in 1.0.4 (G02), the sentence changes with it in the same commit, and a test ties the two.
     - Nothing is sent on an empty name, so it does not count toward the pairing limit. Tested in both engines.
739. **Point 2: yes.** Where the telephone rule of rulings 629 and 653 finds a number, the page makes that number, and only it, a `tel:` link with plain digits (a leading + kept), in the support line and in the settings; the drawn text is unchanged. A copy puts the plain digits on the clipboard with no direction marks. A name beside the number is not part of the link. Tests in both engines: the link's target for a number in each script and with +; what a copy yields; a contact with no number has no link.
740. **Point 3: one sentence, true in both cases, since the page cannot tell them apart (ruling 695):** «التصحيح غير متاح الآن. إن كان وقت الشاشة غير صحيح فاضبطه أولاً.» It is the form of ruling 683's sentence for the prayer times, for the same reason. The coordinator's split would need the field ruling 695 left for the next protocol change.
741. **Point 4: the glossary's words, and the button quoted as it is:** «لم تعد الشاشة تعرف هذا الجوال. اضغط «ربط» لإقرانه من جديد.» The handset is «الجوال» (G01), the act is «إقران» (G02), and the button it sends him to is named by the label he will see (ruling 738's rule). If no «ربط» button stands beside that sentence, it ends «أقرنه من جديد.»
742. **Point 5: yes, the sentences name the commonest cause first.** «انقطع الاتصال بالشاشة. تأكّد أن الشاشة تعمل وأنك على نفس الواي فاي…» with its present tail; for the server's "wait" (4503): «الشاشة مشغولة. سيعود الاتصال وحده بعد قليل.», with no Wi-Fi advice, since nothing is wrong with the Wi-Fi then. «شبكة المسجد» at `app.js:237` becomes «الواي فاي» (G38). The mock wall's copies of these sentences change in the same commit.

### 2026-12-20 — Lane C's pictures

743. **The eleven pictures of run 50565393513 (4233d67): approved, to be committed after the code review's verdict.** Looked at on the two sheets and the enlargement.
     - **The seven of the message:** the number reads ٠٧٧٠ ١٢٣ ٤٥٦٧ from left to right at the three sizes; with a name, «أبو أحمد» stands first and ٠٥٥ ١٢٣ ٤٥٦٧ after it, as ruling 630 asked; with no contact the line is «اتصل بمن ثبّت الجهاز.»; the hint is the rewritten one of ruling 631, «تأكّد من الرقم السري وحاول مرة أخرى.»; nothing is cut.
     - **The four of the help's bottom:** only the support line moved, and it now reads in the right order; the enlargement shows the old order beside it.
     - **One thing to confirm from the files, not a condition on the code:** in the third help picture the heading «إعدادات المسجد الحالية» is cut at the top edge. If the approved picture of that size was cut in the same way before (a scroll position, not this branch), it stays; if it is new, it comes back.
744. **Note (a): yes.** The risk line for 1.0.0-1.0.2 says "seen in the approved picture of 1.0.2", not "inferred"; ruling 581's inference is now evidence.
745. **Note (b): 1.0.4, with the other shipped strings (ruling 461), not this branch.** The help's «للمساعدة الفنية اتصلوا بـ» is against G45 (the singular) and G04 («المساعدة الفنية») at once; in 1.0.4 it takes the message's own sentence, «للمساعدة اتصل بالدعم:», so that the two places say one thing. It is added to that list by its file and line now.

### 2026-12-20 — The re-run experiment; a question answered elsewhere; the pictures' tolerance

746. **Point 1: yes, ruling 579's condition is closed for `l103-g`.** The four cases came out as expected and are recorded with the run kept. What is left before its merge is its own green run with the PowerShell 5.1 steps read. The two things the experiment did not show are named where the release step is described: an expired verdict (the step must refuse, and says how to make a fresh one), and the real Windows job, which the first measured release run shows.
747. **Point 2: agreed, as the coordinator puts it.** If Phase 3's panel can close on the signal that already exists when the settings' answer is saved, it does so in 1.0.3, with a test: a phone asks, the operator answers in the settings, the panel is gone and the next key answers nothing. If it needs more than that signal, it is 1.0.4; what remains until then ends in an error and applies no time, which ruling 727 already made safe.
748. **Point 3: 1.0.4, and written in the gate record as a known weakness of the pictures.** One pixel in a thousand of the whole picture let a reversed telephone number pass at one size. The 1.0.4 item measures the noise first and then sets a bound that a short wrong text cannot hide under (per region, or a smaller share). Until then two things carry what the pictures cannot: a unit test for the order of every text that holds a number (the telephone rule's shared file already does this for the contact and the announcement), and the director's own look at each new or changed picture, as now.
749. **Point 4: noted, and it is not left alone for the reason given.** A clock row whose digits are taller than their box at x-large, painting over the caption and the date, is a fault of the tab whatever it does to the fit; "it makes the fit harder" is a reason to bring it, not to leave it. It comes with ci's pictures and rows. If it is seen painted, the row's height counts its digits, and the fit of rulings 691 and 706 is measured with that, not without it.

### 2026-12-20 — Ruling 703 for a time that would be lost

750. **Yes, the same rule, not a new one.** Ruling 703 is restated: a press on "install now" counts only for the reason line the screen showed. If the hold's reason at the press (Unset, lost at restart, or none) is not the one shown, the press refreshes the line and takes no request; the next press counts. And the line refreshes at once on the time source's own signal when the trust state changes, so that the minute's window is the exception and not the usual case.
     - Tests: a phone time confirmed on a dead-battery PC, "install now" pressed before the line changed: no request, the line now says the time shown will not survive the restart; second press: armed. The reverse, Windows put right while the line still warns: the first press refreshes, the second arms. Ruling 703's Unset test stays.
     - 1.0.3 if it is those few lines, by the same builder and reviewer; if it turns out more, 1.0.4 with a `RESIDUAL-RISKS` line: nothing is wrong on the wall afterwards, it asks for the time, only unannounced.

### 2026-12-20 — Lane U's last two points; Lane C's findings 3 and 4

751. **Point 1 (F1): yes, in 1.0.3, the same rule as rulings 700 and 750.** A request ends when the hold becomes one the person was not told of. A request made under Unset does not survive into "lost at restart": the line says that the time shown will not survive the restart, and he presses again knowing it. The milder form the same: a stick's «نعم» given under no hold, lost at restart when staging ends, is dropped with ruling 705's kind of toast, its first clause fitted («الوقت المعروض الآن لا يبقى بعد إعادة التشغيل، فلن يُثبَّت التحديث وحده. افتح الإعدادات لتثبيته. يمكن إخراج الفلاش الآن.»). The boolean becomes "the hold he was told under"; one test for each form; the critical-reviewer reads it with the table of ruling 641, which gains the two cells.
     - **The rule, once, for the three rulings:** a request to install is valid for the hold that was on the screen when it was made, and for no worse one.
752. **Point 2 (N2): 1.0.4, with a `RESIDUAL-RISKS` line.** A stick's «نعم» to a newer version can be overtaken by an older one from the feed, still newer than the installed one and signed. It belongs with the ledger item (rulings 672, 689): the request and the stamp both need to say which version they are for.
753. **Point 3: yes, and it amends ruling 651's "always" in one place.** Under the six hints that say nothing needs doing, the no-contact line «اتصل بمن ثبّت الجهاز.» is left out: "do nothing" and "call" must not stand together. It is decided by a property of the catalogue entry ("needs no action"), never by reading the hint's words. The line with a written contact stays everywhere, since it only says where help is. `pin_locked` and `pin_wrong` keep the no-contact line. A catalogue test lists the entries that carry the property, so that a seventh is added on purpose and not by resemblance.
754. **Point 4: yes, now, and ruling 745 is changed: the help's two lines are done in this branch,** since its pictures are being replaced anyway and the owner chose the singular (G45).
     - `help/strings_ar.cpp:52` becomes the message's own sentence: «للمساعدة اتصل بالدعم:» followed by the contact, drawn by the same helper.
     - `:53`, the none-case, becomes ruling 559's two lines in the wall's own words: «اتصل بمن ثبّت الجهاز.» and under it, muted, «لم يُكتب رقم أو اسم للدعم بعد. اكتبه من «الإعدادات» ثم «متقدّم».» Ruling 559 did mean this card: it is where the operator learns that a contact can be written at all (ruling 652).
     - The new help pictures come to the director once, with the returned points of the review in the same round.
755. **To 1.0.4 without objection:** numbers pasted with a no-break space or an en dash (a row in the shared file marks them as known), and place and phone names on the cards.

### 2026-12-20 — Lane U's nineteen pictures

756. **Looked at: the four settings scenes and the stick's question at 1280x720, the question at x-large and at 1920x1080.** Nothing is cut and the texts are the ruled ones.
     - **Approved, final (6): `settings-update-auto-off` and `settings-update-failed-version`, at the three sizes.** The switch reads «معطّل» beside the line that names it; the failed-version sentence fits on one line with its middle sentence.
     - **Made again after the three changes below (10): `settings-update-clock-unset`, `settings-update-waiting`, and `usb-prompt-clock-hold` at its four sizes.** I look at the new ones once.
     - **Held until `l103-c` has merged (3): `usb-message-untrusted`,** as ruling 707 has it.
757. **Note 1: now. While a person's own request is waiting, the heading does not say "at a quiet time".** In the waiting scene the line above says «جاهز، ويُثبَّت في وقت هادئ» and the line below «أغلق الإعدادات ليبدأ التثبيت خلال دقيقة»: two different answers to "when". With a request standing the heading is «التحديث %1 جاهز» and the line below says when. One condition in the model, a test, the same commit as the pictures.
758. **Note 2: now, one rule.** The line under the heading, which gives the reason or tells the person what to do, ends with a full stop in every case (clock unset, lost at restart, the switch, waiting); the heading, a status and not an instruction, has none. The pictures change anyway, so this costs nothing later and would cost a round in 1.0.4.
759. **One change of my own, from the picture of the question under an unset clock: the default focus is on «لا», not on «نعم».** The text tells him to press «لا» if a prayer is near, and Enter then installs at once, in what may be the prayer. It is the rule the time question already has (ruling 602: where the screen warns, «نعم» is not the default). The ordinary stick question, with no hold, keeps its default. A test presses Enter on the clock-hold question and finds nothing installed; Lane U's builder, the critical-reviewer reads it with the rest.
     - The x-large question fits with its card at the window's top and bottom edge and no room to spare; that is accepted, and the fit test keeps it from growing by a line unnoticed.
760. **Note 5: yes, one scene of the "lost at restart" line at 1280x720,** since it is the longest of the reasons; the fit test covers the other sizes and the text sizes.

### 2026-12-20 — Three more entries for ruling 753's property

761. **`update.bad_version` and `update.cancelled` get the property: yes.** Neither leaves the person anything to do, the first says the app has gone back and works, and the second is his own act. "Call whoever installed the device" under them would send him to the telephone for nothing.
762. **`pin_check_busy` gets it as well.** «انتظر لحظة» is over in a moment by itself, and "wait a moment" beside "call" is the same contradiction as "do nothing" beside "call". If the store stays unreadable the person meets another message, which carries the line. `pin_locked` and `pin_wrong` keep it: somebody locked out or guessing may well have forgotten the PIN, and then the installer is whom he needs.
     - **The property's meaning, written at its definition so that the next entry is judged by it and not by resemblance:** the message asks nothing of the person and what it reports ends by itself or is already over. The catalogue test of ruling 753 now lists nine entries.

### 2026-12-20 — The key names on the stick's question under an unset clock

763. **Way A.** On this one question the focus opens on «لا» (ruling 759); arrows and Tab move it; Enter answers the focused button, on release and after the guard as ruling 435 has it; Esc, the mouse and the five-minute close as now. The captions say what the keys do at that moment: under «لا» always «زر الخروج (Esc)»; under «نعم» «السهم الأيمن ثم زر الإدخال (Enter)» while «لا» has the focus and «زر الإدخال (Enter)» once «نعم» has it; the bright border moves with the focus. People press what is written, and the ordinary question has taught them to look there; removing the key names exactly where Enter changed its meaning would be the worse surprise.
     - **The fallback, where the long caption would need a second line (x-large at 1280x720):** «السهم الأيمن ثم Enter». It is the one place a key is named without its Arabic name, recorded as that under G37, because the card has no line to give and the full name stands under the same button a moment later.
     - **Tests:** Enter at opening answers «لا» and nothing installs; right arrow then Enter answers «نعم»; the caption under «نعم» is the one that matches the focus in both states; a held Enter answers once (ruling 701); the card fits at the four pictured sizes with either caption. The arrow named is the one that really moves the focus to «نعم» in the drawn layout, and a test ties the word to the direction.
     - The four pictures of this question are made again with it and come here once.
764. **The case for a nod: yes.** When a person has asked and another screen (the slideshow) holds the update, there is no reason line and the heading keeps «ويُثبَّت في وقت هادئ»; nothing contradicts it there.
765. **Rulings 761 and 762 answered the hints close to "do nothing":** `update.bad_version`, `update.cancelled` and `pin_check_busy` get the property; `pin_locked` and `pin_wrong` keep the line.

### 2026-12-20 — Four points from the phone page

766. **Point 1: yes, link it, as a rule of the link only.** In the contact field a single unbroken group of 7 to 15 digits, with or without a leading +, gets the `tel:` link and the plain-digit copy of ruling 739. It is the commonest contact, and since ruling 582 the guide itself tells people to write it so. The drawing rule (rulings 629, 653) is untouched: one group cannot be reordered, so no row in the shared file and nothing in the C++. The limit to the contact field is the point: a single run of digits in an announcement is as likely a year or a sum as a telephone number, and gets no link. Tests in both engines: one group in each script and with +; six digits and sixteen: no link; the same group in the announcement: no link.
767. **Point 2: keep the builder's «نفس الواي فاي».** It is G38's form, and ruling 742 quoted the coordinator's sentence, which already had «نفس»; the line at `app.js:237` follows the same form.
768. **Point 3: now.** `PRAYER_UNAVAILABLE` in `core.js` says «أوقات الصلاة غير متاحة», as ruling 710 has it for the countdown. With it the page has no «مواقيت» left; one grep in the page test's own check says so, so that the word does not come back by a copied line.
769. **Point 4: yes, the sentence is made true for both.** «يتغيّر الرمز والصورة كل دقيقتين» on the pairing screen (`app/pairing/strings_ar.cpp:24`) and in the guide (:415), in place of "valid for two minutes only"; the rest of the sentence stays. It says what the person sees happen and promises nothing about how long a scanned picture still works, which since ruling 726 is between two and four minutes and is nobody's business at the wall. The plural or singular of the rest of that line is not touched here. The pairing pictures that change come to the director with Lane P's.

### 2026-12-20 — Two wordings on the phone page

770. **Yes, by case.** Where the contact holds a linked number: «اضغط على الرسالة لإخفائها، أو على الرقم للاتصال.» Where the contact is only a name, or none is written: «اضغط على الرسالة لإخفائها.», the old hint without its bracket. A tap on the linked number calls and does not hide the message; a tap anywhere else, the name included, hides it (ruling 596's rule, narrowed from "the contact line" to "the number", since only the number does something now). Tests in both engines for the three cases, and that the hint shown is the one that matches.
771. **Yes:** `index.html:28` takes G38's form, «نفس الواي فاي», the rest of the sentence unchanged. The grep of ruling 768 is widened to the page's three files, with «شبكة المسجد» beside «مواقيت», so that a sweep of one file is not taken for the page again.
     - **Noted:** the stale test that answered inside the one-second guard is corrected, not the guard; the search for other tests and scripts that answer at once is the right second step, and any test that is changed to wait says in its name or a comment that it waits for the guard.

### 2026-12-20 — Phase 2's pictures

772. **The thirteen pictures of run 50566779429 (eb18286): approved.** Looked at on the three sheets and the place card.
     - **Unset (three sizes):** dashes in place of the time, the banner «وقت الجهاز غير مضبوط — اضبطه من الجوال أو من F3 ثم «الوقت»», the sentence «أوقات الصلاة تظهر بعد ضبط وقت الجهاز», and no date, no prayer row and no occasion. It says one thing and says what to do.
     - **Doubt and zone-only (three sizes each):** the ruled banners, «الوقت غير مؤكد» in place of the countdown, the next prayer's name and time kept, no cell highlighted.
     - **The three changed ones:** they differ from the approved pictures only in the banner's wording, the countdown's place and the highlight, as intended.
     - **One thing seen and accepted for 1.0.3:** on the Unset wall the arch's two thin vertical lines run through the sentence under the dashes. It is readable at the three sizes. It goes to the 1.0.4 layout item (M-G2) with the message's place (ruling 708): text does not stand on a drawn line.
773. **The place card under an unset clock: left for 1.0.3, centred in 1.0.4.** Correct and readable, rare, and the question and its two answers are where they always are. Listed with the layout item.
774. **Speed: as the coordinator intends.** The cold gate's figure on a noisy runner is not a measurement (ruling 580). The pictures are committed, `rebuild` is merged into the branch once `l103-g` is in, and the verdict is taken from that run, as ruling 719 asks of every branch after `l103-g`.

### 2026-12-20 — A spelling, a tap that ends a selection, lane U's remaining pictures

775. **The glossary's spelling: «يتغير الرمز والصورة كل دقيقتين».** The lint is the one source for spelling, R-SHD names «يتغيّر» a loser, and my wording in ruling 769 was against it; the reading is not in doubt. The rule for every sentence a ruling gives: it is subject to the lint as the glossary has it, and where the two differ the glossary wins without a new ruling, with one line in the commit saying so. Ruling 734's «تغيّرت» is another form, which R-SHD's list does not name: it stays as built unless the lint hits it, and the past form goes on 1.0.4's terms list so that the two forms of one verb are decided in one place.
776. **Keep.** A tap that ends a text selection made inside the message does not hide it; any plain tap still does. Somebody who drags over the name to copy it has not asked for the message to go. A test in both engines selects the name and finds the message still there, then taps and finds it gone.
     - **Noted, no ruling:** the answers painting over the tails of «م» and «ص» is ruling 749's case, at the normal size as well. Redoing the row with the ink's own box and not a taller row is the right second attempt; the pictures come once, after it and after `l103-c`.
777. **The eleven pictures of run 50573276722 (c13efed): approved.** Looked at on the three sheets, not in the files one by one.
     - **`settings-update-clock-unset` (3) and `settings-update-clock-lost-1280x720`:** the heading «التحديث 1.0.4 جاهز، لكنه لا يُثبَّت وحده», the reason with its full stop, the button directly under it; the longer reason fits on one line at 1280x720. Nothing cut.
     - **`settings-update-waiting` (3):** the heading is «التحديث 1.0.4 جاهز» alone and the line below says when, as ruling 757 asked.
     - **`usb-prompt-clock-hold` (4):** the bright border is on «لا» (ruling 759); under «نعم» «السهم الأيمن ثم زر الإدخال (Enter)», under «لا» «زر الخروج (Esc)» (ruling 763); the long caption fits on one line at every size, x-large included.
     - **Point 1, the x-large card taking the whole height: accepted.** Everything is shown, both answers and both captions are in view, nothing is cut. It is the last line this card has room for: the fit test holds it there, and one more line of text in this question at x-large comes back to me.
     - **`usb-message-untrusted` (3): not now,** after `l103-c` has merged.
778. **Point 3, the footer «اضغطوا F1 لعرض الأزرار المتاحة في هذه الشاشة»: 1.0.4, in the terms work, not a 1.0.3 branch.** It is one of the plural lines the app still has from before the owner answered G45, and turning the shipped strings is 1.0.4's item (ruling 461), done once across the app with every picture regenerated once. Ruling 754 took the help's lines early because that scene's pictures were being replaced anyway; no 1.0.3 branch replaces every settings picture, and doing it for this one line would reopen pictures already approved. It goes on that item's list by file and line.

### 2026-12-20 — 9111 where rulings 610 and 761 meet

779. **(c): the hint of `update.bad_version` (9111) ends at the wait: «لم يُثبَّت شيء. التطبيق يعمل كما هو. انتظر التحديث القادم.»; the property stays and the list stays nine.** Ruling 610's «أو اتصل بالدعم» is withdrawn: with ruling 761's property it told a PC with no contact written to call and gave nobody to call, and ruling 753's rule is that "nothing to do" and "call" do not stand in one message. Nothing is lost where a contact is written, since the line with the number is drawn either way. The test of the nine entries also asserts that none of their hints names support or tells anybody to call.
     - **9110, seen:** «الإصدار الحالي مثل الذي على الفلاش أو أحدث منه. أخرج الفلاش.» with the property: no conflict.

### 2026-12-20 — The two pairing pictures of `l103-p`

780. **`pairing-lan-firewall.png` and `pairing-lan-qr.png` of run 50576519560 (1280x720): approved.** Looked at on the sheet, before beside after. The line under the attempts reads «يتغير الرمز والصورة كل دقيقتين. تُغلق هذه الشاشة بعد عشر دقائق» on one line; «دقائق» no longer stands alone; the firewall sentence sits one line higher and clear of the close button; the picture, the address and the code are where they were. Nothing cut, nothing overlapping.
     - **Seen on the same screen, for 1.0.4's terms list, not this branch:** the two steps are still in the plural («وصّلوا», «امسحوا», «افتحوا», «اكتبوا», «اسمحوا») against G45, and step 1 says «بنفس شبكة الواي فاي» where G38 has «نفس الواي فاي».
     - **Noted, no ruling:** the two red places of the same run (the tab bar at 360 px with 200 % font; `test_remote_server` in the keyed Windows job). The order given to the builder is right: the page is fixed, not the test, and a visible change to the bar or header comes to me with options. `l103-p` does not merge on this run.

### 2026-12-20 — `l103-t` before `l103-c`; which risk lines land with it

781. **(a) Yes: `l103-t` goes in directly after `l103-keys`, in one push, and `l103-c` follows when it is green. Ruling 719's order is changed in that one place.** The order of 719 between `l103-c` and `l103-t` had no reason of its own: it was the order the branches were expected to be ready in. Nothing in lane T waits for lane C's drawing. What 719 does require, and what holds here:
     - **`l103-keys` is 16/16 before the push,** not 14/16 with two running.
     - **The trial merge of `l103-t` on the keys merge is clean and the local checks pass** before the push; a conflict that needs more than a mechanical resolution comes back.
     - **The run on `rebuild` after the push is the run of record for the combination,** as 719 allows ("or the next built on top of the merge"). If it is red, nothing else merges until it is green, and the fix goes forward on `rebuild` with its own run; with two branches in one push the red is not assumed to belong to either.
     - **719's second point applies to `l103-t` as to any branch:** if its diff touches the start path (what is read or written before the first frame), the combination merges on START GATES: MEASURED, PASS and not on the ordinary green alone. The coordinator reads the diff for that and says in the merge message which it was.
     - **After it:** `l103-phase2` and the commit that wires `trustOf()` and `lostAtRestart` into lane U may be prepared on top of lane T at once. `l103-phase2` may merge before `l103-c` on the same terms if `l103-c` is still not green; `l103-u` may not, since it now holds lane C's merge. `l103-c` keeps its place before `l103-p` and before Phase 3's pictures.
     - **(b) The rule for the risk lines: a line lands in the same push as the code that makes its sentence true, and not before.** One docs commit in the push, read against ruling 269.
     - **In this push, with lane T:** 588; 598 as narrowed by 732's points 2 and 6; 600; 601; 613; 614 with 550's rollback line; 565; 657/675; D2 (677) with 732's point 3 beside it; 732's points 1, 2, 5 and 6. Ruling 600's line is the belief lane T's whole design rests on, so it is taken out of `l103-u` into this commit and does not wait for that branch.
     - **Wait:** 732's point 4 (the "time before" line) for Phase 3, which draws that line; 725's clause for `l103-u`, whose sentence it is about; 634 Q1 for the branch that builds what it describes, since it is not lane T's code. Any clause in the lines above that quotes a sentence Phase 2 or Phase 3 brings to the screen is written without the quotation now and gets it when that branch merges.
     - **For the gate:** the reading of 1.0.3's gate list includes one pass over this list of owed lines against `RESIDUAL-RISKS` on `rebuild`, each found or named as dropped by a ruling.

### 2026-12-20 — Lane C's pictures, and lane U's that changed with them

782. **Approved, for `l103-c` (run 50577555023) and for `l103-u` (run 50580435507), whose shared 18 are byte for byte the same.** Looked at on the three sheets; what I did not see myself is named.
     - **A, the five settings rows with a number:** in each the words stand on the right and the number to their left, whole, its groups from the left: «اتصلوا 055 123 4567», «أبو أحمد ٠٥٥ ١٢٣ ٤٥٦٧», «الشيخ …», «للتواصل …», «حي …». Approved.
     - **B, the thirteen `settings-update-*` of ruling 777 after the scroll fix:** approved on the coordinator's comparison by rows (one pixel up, the last button's lower edge now whole, the ends of the scroll bar, no words changed). I saw one of the thirteen on the sheet and it agrees. Ruling 777's approval passes to the new files.
     - **C, the error toasts:** with a number «للمساعدة اتصل بالدعم: ٠٧٧٠ ١٢٣ ٤٥٦٧», with a name and number «… أبو أحمد ٠٥٥ ١٢٣ ٤٥٦٧» (name first, then the number whole), with no contact «اتصل بمن ثبّت الجهاز.», at 1280x720 and 1366x768. Approved, and the two 1920x1080 ones with them on the coordinator's look, since the toast's own box does not change with the screen.
     - **D, `usb-message-untrusted` at three sizes:** the number now reads ٠٧٧٠ ٠٠٠ ٠٠٠٠ from the left. Approved; ruling 707's hold on it ends. I saw one size. The toast still lies over the lower half of the clock and the end of «القائمة»: that is 1.0.4's layout item as before, not this branch.
     - **E, `help-bottom` and `help-full-settings-open`:** the callout «للمساعدة اتصل بالدعم: ٠٧٧٠ ١٢٣ ٤٥٦٧» centred, whole, in the singular (ruling 754). Approved, with `help-full` at 1280x720 and 1366x768.
     - **Not approved: `help-none` and `help-none-x-large`,** as the coordinator says. Two pictures with different names and the same bytes is the fault ruling 749's tolerance work is about, found here by eye; the fix in the tests is the right one (the size goes in with the config and the theme's size is asserted). From the next run the pair comes to me, and the x-large fit of the two-line callout is unproven until then: `l103-c` may merge without that pair only if the pair's test is in the run and green, and the pair's approval is then owed before Phase 3's pictures.
     - **One check to add, mechanical, no ruling needed beyond this line:** ci fails when two goldens of different names in one directory have the same bytes, with a short allowed list for pairs that are meant to (each with its reason).

### 2026-12-20 — Lane T's one write before the first frame

783. **(a) with (b): the write stays where it is, it is measured, and the measurement does not hold `prep-t`.** One durable write, once per PC after the update and again only at a start that finds a changed zone difference, is the price of rulings 597 and 614 (what the wall has decided is on disk before it is shown), and an ordinary start pays nothing. It is not moved on a guess.
     - **For `prep-t`:** it merges on 781's conditions as they stand. The start gates of its run are read as measured; the merge message says in one sentence that the first start after the update takes a path those gates do not measure, and names this ruling.
     - **The measurement:** one start on a `time.json` as 1.0.2 writes it, and one on a file whose zone difference has changed, added to the cold-start step, printed, with no limit. It may ride in a later branch that touches that step, but it is in before the gate list of 1.0.3 is read, and both numbers stand in the gate record beside the ordinary cold start, labelled as the runner's disk and not a mosque's.
     - **Back to me if** either is more than about 500 ms above the ordinary cold start on the runner. Then (c) is judged with the answer to its question written out by the critical-reviewer: what a power cut between the frame and the write loses. My expectation, not a ruling: nothing at the first start after the update, since the next start converts the same old file again; the changed-zone start is the one to prove.
     - **One test, if it is not there already:** the write failing or the disk refusing does not keep the first frame back; the wall shows what it read and the failure is in the log.
     - **`RESIDUAL-RISKS`: no line.** A slower single start is not a risk to the time; the gate record carries the number.

### 2026-12-20 — How ruling 783's write is measured

784. **(b): the write is timed where it happens, and the line of ruling 783 is read on that number.** The reviewer's resampling shows that a difference of whole starts cannot carry a 500 ms line: one in five quiet runs would call a write of no cost too slow.
     - **The product change:** the existing log line of the time store's write at the first reading gains the write's duration in whole milliseconds, taken from the monotonic clock around the write and its flush, nothing else. No new line, no setting, no switch; it is logged at every such write, in a mosque as on the runner. Its test asserts the number is there and not negative, with the in-memory file system. It is `core/time`: critical-builder, and the critical-reviewer reads the diff, which should be a few lines.
     - **It rides in `l103-tm`.** The step prints the logged number for each start of the two kinds, three starts each as now, and the whole-start difference beside it marked as information only; nothing in the step says ABOVE on the whole-start figure any more.
     - **"Back to me" changes with the instrument:** the median of the three writes of either kind above 200 ms on the runner, or any single one above 500 ms. The line is lower because the number is now the write alone on a fast disk, and a mosque's old disk is several times slower. A single high reading is repeated once on a quiet runner before it comes to me.
     - **(c) is not needed;** (a) alone is not enough. The gate record takes the write's numbers, labelled as the runner's disk.
     - **Corrected on a fact (same day): there is no line today for a successful write, so "no new line" falls.** Confirmed as the coordinator has it built: the failure line gains ` ms=<n>`, and the write that `keep()` makes at once logs one info line on success, `event=time_store.write result=ok ms=<n>`; the hourly and the closing flush stay silent on success. The step reads that line, and the test asserts it appears once for such a write and not at all for an ordinary start.

### 2026-12-20 — The help's pair without a contact; one word of ruling 784

785. **`help-none-1280x720-bottom` and `help-none-x-large-1280x720-bottom` of run 50582176915 (d6fef72): approved.** Both looked at in the files. They differ, the x-large one is larger throughout, and in both the callout stands whole in its frame: «اتصل بمن ثبّت الجهاز.» and under it «لم يُكتب رقم أو اسم للدعم بعد. اكتبه من «الإعدادات» ثم «متقدّم».» on one line, with room at both ends at x-large. The x-large fit that ruling 782 called unproven is proven by this picture. What ruling 782 owed for `l103-c` is paid.
     - **The last row sitting close above the callout** (about 10 px, the same in both, nothing cut or touching) is accepted for 1.0.3 and goes on 1.0.4's layout list: the callout takes the same gap above it as the rows have between them.
     - **Ruling 784's addition, one word corrected:** the line on success is logged as a warning, not as info, text unchanged (`event=time_store.write result=ok ms=<n>`), because the app's log file keeps warnings and above only and an info line would never reach a mosque's log. Accepted as the critical-reviewer has it; a comment at the call says why a success is at that level, so that nobody lowers it later.
     - **Noted:** `l103-phase2` green with START GATES: MEASURED, PASS, landing after `prep-t`; lane T's follow-up 0e8468c (ruling 732) riding with the change of ruling 784, its tests so far on the shim only, so its ci run is its record.

### 2026-12-20 — The time screen's 40 pictures (Phase 3 on the bundle)

786. **37 of the 40 pictures of run 50588311973 (`l103-p3m` eb7b025) are APPROVED; the three `settings-time-unset` are not, for one sentence.** The fourteen at 1280x720 were looked at in the files one by one, the 26 at the two larger sizes on sheets at 70 % and 50 %, which is enough for them because the larger screens draw the same layout scaled and no cell is tighter than its 1280x720 one.
     - **In every scene and size the question, the date, the times and all answers are in view without scrolling,** and nothing lies over anything. The answers no longer paint over the tails of «م» and «ص» (ruling 749): there is clear ground between the times and the answer row in all of `-two`, `-two-days`, `-correction-in-force` and `-zonechanged-two*`.
     - **Order of times and dates:** «وقت الشاشة» on the right and «وقت ويندوز» on the left, each over its own answer. In the "time before" line and in the panel the time comes first and the date after it, the date with the day on the right (٢٠٢٥/١٠/٠٩), the same in all of them.
     - **Wording as ruled:** «كلاهما خاطئ»; «فصحّح الوقت في ويندوز»; the zone step first and without a Windows button quoted; no «وقت ويندوز صحيح» on the screen that has the zone warning alone (ruling 690); under a warning the border is on «لا، غير صحيحين». The quoted «اقتراح وقت هذا الهاتف» is right: it is the page's button as it is named today (rulings 697 and 738).
     - **The panel's two forms:** with a difference, «وقت الشاشة متأخر/متقدم عن الجوال بمقدار …» and «نعم، اضبط الوقت»; ack only, «صاحب الجوال «جوال الإمام» يقول إن وقت الشاشة صحيح. أتوافق؟» with «نعم، الوقت صحيح» and no proposed time. In both the border is on «لا، اترك الوقت». Approved at the three sizes.
     - **The tight levels at 1280x720:** `-zonechanged` drops the subtitle and keeps question and answers whole; `-zonechanged-two` puts the three answers in one row with their full labels, which fit, so the short labels of ruling 706 (b) are not needed there and are not asked for; `-zonechanged-two-nobefore` keeps two rows. Accepted as built.
787. **`settings-time-unset` (three sizes): returned, in 1.0.3.** The line at the top says «تاريخ الجهاز قديم أو غير صحيح، وأوقات الصلاة قد تكون خاطئة», and since Phase 2 a wall in that state shows no prayer times at all: the second half is no longer true, and it is 1.0.3 that made it untrue. Where the trust is Unset the line reads «تاريخ الجهاز قديم أو غير صحيح. أوقات الصلاة تظهر بعد ضبط وقت الجهاز.», the second sentence being the wall's own (ruling 684). If the old string is also drawn in a state where the times are shown, it keeps its words there and Unset gets a string of its own. Builder tier, one commit on top of 84b5d47, a test that the Unset tab never says the times may be wrong; the three pictures come back once. Everything else in those three is approved as seen: no «نعم» is offered, the phone's step and the Windows button are in view.
788. **Accepted for 1.0.3 and put on 1.0.4's layout list, none of them on the question or its answers:**
     - a line of help below the answers is cut through its letters by the footer where the list ends inside it (`-two-1366x768`, `-two-days-1920x1080`, `-zonechanged-two-1920x1080`, `-zonechanged-two-nobefore`, `-correction-in-force-1366x768`, `-warning` with the Windows button): the list ends on a whole line or fades;
     - the last word «المدير.» of the hint under the Windows button is out of view in `-unset` at every size;
     - one screen shows the time in two forms («١٢:٠٠ م» large, «٠٩:٠٠» and «١٥:١٠» in the sentences and the panel) and the date in two («الخميس ٩ أكتوبر ٢٠٢٥» and «٢٠٢٥/١٠/٠٩»): one form of each, with the terms work;
     - the footer in the plural (ruling 778).
     - **The three `settings-update-*-1920x1080` that differ in the title's antialiasing: not taken, as the coordinator reads it.** They go on the list of ruling 749's tolerance work as a fourth form of the same title.
     - **What is still open for the time screen after this:** no gate line is open on the pictures except ruling 787's three. Open and not mine to close by looking: the windows, linux and asan jobs of this run green; 84b5d47 built with no picture changed; the merge of `l103-p3m` on its own green run with START GATES: MEASURED, PASS if it touches the start path; and the gate lines whose record is tests, not pictures (the on-screen caller of `useWindowsTime`, the two rewritten tests of ruling 561, the waking click of ruling 735), read from ci when the gate list is read.

### 2026-12-20 — The Unset tab's pictures again, the guide's «الوقت» section, one retired word, one rare state

789. **`settings-time-unset` at the three sizes, run 50594236447 (`l103-p3m` 76d360c): APPROVED.** Looked at in the three files. The line reads «تاريخ الجهاز قديم أو غير صحيح. أوقات الصلاة تظهر بعد ضبط وقت الجهاز.» on one line with room to spare; the rest is as in ruling 786. With this the 40 pictures of the time screen are all approved, and ruling 787 is closed.
790. **The guide's section «قسم «الوقت»: تأكيد الساعة» and the steps at 245 to 258: the words are approved, and it is short enough for 1.0.3 because of how it is built, not because it is short.** Read in the worktree at e5ec171.
     - **«باختصار» is the section for our readers:** five lines, each beginning with what the person sees, the last one «لم تعرفوا: لا تضغطوا شيئاً، واتصلوا بالدعم». Somebody who reads only that does the right thing in every case. The four numbered parts under it are the reference for whoever is on the telephone with him, and they may be as long as they are true.
     - **Voice and terms hold:** plural in the guide's own voice, the screen's sentences quoted in the singular as they are drawn (ruling 487); «الدعم», «المنطقة الزمنية», «الجوال», «المحدّد»; the phone's button is described by its place («الزر الوحيد تحت العنوان «ضبط الوقت»») and not by a name that 1.0.4 changes. The lint is the judge of spelling, as ruling 775 has it.
     - **One edit, not a condition of the merge:** in «ثانياً» the first point carries five things in one paragraph. The battery sentence and what to do about it become a point of their own under it.
     - **For 1.0.4, with the first mosque's questions in hand:** the body is cut by what was asked and what was never needed; nothing is cut now on a guess.
791. **`remote/web/app.js:1203`: it changes in 1.0.3,** because it names the act that the wall and the guide of this release call «وافق» and the phone would be the only one of the three to say «اعتماد» (G16). New words: «ظهر اقتراح الوقت على الشاشة. اطلب من القائم عليها أن يوافق عليه.» The test that reads the toast changes with it. Line 984 («لم يُعتمد الموقع…») is the place's flow, which 1.0.3 does not touch: it stays for 1.0.4's terms work, where it becomes «رُفض الموقع على الشاشة. لم يتغير شيء.»
792. **Unset from a saved correction alone, with Windows' time after the build: good enough for 1.0.3.** The line says the date is wrong, which is true of the date the screen shows; the screen then shows Windows' time beside it and offers «وقت ويندوز صحيح», and pressing it is a setting of the time, after which the times come back as the line promised. Nothing on the screen is false and the way out is in view. It needs two things together that a mosque does not do by accident. For 1.0.3: one test that in this state the two times and the button are in view at 1280x720 and that the press ends Unset. Its own sentence is a 1.0.4 item, with the question whether «تاريخ الجهاز» should there be «التاريخ المعروض».
     - **The record, no objection to any of it:** `prep-t` on `rebuild` (4d2b48e, 16/16, MEASURED PASS). The write of rulings 783 and 784: 4, 9, 11 ms on a 1.0.2 file and 4, 6, 31 ms with a changed zone, none on an ordinary start, on GitHub's disk; medians 9 and 6 against the line of 200, no single one near 500. That closes ruling 783's "back to me", and the numbers go into the gate record with that label. `l103-p` landing together with `l103-phase3` as `l103-p3m` on one green run with MEASURED PASS: accepted, on the condition that both reviewers' acceptance of `l103-p` is of the commit that is in that branch, the fix for the cleared pairing included once its review is done. D10 and D9 part one on top of it, D9 part two as its fit test on its own branch: as ruled in 636, 646 and 663.

### 2026-12-20 — D9 part one: four points of its review

793. **The message slot: confirmed, with the aim said as the rule.** «حفظ» and «إلغاء» do not move when a message appears or goes, at any of the nine combinations. Where the whole hint fits with two small lines kept free for the message, they are kept free always. Where it does not, ruling 663 stands, and there the hint gives up exactly the room the message takes, so that the buttons stay where they were. The fit test of ruling 663 gains that assertion: the buttons' position with and without the longest message is the same.
794. **No phone line on a PC without a network: good enough for 1.0.3.** "Paired, not connected", with the Wi-Fi sentence, is true of such a PC: the phone cannot reach it. Telling the dialog the network's state is a 1.0.4 item, with ruling 645's sentence for it.
795. **A failed write: good enough for 1.0.3.** The dialog and the text now stay, which was the loss; the reason is said by the toast, and Enter and Esc work under it. For 1.0.3 one thing is checked and pinned by a test if it is not already: a click on the toast where it lies over a button hides the toast and does not press the button. The sentence inside the dialog, in the message slot, is 1.0.4's, with the toast's place (ruling 788's list).
796. **Confirmed.** After the first «حفظ» over a phone's change the dialog stays armed while the person goes on typing, the sentence stays on the screen until «حفظ» or «إلغاء», and the next «حفظ» replaces. A second change by a phone in that time disarms it and warns again, as the review asked.

### 2026-12-20 — D10's pictures; three small points

797. **D10's 29 pictures of run 50596462613 (ace5fba): approved as drawn,** looked at on the four sheets and the enlargement, not in the 29 files one by one. The gate with «نسيت الرقم السري؟» between «إلغاء» and «فتح», the pad keeping its place; the gate that cannot check, with «إعادة المحاولة» bordered; the card in its two forms, the folder's name large and in Latin letters, the contact line with the name first and the number whole, or «اتصل بمن ثبّت الجهاز.»; the quit prompt; the stick's question with its two bodies, each saying what «نعم» removes (ruling 635a); the wrong-PIN line; 1080p. Nothing cut, nothing overlapping, x-large included. Rulings 798 and 799 change words in some of them: those come back on the coordinator's own comparison and are approved by it if only the named sentences differ and each still stands on one line; anything else that moves comes to me.
     - **Point 1, the «ي» close to the button's lower border at x-large: good for 1.0.3.** It is not cut and every button of the kit sits the same way; centring by ink is done for the whole kit at once, on 1.0.4's layout list, not for one button.
     - **Seen, for 1.0.4's list and not for now:** the stick's question opens with the border on «نعم» in both bodies. Where the body says every phone's pairing goes, ruling 759's rule (a screen that warns does not start on «نعم») would put it on «لا». The stick is itself a deliberate act and a held Enter does not answer, so it does not hold D10.
798. **Point 2: now, as ruling 754 did.** «أدخل الرقم السري لفتح شاشة الإقران», since that picture is replaced anyway and the three other prompts beside it are already singular.
799. **Point 3: the words change now, on the card and in the guide; the three-second look stays as it is.** A card whose instruction fails when it is followed quickly is wrong on the day it is needed. The wait is said as a number:
     - `PinHelpNoStick`: «لم يظهر السؤال بعد دقيقة؟ أخرج الفلاش وركّبه بعد خمس ثوانٍ، أو جرّب فلاشاً آخر.»
     - `PinHelpNoName`: «ليس في الفلاش مجلد بهذا الاسم. تأكّد من الاسم، وأن المجلد ليس داخل مجلد آخر، ثم أخرجه وركّبه بعد خمس ثوانٍ.» Its opening is shortened so that the line is no longer than today's.
     - `PinHelpFound`: «الفلاش جاهز. أخرجه وركّبه بعد خمس ثوانٍ ليظهر السؤال.»
     - Subject to the glossary lint; the fit test holds each on one line at x-large 720p, and if the second does not fit it comes back, not wrapped. The guide's sentences take the same five seconds. Making the question appear without taking the stick out, once the card has seen the folder, is a 1.0.4 item.

### 2026-12-20 — The reconciliation of 1.0.3 (ruling 541): what holds, in what order, who builds

800. **Read: `RECON-103.md` whole. Checked myself on `l103-last`:** the launcher and `tools/update` are byte for byte 1.0.2's; nothing under `app/` reads the update controller's `noticeChanged`; no workflow names `timedate`; the page's banner says «اضغط لاقتراح وقت هذا الجوال» and its tap only opens the tab. The report is right on all four.
     - **My share of the miss:** ruling 719's merge order listed the branches that existed and so left out what ruling 533 had assigned and nobody had started (the launcher items, lane W, plan B's wall row); and ruling 718 said ci "opens that dialog already", which nobody had checked. The same fault as ruling 537, one release later; ruling 541's step is what found it.
801. **What holds 1.0.3. "At least these": the list is not final until ruling 806's pass is done.**
     - **UX-D1,** with ruling 535's settings toasts.
     - **UX-D8:** the wall's row for the notice after an update or a rollback (plan B's B4, rulings 569 and 570).
     - **The exit codes with the event table (ruling 448), then the package rules (rulings 446 and 447).** Ruling 532 made them part of the gate, ruling 451 says why (what is not in 1.0.3's installer never reaches a wall that updates by itself), and nothing but time speaks for moving them. No date was given. They hold, so ruling 536's sentence stays as written and becomes true, and the handover page still names 1.0.3 as the first release advised for a mosque. If either of the two is ever proposed for 1.0.4, that is a question to the owner, not a ruling.
     - **The ci step for `control.exe timedate.cpl` above the wall,** as the proof of UX-D5 (rulings 379 and 533).
     - **UX-C16,** not as a Minor that rides: ruling 697's sentence, written by 1.0.3, promises what the tap does not do, and a sentence 1.0.3 made untrue does not ship (rulings 726, 787). The tap opens the settings tab with the time card in view and its button focused, and the banner reads «وقت الشاشة غير مؤكد. اضغط هنا لفتح «ضبط الوقت».» The tap does not send a proposal by itself.
802. **What does not hold, each with its line in the table now.**
     - **UX-D6:** its remainder is jump detection, moved to 1.0.4 by rulings 377 and 601; that is "named by a ruling" in ruling 592's sense. The row says built in part, the rest 1.0.4, `RESIDUAL-RISKS` as it stands.
     - **UX-D9 part two:** to 1.0.4, formally, by ruling 646. Its fit test stays on `l103-d9b` and runs when a runner is free; it is no part of the gate. The `RESIDUAL-RISKS` line of ruling 646 stays.
     - **UX-B7 with UX-D25 (the splash's words):** Minor rows, but they travel only by the installer, so they are built in 1.0.3, last in the launcher lane. If they are the only thing not accepted when everything in ruling 801 is green, they do not move by themselves: it comes to me once, because ruling 536's "splash words" and the handover page change with it.
     - **UX-D11, D14, D15, D22, UX-B4, UX-B6:** ruling 532's rule, they ride if green and move with a table line if not. D11 is first among them, since D1 now shows the "reinstall" hint on surfaces that used to hide it.
803. **Lanes, three builders at most (ruling 533). All of it branches after `l103-p3m` and `l103-last` have landed; nothing here holds those two.**
     - **Lane W, one branch (`l103-d1` goes on as it):** builder (sonnet/high) continued, reviewer (sonnet/high). Order: D1, D11, D14, D15, D22, UX-B4. D1's builder has the contact-line rules by number: 535's split (what the operator can fix alone stays title-only, listed by the builder and agreed by the reviewer), 651, 753 with 761 and 779. Every changed picture to me, once, after D1 and again at the lane's end.
     - **The launcher lane, one branch per item, each on top of the last:** the exit codes with the event table (builder, sonnet/high; the critical-reviewer's verdict; rulings 448 and 450), then strictly after it the package rules (critical-builder, opus/medium; critical-reviewer; the plan of ruling 446 is approved and needs no new one), then the splash. Each merges only on START GATES: MEASURED, PASS, and the acceptance job is where the new launcher is proven (ruling 451).
     - **The third builder (sonnet/high; reviewer sonnet/high), one branch:** D8's wall row with plan B's test 15 (20 px at 720p in the crowded case), every PNG to me; then UX-B6 on the same row as a separate commit that can be dropped without touching D8. After it, on their own small branch: C16 (the page, with its browser test) and the `timedate` step (workflow only; if the runner cannot show which window is in front, it comes back with what it can prove).
     - **One writer per file stands (rulings 571 and 635):** before D8's builder starts, the coordinator reads the exit-codes plan's file list; if `integration.cpp` or `update_controller` is in it, D8's one connect is placed by whoever holds that file, and the row itself is built meanwhile.
804. **Plans to me before any code, each short:** the splash's words (the sentences, how Arabic is drawn into a picture at build time, what the screen says during the 300 seconds; drafted by the critical-builder while the exit codes are built); UX-B6's sentence and which row wins when two are due; UX-D22's key and how it sits with ruling 701's key rules. Everything else here is specified by its ruling, plan or table row.
805. **Order of landing:** lane W's D1 and D8's row as soon as each is green, in either order; the exit codes; the package rules; C16 with the ci step; the splash; the riders as they come. Then ruling 719's last step: one full run on `rebuild` and the nightly rehearsal, and the gate list is read with ruling 806's result beside it.
806. **The reconciliation is finished before the gate is read.** A runner (haiku/medium) lists what the report left: the 65 or so unchecked "1.0.3" mentions after ruling 532, each with its closing commit or "none"; a reviewer (sonnet/high) checks every "none" and a tenth of the rest; and the guide, the card, the handover page, the release notes and `FINAL-TABLE` are read against the screens as ruling 536 asks. The table's status column is brought up to date in the same pass. Anything new that is a Major or touches the launcher comes to me; the rest follows ruling 532's rule.

### 2026-12-20 — Three small points left by the reconciliation

807. **Ruling 549's "one owner": the comment is what is wrong, and one read moves.** Read on `l103-last`. Ruling 549 owns the level (Trusted, Zone, Doubt, Unset); asking whether one bit is set, to know which warning to speak of, is not deriving the level, and the settings need it because Doubt and the zone bit can stand together and the zone step is chosen by the bit. So `settings_model.cpp:379,593,616` stay. `settings_overlay.cpp:124` asks "is it Unset" by the bit: that one takes `trustOf()`. The comment at `time_source.h:18-19` gains the sentence that a screen may read a single bit to choose its words and never to decide a level. Both in lane W, which holds those files.
808. **Ruling 545's "what the page says on a small offset": closed by ruling 791.** The sentence is true at any offset, and the page does not need `offsetMs` for it.
809. **Ruling 593's check: now, in its smallest form, not 1.0.5.** `settings_model.cpp` is on the allowed list and lane W is writing in it this week. Beside each listed file `hygiene.sh` gets the number of direct reads allowed in it, and fails on more. Runner-sized, with lane W's reviewer reading the diff. The check by line or by call site goes to 1.0.5 with the other architecture checks.
     - **Noted as settled, as the coordinator reports:** 561, 593's list, 601, 732's point 6, 747 and 795; no new Major and nothing new in the launcher beyond ruling 801. The document steps that remain (handover, `FINAL-TABLE`'s 1.0.3 section, release notes with 733 and 659, the guide's lines 113 and 337, the table's column, 732 point 4's line) are gate steps on `docs-103b` and are read when the gate list is read.

854. **Lane J (jump detection and items 69, 70, 71, 72, 74): the judge's merged plan is APPROVED WITH CHANGES.** Read: the judgement in full, draft B's case table, rulings 591, 601, 613, 732 and M-G5-PLAN's Phase 5 in their own words, and the code the design rests on (`core/time/time_source.cpp:48-57`, `:118-132`, `:176-182`; `app/wall/wall_controller.cpp:118`): the cites hold. Base B with A's grafts stands.
    - **D1: silent absorption on a tied wall, with evidence; Doubt when a suspend was seen and the step is backward.** Ruling 591 is the later ruling and governs ("not Windows' clock being set, by a person or by the internet time service"); M-G5 Phase 5's "marks the correction unconfirmed" is superseded by it. Two conditions. (i) The life of `S` is written down and tested in both orders: set by the suspend and the resume events, cleared only after the first pair after the resume has been judged; a first reading after a resume that arrives before the event is judged by the tick comparison alone, and a backward step with `Δb − Δm ≥ 2 min` is a suspend whatever `S` says. (ii) The operator who is in «الوقت» when the step is absorbed must not see "nothing happened": the plan says what that screen shows then (Windows' time beside the wall's, with «وقت ويندوز صحيح») and a test pins it.
    - **D2: 10 minutes for a plain wall.** Steps of 2 to 10 minutes are logged only.
    - **D3: the "time before" line is not built.** 1.0.5 list.
    - **D4: the creep accumulator is dropped.** With D2 it leaves one case, named in RESIDUAL-RISKS: repeated steps each under 10 minutes never ask and still move the stamp.
    - **D5: Phase 5's automatic retirement (R3) is out of 1.0.4,** on the 1.0.5 list. The drift a tied wall keeps after absorbing a time-service step gets its line, with the cure by hand («وقت ويندوز صحيح»).
    - **D6: `ClockHold::Jumped` is not built in J.** Draft B's row 19 (a forward jump into 02:00–03:30 holds the scheduled apply) therefore ends as a named line, not green. Whether Doubt within the run should hold a scheduled restart is one question U's plan must answer; it is not an order to build.
    - **D7: `prayer.reason` is ruling 695's field.** Confirmed, with `dashboard.countdown`; no trust field on the wire; v stays 1; schema, mock wall, examples and vectors in one commit.
    - **D8: the first-run rule of ruling 732 stands.** A PC that has saved nothing writes nothing because of a jump; its Doubt lives in memory until the hourly flush. "On disk at once" is for a wall that has a `time.json`. One test for each, and a RESIDUAL-RISKS line for the power cut inside that hour (the wall then follows Windows, as 1.0.3).
    - **D9: accepted.** Item 74 lands after lane K's 720p fit and with S1's goldens.
    - **Added by me, as conditions:**
      - **A row the table lacks: leaving Unset.** When the earlier reading of the pair was before the build, a forward step (the time service at boot on a PC with a dead battery, or the operator's own repair) is not judged on a plain wall: the result is exactly 1.0.3's. Otherwise such a PC is asked at every start. Test, and the row in the table.
      - **Rollback:** what 1.0.4 writes after a jump (the absorbed tie, `unconfirmed`) is read by 1.0.3's reader too, not only by the 1.0.2 fixture, and neither shows a silent wrong time.
      - **Phase 0 is its own ci job,** not steps inside `windows`: it proves the set held before it judges, reports NOT MEASURED otherwise, restores the clock and the time service in `finally`, and never runs in the rehearsal (259).
      - **The case table** is rewritten for the merged rules (rows 3, 8, 9, 12, 19, 25 change) and every row ends green or named (592). The merged plan with this ruling's changes is saved as `docs/rebuild/phase8/M-J-PLAN.md`, the judgement beside it, before Phase 1's code.
    - **What holds 1.0.4: Phases 1 and 2** (the silent path's second evidence is the power event, which is Phase 2). Phases 3 and 4 ride. Phase 1 does not wait for a real PC; the record says the sleep evidence is not from ci. O1 is written in the handover as an offer to the owner, not asked now. O2 comes through S1's sentence table.
    - **Tiers.** Phases 0 and 1: one critical-builder (opus/medium), the drafter of B continued, and the critical-reviewer. Phase 2: critical-builder for the power events and the integration, builder (sonnet/high) for the selector in settings. Phase 3: critical-builder for server and schema, builder for the page, the critical-reviewer reads the vectors. Phase 4: builder and reviewer (sonnet/high).
    - **First build step,** on `l104-j`, when one of wave 2's three workers has returned (the cap of 533): Phase 0's probe and job, and Phase 1's tests alone in a first commit, red and named in its message; then the code. It returns to me only on a row that cannot end green or named, or a departure from this.
    - **The aside:** the M1 table's reviewer goes ahead; rows are moved between lanes when the reviewed table is here.
855. **Lane U's plan (rows 54, 55, 39, 38, 57, 56, 58, M7): APPROVED WITH CHANGES.** Read in full (sections 0 to 13). Format 1 kept and keys only added, the migration erring only towards "no grace", the request consumed in the same durable save before exit 75, and no launcher source: all accepted as written.
    - **Q1: no time limit on a saved request.** It ends as the plan says (applied, its version no longer staged, any apply result, a worse hold). A restored request passes every check a fresh one passes (the filter of row 54, the hold, the quiet moment); a test says so.
    - **Q2: confirmed** (751): a request told under "lost at restart" dies at the restart unless the clock comes back clean.
    - **Q3: filter only.** The app gains no write path into `staging\`; the launcher discards it.
    - **Q4: no.** While a request stands for V an automatic check does not replace V, even by a newer version; «افحص الآن» may, and the request then drops with its log line.
    - **Q5: yes.** A stick's «نعم» to a version older than the staged one (and newer than the installed) is the person's act; the request then names the stick's version.
    - **Q6: the direction is the code's and LATER-104's:** a row added above pulls the list back, and that is the defect. LIST-104 row 38 is corrected.
    - **Q7: `update.install` only.**
    - **Q8: the sentences** (lint has the last word, 775; pictures at the three sizes to me):
      - settings, the reason line under «…جاهز، لكنه لا يُثبَّت وحده»: «فُتح التطبيق بغير اختصاره، فلا يُثبَّت التحديث. أغلق التطبيق وافتحه من اختصاره.»
      - the stick's toast: «لا يُثبَّت التحديث حتى يُفتح التطبيق من اختصاره. يمكن إخراج الفلاش الآن.» The proposal's «يُثبَّت عند فتح التطبيق» is refused: it installs at a quiet time after that, not at the opening.
      - `usbUpdateBody` is covered: in such a process the promise clause becomes «يُجهَّز التحديث الآن، ولا يُثبَّت حتى يُفتح التطبيق من اختصاره.» and the rest of the body stands.
      - beside another wall: «التحديث غير مُعدّ على هذا الجهاز» stays in 1.0.4; its true reason is a 1.0.5 line.
    - **Q9: (a) only.** An earlier «لا» is not remembered; no new ini key.
    - **Q10: confirmed.** The check is against the signed manifest of the kept package, never against `staging.txt` alone. Condition: `verifyManifestOnly` is the same code as checks 1 to 6 of the full verification (one function the full path calls), not a copy, and the critical-reviewer says so.
    - **854's D6, decided here so that U does not wait:** Doubt within the run does not hold a scheduled restart, in 1.0.4 as in 1.0.3. A wall nobody answers would otherwise never update. Draft B's row 19 is the named line in RESIDUAL-RISKS: after a jump of 10 minutes or more on a plain wall, the night's restart may come at a wrong hour, once.
    - **Changes to the order and tiers.** One critical-builder (opus/medium), the plan's author continued, takes U2, U3, U4, U5, U6, U7 in that order on `l104-u`; the critical-reviewer reads each commit, U2 and U3 before anything that rides. U1 (rows 39 and 38) is the settings list's scrolling: builder (sonnet/high), and the critical-reviewer reads row 39's test and change. Not two critical-builders.
    - **Holding: 54, 55, 39.** 38, 57, 56, 58 and M7 ride; 56 is the first to go to 1.0.5 if its tests are not all green, with RESIDUAL-RISKS:91–92 kept open as they stand. M7's interactive check goes on the owner's real-device list in the handover.
    - **First build step:** U2, its red tests alone in a first commit, when a builder slot frees. Slots are given in this order: J, U2 and U3, S1, S2, U1. It returns to me on a failed migration case, a departure from the plan, or a sentence.
856. **M1's rows (the UX-AUDIT table's 1.0.4 rows) are split; ruling 853 point 3's "M1's rows: lane K" is replaced by this.** The reviewed table is accepted with the reviewer's corrections: 30 open, D16 done in 1.0.3, the three Majors open and all in `M-G2-PLAN.md`.
    - **K (the wall's layout): B8, B9, B10 (holding), B13, B15, B16, D20, and D19 and D21 riding with K's colour work** (one writer for the tokens). With 853's rows 16, 18, 20, 22–26.
    - **S1 (sentences, in its table to me): A9, A13, A14, B12, B18's words, D17, D24.** A10's sentence too (the installer's `TXT_*` are S1's); U builds A10's box.
    - **S2: C13, C14.**
    - **W: C5 (= row 53), C17, C18, C19.**
    - **U: A1 (the guide inside the installer), A10, A11 (= M7), all riding,** after U7, same critical-builder (the installer).
    - **D: D9 part two (row 32); and A12 and A6 after the keys** (a first-run mosque name needs the Arabic keys the app draws). They ride; A12 needs its step on paper and its sentence to me first.
    - **J: D6 (row 68).**
    - **To 1.0.5, one line each in the table:** A7 (with 844's shared click guard), A8 (the small text size is app-wide), D23 (needs a measured viewport design), B18's size part.
    - **K's plan is `M-G2-PLAN.md` with an addendum, not a new plan.** The addendum, to me before any build, says: (a) what 1.0.3 changed under the plan (the widened shared warning row of 2095cbb and 3722838, the notice row of UX-D8, the security-file band) and the plan's `cases()` with the predicate `restoreWarning || updateNotice || securityFile`; (b) B13's label colour, one answer, with the contrast figure of the label itself and not of the next cell; (c) the plan's line numbers on the 1.0.4 tree; (d) the pictures by name. B10's named residual (dates at 1.2–1.3 % in the event-today-with-warnings corner, R4) stays as the plan has it and goes to RESIDUAL-RISKS with the code. B16 changes which prayer the wall names: the critical-reviewer reads that commit.
    - **Tiers:** as 853 for each lane. The addendum: K's builder (sonnet/high), read by a reviewer (sonnet/high) against the tree before it comes to me. The owner's picture answers (385: Q1, Q4, Q5) stay for after K builds.
    - **S2's sentence table waits for S1's:** the two share strings (S2's section L, G48's phone half, the installer's words), and one ruling covers both. Nothing of S2 is built before it.
857. **Lane U, the migration of a 1.0.3 ledger: the stricter rule is confirmed; ruling 855's acceptance of the plan's rule ("take `version` as the stamp's version") is withdrawn on the failed case.** A 1.0.3 ledger's stamp is kept only if `version` equals the version staged on the disk when the app starts; otherwise the stamp is dropped. It errs only towards no grace, and the case it can matter in is narrow (a 1.0.4 installer over a 1.0.3 wall with a version staged, or a rollback).
    - Two conditions, both for the critical-reviewer's read of U2 with U3: (a) a dropped stamp is not a lost one for good: the same version staged again then takes a new stamp from that moment (ruling 659's "a stamp is never replaced by a worse one" is not broken, since none exists), with a test; (b) the two existing tests that were changed (`stagedAgainTheLedgerOnlyGetsBetter`, `aRolledBackWallReadsTheLedger`) assert no less than before, keys only added, and `anotherVersionGetsItsOwnStamp` is unchanged and green.
    - `armStagedUpdate` writing no marker for a refused version, and the once-per-run log line, are within the plan. U3 proceeds. The idle slot for K's addendum: yes.
858. **The sentence tables of S1 (165 rows) and S2 (62 rows): APPROVED WITH CHANGES.** I read every N row of both, S2's section L and its questions, and S1's notes; the M rows are the lint's (775) and I did not read them one by one: each lane's reviewer reads them against the glossary. The lint has the last word on every text below.
    - **(1) UX-B12: rulings 85, 155 and 817 are not reversed. The wall keeps «F3».** A keyboard is what a wall has, the card and the guide teach «F3 ثم «الوقت»», and «افتح «الإعدادات»» tells a keyboard user nothing he can press. The mouse route is the «القائمة» button itself, which lane K makes plainer (B15, D20). So: rows 10.7, 10.8, 10.9, 10.10, 10.11 keep their 1.0.3 text; 10.1 with 5.21 becomes «الاستعادة لم تكتمل. أعدها من الإعدادات (F3) وسيزول التنبيه بنجاحها»; 10.3 becomes «أوقات الصلاة غير متاحة في هذا الموقع. غيّر الموقع من الإعدادات (F3)»; and 10.6 (UX-A13), the one line every new wall shows, names both: «موقع افتراضي — لضبط موقع مسجدك افتح «القائمة» ثم «الإعدادات» أو اضغط F3». UX-B12 is closed by that line and K's two rows.
    - **(2) Ruling 812's second condition and 847's case: option A, with my sentence; this closes the condition.** The 46 entries are accepted as damaged or missing app files on the S1 reviewer's confirmation of the table. The four `*.read_failed` entries (2012, 4107, 5002, 5011) and `legacy_import.city_table` take: «قد يكون الملف مشغولاً. أعد تشغيل التطبيق، وإن تكرّر ذلك فأعد تثبيته بأحدث ملف تثبيت. إعداداتك لا تُمحى.» The proposal's «انتظر دقيقة ثم حاول مرة أخرى» is refused: these files are read at a start and the person has nothing to try again with. Option B (returning `storage.transient`) is a 1.0.5 line.
    - **(3) UX-A9: «مئذنة» inside Arabic sentences, and the Latin name once where the person must find it.** 14.2, 14.3, 14.4 as proposed, with «افتح «القائمة» ثم «إقران الجوال»» quoted in 14.2 (rule 738; its test changes in the same commit). 14.7: «هل تريد إزالة مئذنة (Mithnah) من هذا الجهاز؟» and the rest as it is. 14.8 (TXT_DONE): «تم تثبيت مئذنة (Mithnah). يبدأ التطبيق الآن، وقد تظهر شاشته بعد بضع ثوانٍ.» An Arabic name for the shortcut is a 1.0.5 question.
    - **(4) Row 72: one sentence for every Unset state:** «التاريخ المعروض قديم أو غير صحيح. أوقات الصلاة تظهر بعد ضبط وقت الجهاز.» It is true in all of them, so lane J's selector for row 72 (854) is not built.
    - **(5) Row 12:** past forms keep the shadda («تغيّرت», as «تعذّر» and «تكرّر»); «يتغير» is the glossary's listed exception. The lint gets that one line. **6.8 is taken** (the minutes agree with their number, with «حاول مرة أخرى»), on the same helper as G48's days. `defaultCustomSource` already stored keeps its old word; no migration. The four fit risks (pairing step 1, «إيقاف التطبيق», the place card's zone line, the wall lines of (1)) are shown to me as pictures at 1280x720 x-large.
    - **(6) S1's other N rows:** 1.8, 1.17, 5.34, 5.35, 5.36, 13.2, 13.3, 13.4, 13.11, 13.22, 13.24–13.29, 13.30, 13.31, 13.32, 13.33, 13.34 as proposed. 13.15: «افتح «القائمة» ثم «إقران الجوال»، وأقرن الجوال من جديد.» 5.37: «النسخ الاحتياطي للإعدادات معطّل. فعّله أعلاه ليعمل الزران التاليان.» The verb is «أقرن» with its hamza everywhere (L16).
    - **(7) S2:** A15, B5 (the long form), C1 («أوقات الصلاة اليوم»), D3, F5, F14 («إلغاء إقران هذا الجوال») and F15 as proposed; if F14 or F15 does not fit at 320 px and 200 %, the bare «إلغاء الإقران» is taken without coming back. F11: «وصل اقتراح الوقت إلى الشاشة. اطلب من القائم على الشاشة أن يوافق عليه.» (the lint's phrase, without «على الشاشة» twice; this amends 791's words). F16's reading is right and its sentence stands; the element and its rule are lane W's, and it rides. Q6: the one word, and the pattern accepts both shapes. Q11: the examples' `messageAr` are swept. Q12: device names in test data stay. Q13: A13 and A14 stay mechanical. The README's stale labels (84, 100, 263) change in the commit that changes the label.
    - **(8) Shared strings and owners.** The wall says what the phone says: RevokeDone is «أُلغي إقران الجوال «%1»» and S2's L3 cell is edited to it. The installer's «ربط» and «الهاتف» are S1's (`TXT_*`); OPS:19, the card and the guide that quote «ربط» and «اسم هذا الهاتف» (848) are S3's and land before the gate. G48: one formatter in core with its vectors (S1, the pattern of ruling 404), and the page's half against the same vectors (S2).
    - **(9) Build order.** One branch `l104-words`. First commit, by S1's builder: the tied strings of both sides together (L1 with its test, L3, L4, L15, L16) and the day-count vectors. Then S1 by screen: the errors catalogue with (2) first (it holds), then settings, help, pairing, onboarding, the wall, the installer, the formatter and the minutes. S2 starts from the first commit, on the page, protocol, examples and README. The goldens are regenerated once, after the last word commit of both (424); I look at the pictures of the N rows and the fit risks only. S3 follows, then the lint's switch to failing.
    - **Tiers:** builder and reviewer (sonnet/high) for each; no critical tier (the security messages' words are decided here). Slots as 855: J, U, then S1, S2.
859. **Lane J's Phases 0 and 1 as built, lane K's addendum, and lane U4.**
    - **A. Lane J: decisions 1, 2, 4 and 5 confirmed; 3 confirmed on a condition; 6 changed.**
      - (1) Leaving Unset is not a jump on a tied wall either. (2) `powerEvent(Suspend|Resume)` and `FakeClock::sleepMs` are the names. (4) The rewritten tests stand if the critical-reviewer finds that each asserts no less than before and that the removed test's true half lives in its replacement. (5) The fix for a jump before `time.json` is read is the judgement's own test and is in scope.
      - (3) `Clock::judgesJumps()` false in the soak's scaled clock, the test host's shifted clock and the app test fixtures: accepted for Phase 1. Condition: one test pins that the clock the shipped app builds judges jumps, and that the app's options default to on; Phase 2 turns it on in the app tests that move the clock on purpose, and the list of fixtures still off at the gate is written in the record.
      - (6) **NOT MEASURED does not fail the job.** It is 580's pattern: the job prints its verdict line and exits 0 on NOT MEASURED, fails on MEASURED FAIL, and the release check requires one MEASURED PASS on the SHA of record. If no run can ever hold a set, that comes to me with the log, and the evidence is then the fake-clock tests and the real PC, said so in the record.
      - The eight named rows (8, 19, 21–24, 27, 28) land in RESIDUAL-RISKS with the code (781), row 19 in the words of 855. Phase 2 starts when the critical-reviewer accepts Phase 1; without the selector of row 72 (858 point 4).
    - **B. Lane K: the addendum is APPROVED WITH CHANGES; the builder applies all 15 of the review's corrections, and the reviewer confirms the five medium ones.**
      - (1) **Label: `accentBrightText` in the four looks.** The dip under a lattice line (4.15–4.29) is a named residual. I look at the four pictures; if the label and the next prayer's name read as one block, the label takes `textSecondary` (5.09 / 7.03 / 4.83 / 4.62) without another ruling.
      - (2) **Row 24: the time's row above the shared notice row** (834). It amends the "topmost" of `wall_layout.h:40` and plan D6, not ruling 110. The tests of the review's list change in the same commit; the three pictures come to me.
      - (3) **Row 20: B, and A as a test.** The toast keeps clear of the «القائمة» pill (width cap and left limit), and a test at every text size holds its top at or below the next block's bottom. The shell takes these through an interface of its own that the wall fills; no include of the wall from the shell. That the toast lies over the strip and the prayer cells for its seconds is accepted and named. Row 20 rides: if the interface is more than a small change, it goes to 1.0.5 with its line.
      - (4) **Tiers: ruling 388 stands for Phases 2A and 3:** critical-builder (opus/medium), a fresh critical-reviewer for Phase 3, because one allocator defect makes every wall unreadable and B8–B10 hold the release. 1C and 2C: builder (sonnet/high), not haiku. The rest of K: builder and reviewer (sonnet/high); the critical-reviewer reads B16.
      - (5) **Merge gate: ruling 385 is amended.** `l104-k` merges into `l104-int` with the plan's recommended defaults, on the owner's later word that nothing waits for a per-step answer. Q1, Q4 and Q5 go into the handover with their pictures as an offer; a different answer is a later change, not a hold.
      - (6) **The two deviations are accepted** (one `goldenSize`; 12/24 h not a `cases()` bit).
      - **Order.** Phase 2A starts now on `l104-k` from `l104-int` when a critical-builder is free; 1C and 2C beside it. K's rows in `settings_overlay.cpp` (16, 18) wait for U1's merge; its rows in `place_card.cpp` and `wall_strings.cpp` (22, the lines of 858 point 1) wait for `l104-words`; K rebases, then those rows. Row 26: the kit's buttons in K; `usb_prompt`'s own buttons go to lane C after it. The wall's goldens are regenerated once, when K's Majors and the words are both on `l104-int`; lanes C and D regenerate their own screens later.
    - **C. Lane U4 (row 57): the four points.**
      - (1) Yes, that is Q4: «افحص الآن» is the person's act, the new version takes a request by the existing rule and installs at the next quiet moment.
      - (2) Accepted: the re-read of `staging\` before any arming, scheduled too; a tick that finds it changed arms nothing.
      - (3) Accepted: a request with no version is dropped by the next staging. Condition: after the drop the settings show the button again and no line says an install was asked; a test.
      - (4) RESIDUAL-RISKS:92 is written in U8 by U's builder, who has the facts, in the form «يُغلق عند صدور 1.0.4» until the release (852's pattern closes it then); the critical-reviewer reads it for truth and the lint for words. U5 proceeds.
860. **Lane K, the builder's five calls.** (1) Yes: D21's tab bar as phase 2D', after U1. (2) Yes: D19 and row 26 as phase 2D; the settings suite's pictures are regenerated once more when lanes C and D land, and I look only at the last set. (3) Yes, this amends 859 B2's "same commit": the layout swap with its three tests in 2A, the painter's order with `test_wall_readable.cpp:293-296` in Phase 3, on the condition that between the two no picture of a wall with both rows is committed as a golden. (4) The name is the 2G builder's; the wall's implementer reaches the shell through the integration that already knows both, never by an include of `wall/*` in the shell. (5) 1280x720, as the reviewer says: where the three rows are tightest, and the size 834 looked at.
861. **Lane U5 (row 56), the six departures.** (1) Yes: «افحص الآن» under a clock not held saves its request too; it is the same request as 859 C1's. (2) Yes: every launcher result ends the request, Postponed and the no-change return included (855 Q1). (3) No: when a result ends a request one line is written, `operator request ended result=<the result>`, so that support can tell why an asked install did not come; with its test. (4) Accepted: the filter's own line (`staged X not offered`) already says why, once per run. (5) Accepted: rows of one test. (6) Accepted: a failed `armStagedUpdate` after the consuming save loses the request at a restart; it errs towards no install and needs no risk line. U6 follows when the slot returns. B is noted: J's fix round is under 859 A(3) and A(6), and row 26 ends green or named, not claimed.
    - **Addition to 861 (C), lane S1's M5: option (a).** A sentence that almost never shows is not worth its row. The second signal is added in 1.0.4: the parse fails as unterminated input at the end of the buffer, and the buffer opens with `{` and the `"config"` member; then it is ImportCutShort. Tests on real exports cut at 30, 60 and 90 %, on a whole export with one byte spoiled in the middle (still «ليس نسخة احتياطية صالحة»), and on a foreign JSON file cut short (not ImportCutShort). No new sentence. It rides: if those tests are not green in one round, M5 stays as built and gets its 1.0.5 line.
862. **Lane U6 with U5: build the fix.** While `installsHere()` is false, `takeArm` takes no request and saves none, by any path (the stick's «نعم», «افحص الآن», install-now from a stale screen). An install must never come at the opening, nor on a text nobody read under an unset clock (700, 751). The red test as proposed, plus one: a request already saved by a process that could install is not touched by a later process that cannot. The staged version stays and installs by the scheduled rules once the app runs under its launcher, which is what the three sentences of 855 Q8 say. The two NotHere bodies are read whole by me in the pictures at three sizes; the dropped clock variants and «تقريباً» are right. U7 proceeds.
863. **Lane U, the installer's two rows of 856.**
    - **A10: confirmed.** `l104-words` merges into `l104-int` first; then, inside `${IfNot} ${Silent}`, the box with `TXT_DONE` and only after its OK the launcher's `Exec`. The static order test red first; a silent install shows no box and starts as today.
    - **A1: option (b), the card only, in 1.0.4; the guide as a rendered page is 1.0.5.** No converter is added to the build for a riding row. The installer puts `card-ar.html` (the file the release already publishes) in `$INSTDIR\docs` and one Start-menu shortcut to it beside the app's, named «بطاقة مئذنة للطباعة»; the raw `.md` is not installed, an operator cannot read it. The uninstaller removes both. UX-A1's row stays open with one line: the full guide inside the installer, 1.0.5.
    - **Lines lane U may touch in `mithnah.nsi` for these two:** the end of the install section from the launcher's `Exec` (A10); one `File` and one `CreateShortCut` beside the existing ones in the install section and their two removals in the uninstall section (A1); no `TXT_*` define other than using `TXT_DONE` and one new define for the shortcut's name, added at the end of the block so that it cannot collide with S1's edits. Plus `check_stage.py`'s entry and the lifecycle script's checks that the card is there after an install and gone after an uninstall.
    - Tier and review as lane U: the same critical-builder, the critical-reviewer reads the diff. Both ride.
864. **Lane K, Phase 2A: neither departure is accepted as named; B15's reservation yields first.** B15 is a riding Minor; R1 (the clock keeps 150 at the default size) and R3 (a wall with no warning never hides the upcoming strip) are the approved plan's rules under the three Majors that hold the release. A rider does not move a holder's rule.
    - **The change:** the room kept for the «القائمة» pill is the first thing the ladder gives up, before any stage that shrinks the clock, lets the times yield or hides the strip. Where it is given up the pill lies over the corner as in 1.0.3. After the change the counts are the ones before B15 (clock under 150: 528 cases; times yielding: 240), the 36 cases of the banner-with-three-rows family keep 150, and the 16:9 wall at «كبير جداً» with a banner and no warning keeps its strip; the two named tests become tests of exactly that, and one more says on which walls the pill is given its room. If the counts do not return to those figures, it comes back to me with the table.
    - (3) The pill's mirrored rectangle stands until 1C gives `shell::menuPillRect`; 1C removes the mirror in the same commit. (4) Noted: only old `:99` goes red. (5) The deviations (`softFloorScale` as a number, stage 7 lowering the soft floors together, the three additions, the masthead's 8 px) are accepted if the critical-reviewer finds the ladder's order unchanged otherwise. (6) `sameInput` compares `eventToday` and the clock minimums: in Phase 2B, the phase that first sets `eventToday`, with a test that a strip hidden yesterday is back on its day. (7) Between 2A and Phase 3 nothing of `l104-k` merges into `l104-int`, no golden is committed, and `test_wall_overflow` may be red on `l104-k` only.
    - **R4's sentence takes the measured figures** (dates 1.76–1.81 % of the height, 1.39–1.49 % with a banner) once ci confirms the harness, in the addendum's section 6 and in the RESIDUAL-RISKS row.
    - **Order:** the free slot goes to 1C and 2C now (builder, sonnet/high; Phase 3 needs 2C's palette fields and 1C's rectangle). 2A's builder makes the change above and its critical-reviewer reads 2A. Then 2B, then Phase 3 (the same critical-builder continued, a fresh critical-reviewer), then 2D, 2D' after U1, 2G. The interim state is the reason Phase 3 is not put off behind any rider.
865. **Lane S3's sentence table (63 rows): APPROVED.** I read the five N rows, the questions and the unsure list; the 58 M rows are the lint's and the builder's diff is their check.
    - **N rows:** OPS-2, OPS-17 and CARD-7 as proposed. OPS-1 and CARD-8 (the shortcut «بطاقة مئذنة للطباعة») as proposed, landing only after lane U's A1 is on `l104-int`; if A1 does not land, both are left out. With CARD-8 the card must still print on one A4 page (`test_card`); if it does not, CARD-8 is dropped and OPS-1 carries the fact.
    - **Q1:** (a), «الدليل (`FOR-MOSQUE-OPERATORS.md`)»; the stale exemption for `CARD-AR.md:40` is removed from the glossary by lane L's builder in the commit that switches the lint. **Q2:** the proposed line. **Q3:** deleted; a guide says what its own installer says. **Q4:** the line with the five examples. **Q5:** after lane U, as above.
    - **Q6: both are drafted by S3's builder when lane U is merged, and come to me as rows** (a short addendum, not a new table): OPS:66–68 with its «لا» advice after M7, and one clause each for OPS:79 and the card's step after the «تم تثبيت مئذنة (Mithnah)…» box. The box's button is not quoted: its word is Windows' own and differs by language.
    - **Q7: agreed.** One builder (sonnet/high) applies the table mechanically, checked by its diff and the lint; a reviewer (sonnet/high) re-reads the N rows and, at the gate, every quote against the final strings and pictures (536's step, as in 1.0.3).
    - **Unsure:** U1 leave. U2: the third example is added only if M5's second signal is green (861 C); otherwise not. U3: the guide follows the wall; that the wall writes «٢ ساعة» is a wall defect of G48's family: S1 puts the countdown's hours and minutes on the same helper as the days and the lock's minutes if that is a small change, and OPS:204's quote follows; if it is not small, a 1.0.5 line. U5 and U6 are right.
    - **The lint's file list does not widen before the switch (U4).** `KEYS-PROCEDURE.md` is the owner's procedure and `DESIGN-PROMPT.md` an old brief: neither is read by an operator, and a failing lint over files no lane swept would hold the release for nothing. One 1.0.5 line: `KEYS-PROCEDURE.md` in the glossary's words; `DESIGN-PROMPT.md` is marked historical or removed.
866. **Lane U before its merge, four points.** (1) Keep: ruling 861 point 2 does not apply to a confirmation of the running version. A request that survives it can only be for a newer version staged during the trial run; ruling 689 says a confirmation ends only its own or an older version's fields, and the request still passes every check. One test names the case (`aRequestForTheNextVersionOutlivesTheConfirmationOfTheRunningOne`). (2) Recorded, amending 863: the card is not in `check_stage.py`, because the staged tree feeds the update packages; the installer's own failure on a missing card is the guard; an online update never refreshes the card, which the guide's sentence about the shortcut must not contradict (it says "after an install"). The two `docs` directory lines are accepted. (3) Noted as a comment in the code; no change. (4) At the release, by 852's pattern.
    - **Merge order into `l104-int`:** `l104-u1`, then `l104-words` (S1 with S2 on it), then `l104-u`, each on its green ci and its reviewer's word, with one ci run on `l104-int` after the third. Then A10 (it needs `TXT_DONE`), S3's after-U rows to me, and lane K's rebase for its rows in `settings_overlay.cpp`, `place_card.cpp` and `wall_strings.cpp`. Lane J's branch merges when its Phase 2 is accepted, not before.
867. **Lane J Phase 2, three points.** (1) Keep: the two protocol fields stay in 1.0.4 as built (854 D7), since they are reviewed, v stays 1 and both directions of an old page or an old wall fall back. (2) Accepted: the dashboard says `clock_unset` for any Unset wall, as the 1.0.3 pair did; a wall with no data as well shows the page the clock's sentence first. (3) Accepted: the made-up Resume two minutes after a Suspend with no resume message; its window is row 24's named line.
    - **Merge:** `l104-j` merges into `l104-int` on its green ci (50708911405), after `l104-u1`, `l104-words` and `l104-u` (866), with a ci run on `l104-int` after it. RESIDUAL-RISKS ح:137 and ج:65 are brought up to 1.0.4's behaviour in that merge's docs commit, not left for Phase 4 (781: a line lands with the code that makes it true).
    - **Next for J, both riding:** what is left of Phase 3 (item 70's `countsDown()` on wall and page, if not already in), critical-builder for the server and builder for the page; then Phase 4 (item 74) after lane K's 720p fit and on the words' goldens. The power events on a real Windows and modern standby go into the handover with O1.
868. **Lane K, Phase 2A's repaint fix: keep it in 2A.** It is a cull margin, not the painter's sizing or order that 860 point 3 left to Phase 3; with it `test_wall_widget` is green and 864 point 7 needs no second exception. Phase 3 starts when the re-review approves 2A, with the same critical-builder and a fresh critical-reviewer; 2B's B16 string follows `l104-words`' merge and does not hold it.
869. **S3's rows after lane U: approved with three wordings changed.** Lint has the last word; no line moves.
    - **OPS-1 (OPS:7) and CARD-8 (CARD-AR.md:42):** as drafted; CARD-8 only if the print preview still shows one A4 page, looked at by a person.
    - **OPS:66:** «  - هذا السؤال لا يظهر إلا إذا كان إذن الجوالات غير موجود في الجهاز. فإن أعدتم التثبيت على جهاز كان الجوال يعمل معه من قبل، فلا يُسأل شيء ولا تظهر نافذة ويندوز الآتية.» («في المكان نفسه» said nothing an operator can check.) **OPS:67 and OPS:68:** as drafted. The old «يكفي أن تضغطوا لا» advice goes, as the draft says. The builder confirms on `l104-int` that an interactive reinstall with both rules present asks nothing, before applying.
    - **The done message is «رسالة», the guide's word, not «صندوق», and its first sentence is quoted whole.** OPS:79: «- **٦.** في آخر التثبيت تظهر رسالة أولها «تم تثبيت مئذنة (Mithnah).»: أغلقوها بزرها، فيبدأ التطبيق وحده.» with the rest of the line as it is. Card step 5 (`CARD-AR.md:9`, `card-ar.html:42`): «5. تظهر رسالة **«تم تثبيت مئذنة (Mithnah).»**: أغلقها بزرها، فيبدأ التطبيق: **«مرحباً بك في مئذنة»**.» If the card then spills past one page, the card's step keeps its 1.0.3 text and only the guide carries the message.
    - U2 and U3 as 865. Applied by one builder (sonnet/high) once A10 is on `l104-int`, checked by diff and lint; the gate's reviewer reads the quotes against the final installer text.
870. **How the work is run from here (the rest of 1.0.4, 1.0.5, coherence round 3). No check that protects an operator or a release gate is dropped; what goes is the repetition around them.**
    1. **Build locally before any push.** Qt 5.15.2 for Linux (gcc) on this machine, by the official installer or aqtinstall, about 1–2 GB: the owner's yes is for that download only. A builder compiles and runs the suites it touched before it pushes; a reviewer runs them instead of reading them or porting them to a harness. MinGW is not needed: ci stays the record for Windows, the launcher, the installer, acceptance and the pictures.
    2. **One builder per lane, kept alive.** Fix rounds, follow-ups and the lane's docs go to the same agent by message; a new agent only for a new lane. Briefs give paths and row numbers, not pasted plans. Three builders at once stays (533).
    3. **Tiers by area, unchanged:** critical areas (update and install, signing, auth and pairing, time and prayer, the wall's allocator) keep opus/medium builder and reviewer; the rest sonnet/high; mechanical edits and runs haiku. The main session makes an edit of a few lines itself when a reviewed table or ruling dictates it.
    4. **One review per lane, not per fix.** Non-critical: the reviewer reads the lane's whole diff once at its end, and is continued for the fix diff only. Critical: one critical-reviewer per phase, continued across its rounds; a fresh one only where a ruling asks (K's Phase 3). No second reviewer for a table the lint already checks.
    5. **The director is called at four moments only:** a phase's plan; a lane's new sentences, in one table; the gate; and a departure that changes a ruled behaviour, a holding rule, or what holds the release. Not for names, test shapes, a departure that only errs towards the safe side inside an approved plan, or anything the critical-reviewer has accepted within the plan: the coordinator decides those and writes one line. At most one director message per lane per phase, questions batched; a design meeting is one draft and its critical-reviewer, a second draft and a judge only if the first is refused. A new director is started at each release with a one-page brief; the rulings file is the memory.
    6. **ci:** one run per lane before its merge and one per merge into the integration branch; fixes are batched into a dispatch; none for docs-only commits; runs are not cancelled by a newer push on another lane. The main session does not read logs: a runner returns the failing lines only (row 65 makes them printable).
    7. **Paper:** a ruling is ten lines or fewer and lives in one file; a plan is amended in place, no addenda; one list per release; FINAL-TABLE is written once, at the gate, from that list. Pictures come to the director as one sheet of the changed screens.
    8. **Scope:** a rider that is not green after one fix round moves to the next release with its line, without a call (853 point 2 already says so); only a critical row is named first.
    - **What stays as it is, and why:** red tests first and the critical tiers (a silent wrong prayer time or a bad update cannot be recalled from an offline wall); every sentence approved before it is built (the reader is an elderly operator with no one to ask); the full gate of 536 (ci on the SHA of record, acceptance, soak, signing by the reviewed path, the published-release check, both rehearsal walls); the lint; RESIDUAL-RISKS lines landing with their code.
    - **Expected saving, an estimate and not a measurement:** rules 2 and 4 remove most agent start-ups and re-readings (roughly half of the agents of a release); rule 1 removes the compile-only rounds, each of which cost a build, a review and an hour of ci; rule 5 cuts director calls to about a third. Together about 40–50 % fewer tokens for a release of this size, most of it from rules 1, 2 and 4. For 1.0.4 the saving is smaller, since its plans are already paid for.
871. **Lane K, two departures.**
    - **Q-A: B16 and row 22's card half move to 1.0.5, with Q4's answer.** A label that still says «الصلاة القادمة» over «الشروق» fixes nothing, and the only other word is the owner's Q4 offer. 1.0.4 gets no new string; whatever 2B built for B16 that is not reachable without the string is left dormant only if no test or picture changes by it, otherwise taken out. One line in the table; Q4 stays in the handover.
    - **Q-B: accepted, the keep-clear-below interface and Test A ride to 1.0.5.** The pill half ships on one condition, since a narrower toast wraps taller and row 20's defect is a message over the time: the four-line toast at 1280x720 and 1920x1080, default and x-large, does not start higher than the next block's bottom (the figure 859 B3's facts gave for 1.0.3). A test pins it at those sizes. If it starts higher at any of them, the pill half rides to 1.0.5 too and the toast keeps its 1.0.3 width.
872. **1.0.4 is kept short: every holder is built or in K's last round, so lanes D and W ride to 1.0.5 whole, and C and T start now in a cut form.**
    - **To 1.0.5, one table line each:** lane D (rows 32–37, with A12 and A6: the keys need their layout on paper, which opens 1.0.5); lane W (rows 40, 41, 43, 44, 46–53, C17–C19, and F16's element; F16's sentence is not shipped without it); C's rows 28 and 29; T's rows 59, 60, 64, 66, 67.
    - **Now, C: rows 27 and 30 only** (the stick question opens on «لا» where pairings are lost, rule 759 already ruled; the two entries that lose their instruction under a keypad). Critical-builder (opus/medium), the critical-reviewer once at the end. No plan to me; it returns only if row 30 needs a sentence.
    - **Now, T: rows 61, 62, 63 (the measurements owed by 850 and 851) by a runner (haiku/medium), and row 65 (the failing lines printed) by a builder (sonnet/high),** since it makes rule 6 of 870 cheap. No launcher source changes (843).
    - **K's sunrise and midnight scenes and compare sheet 6: keep,** as coverage.
    - **Then:** K's merge, the goldens once, my one sheet of pictures, the lint's switch to failing, the reconciliation, the gate of 536. Nothing else comes to me before the gate unless a holder fails.
873. **1.0.4's gate batch: go, on green ci.** The six pictures of the sheet are approved (the coordinates message with the boxes below it; the default-location line with both routes; the Unset wall without the arch); K's screening is accepted, the subtitle orphan to 1.0.5.
    - **Reconciliation:** rows 14, 15, 17, 19, 23, 75 ride to 1.0.5. Critical rows: 61 and 62 to 1.0.5, RESIDUAL-RISKS row 144 already says them unmeasured; 63 closed with its record line; 74 to 1.0.5 (it rode by 854, no wrong name is known).
    - **(1) The phone's clipped labels are fixed now, one round, by S2's builder:** F6 and D1 clip at 360 px, a common phone, and they are 1.0.4's own labels. F14 and F15 are measured at 320 px with 858's fallback; E1 at 320 px and 200 % is fixed if the same rule covers it. Whatever is not green after that round ships with a RESIDUAL line and goes to lane W.
    - **(2) The guide follows the built screens.** OPS:99 stays if the update question still opens on «نعم» (the sheet shows it does). Step 7 (OPS:622–623) gains, only if the built question that removes the pairings opens on «لا»: «وإن قال السؤال إن الجوالات المقترنة تُزال أيضاً فالمحدّد من البداية «لا»: انقروا «نعم» بالفأرة، أو حرّكوا إليه بالسهم ثم اضغطوا **Enter**.» OPS:605's matching clause likewise. The gate's reviewer checks both against the picture.
    - **(3)** Yes, write them. **(4)** Row 19 is lane D's in 1.0.5. **(5)** Yes, carried unchanged. **(6)** Yes, as 1.0.5 lines; for K m3 the reviewer first confirms that no control reached that way acts without a second question, else it returns.
    - Then the order you list. I read the gate list once after the walls (851's pattern), and the tag is on the SHA of record with docs-only commits after it.
874. **The owner's decisions of 2026-12-21 on how the work is run; they replace ruling 870.** Measured: 3.3 billion cache-read tokens in eight days, about 205k re-read per call; long contexts were the cost, not agent start-ups.
    - **Agents:** at most 2 builders at once; each agent stops at 80 calls or 150k context; one review per lane and one check of its fixes; Fable is called fresh, at four moments, at most 6 times per release. No audit workflow unless the owner asks for that run.
    - **Records:** rulings of 5 lines or fewer, at most 10 per release; one list per release is the record, with no FINAL-TABLE rewrite and no addenda. **CI:** one run per lane before merge and one on the gate SHA; none for docs-only commits.
    - **Budget per release:** 250M cache-read tokens and 4,000 calls. At 70 % riders move on; at 100 % the work stops, except the gate of what is built, and the owner decides.
    - **Scope:** 1.0.5 keeps rows 61, 62 and 74 and the update-ledger items (672/689, 717). Lanes D and W and the remaining Minors wait until a real mosque has run 1.0.4. Coherence round 3 is dropped. Never cut: prayer-time vectors, red tests, update and rollback rehearsal, offline signing, settings migration tests, honest residual lines.
875. **The 1.0.4 gate: go for `4f8d413f`, once ci, the start gates, clock-set, acceptance and soak B are green.**
    - The guide's two Enter exceptions (lines 99 and 622) and a RESIDUAL-RISKS line for the installer's firewall check go in after the tag, docs only. The card's step 3 («وإن ظهر السؤال») goes to 1.0.5.
    - K m3 is closed: no control that is focused by default and out of view does harm on Enter (ruling 639 covers the single «نعم» of a trusted time); a 1.0.5 line.
876. **1.0.5 is merged into `rebuild` and not published (the owner, 2026-12-22: «ادمجها بدون نشر»).** Nothing in it is seen by an operator; it goes out with the next version that has a visible change. No tag, no version number, no soak.
    - **Row 74 closed** (7009189f). **Row 61 closed:** measured on windows-2022 (`splash-cases`, ci 50985701420). An always-on-top window stays above the splash, which never takes the front from it (0 of 349 looks); an ordinary window in front at boot was covered by it (349 of 349 looks, with a stand-in app that crashes).
    - **Row 62 stays open:** a Wine picture is not Windows 7 or 10. It needs a real PC or a virtual machine.
    - **Correction to 874:** the ledger items (672/689, 717) were already built in 1.0.4 (rows 54 to 57). The card's step 3 (ruling 875) and K m3 move to the next visible release.
877. **1.0.5 grows by what the Windows 10 and 11 trials found (2026-12-22), and is prepared for publishing.** The wall takes the front once at each full-screen start, also from a window opened in the wait (849 stands: never again while it runs, never topmost for good). After an update or a crash the taskbar had stayed over the wall (Windows 10: 5 of 5, Windows 11: 3 of 3).
    - The wall is raised first and then asks for the front (4d78780f): with the front alone it had the keyboard and stood under an open Notepad on Windows 10. The stage
      `front` on windows-2022 shows neither that nor the taskbar case on the old code: the proof is the Windows 10 trial, repeated for each change of app/shell/front.cpp.
    - Two counts: «و» stands apart from a figure and is written on to a word (GLOSSARY, G48). An empty value in the undo line is «(فارغ)».
    - The card's step 3 (875) is «وإن ظهر السؤال». A switched-off firewall rule counts as missing, for the installer and the app.
    - The soak may start beside the candidate's ci (same commit, run named by hand); the gate still needs both green.
    - Left out: Arabic buttons in the installer's boxes (RESIDUAL-RISKS).
878. **1.0.6 is the UX release (2026-12-23).** The scope sentence of 874 is lifted for the rows of its plan, on the owner's words of that day («كمل بدون توقف»); the budget and caps of 874 stand. Narrowed the same day by the owner («ركز على السعودية و بالتحديد الاحساء في الوقت الحالي ولا توسع السكوب»): only what is built or what a mosque in Al-Ahsa needs; no new item; other countries get no more work and lose nothing that works.
    - Refused by the owner, not "later": Arabic titles in the dua library. The library stays as it is.
879. **The date and time can be set at the wall** (377, Phase 6), through `saveTied`: a form with empty boxes, then the whole date and hour read back, with the focus on «رجوع». It holds for the run only while Windows is before the build. Only a trusted date is filled in.
880. **A time typed at the wall is a wall hour, as Windows' own fields are; only a phone's time is an instant.** `SavedTime` carries `typedAtWall`. When the mosque's zone changes, the hour he read stays; nothing is asked or said (598 holds). An hour the new zone skips or repeats goes to Doubt with its one question.
    - A phone's time, an accepted Windows time or a new typed time replaces it; «نعم» at the wall keeps it. A file without the field reads as not typed; 1.0.5 ignores the field.
881. **732 and 854 amended.** On a PC with no time.json only an open question is written at once. Leaving Unset is asked about when the «الوقت» tab was shown in Unset in this run; the start-up reason stands.
882. **After «لا، غير صحيحين» the view goes to the first step of that state and the focus to its control**, in place of the scroll to the last line: «اضبط التاريخ والوقت هنا», or under a zone warning the zone's step (693). The press that answered «لا» presses nothing there. 691's "first step" is the step that stands first in the state; what lies below stays marked as below.
883. **An acting key on a row out of view only scrolls to it** (875 K m3, 701). The arrows open the list of a choice row and do nothing on a switch; they still repeat on minutes.
884. **The first-run question names the city:** «هل المسجد في مدينة الهفوف؟» (174, the owner's answer). «نعم» saves the place that was asked about, whatever was stored.
    - Not built in 1.0.6: the saved message that names the setting (818); it moves to a later release.

---

## Open at the time of writing

### 2026-12-20 — UX-D1 as built: five calls

810. **Point 2, a third class "on the spot": accepted, with its rule written down.** Where the error is about what the person has just typed or chosen and the hint tells him how to put it right himself, the surface shows title and hint and no support lines: calling somebody over a mistyped coordinate is noise. So the classes are three: title only (nothing to explain), on the spot (title and hint), and the full form (title, hint, code, contact line, with rulings 651, 753 and 779). The class is chosen by the place, the builder lists every place with its class in one table in the test, and the reviewer agrees the list as ruling 535 asked. An entry that can also mean "the app is broken" is not on the spot.
811. **Point 3, the quit dialog's contact through a stored function: accepted for 1.0.3,** with a line on 1.0.5's coherence list (ruling 414's parameter). Two conditions: the function is called when the dialog opens, not kept from the start; a test changes the contact while the app runs and finds the new one in the next quit dialog.
812. **Point 5, D11's words: approved with one cut.** The last sentence goes. The surface already draws the support code and the contact line under the hint, so «تواصل مع الدعم وأعطهم رمز الدعم» says it twice, with a verb the app does not use («اتصل» is ours), and ruling 631 has one instruction in a message. The shared hint is: «ملف من ملفات التطبيق تالف. أعد تثبيت التطبيق بأحدث ملف تثبيت. إعداداتك لا تُمحى.» "The latest installer" is right, for the reason given. The three content entries as written: «اختر دعاءً آخر الآن. لإصلاحه أعد تثبيت التطبيق بأحدث ملف تثبيت.» Subject to the lint.
     - **Two things shown, not assumed:** that the installer run over an installed wall keeps the settings (the acceptance job's reinstall step, or a test named in the commit; if neither shows it, «إعداداتك لا تُمحى» is dropped); and that each of the fifty or so entries really is a damaged or missing file of the app, read entry by entry by the reviewer. An entry that is something else keeps its own hint.
813. **Point 1, no contact line under a keypad: accepted.** The same panel has «نسيت الرقم السري؟», and the card it opens carries the contact line or «اتصل بمن ثبّت الجهاز.»: the person who is locked out is one press from whom to call, which is what ruling 753 kept the line for. Without a keypad the full footer shows, as built. Ruling 753's list stands for every other surface.
814. **Point 4, the keypad's least height: not accepted on the number; it waits for the picture, with the floor said now.** The keys do not become smaller than they are in the pictures approved in ruling 797, where at x-large on 1280x720 they are already the smallest in the app (about 44 px high by my measure on the sheet; the fit test takes the real figure from those goldens and asserts it). If the message does not fit above that, the keypad does not shrink: after the «٤ إلى ٨ أرقام» line and the prompt's body, the hint gives way, and the title with the attempts left stays, since that is what the person must know before the next try. Whether those keys should be larger is 1.0.4's layout list. The picture comes with the lane's others.

### 2026-12-20 — The wall's row for the last update (UX-D8), and UX-B6 on the same row

815. **Point 1: the 24 hours count only the time in which the row is drawn; as a follow-up, and D8's row does not wait for it.** A note that ran out behind a time warning has told nobody. The row lands as built; the small input into `update_controller` is one commit after the exit codes have landed, by whoever holds that file then, with a test: a day under a time warning, then the warning ends, and the note is still due in full. It rides by ruling 532's rule and moves to 1.0.4 with a table line if it is not green at the gate; until it is in, `RESIDUAL-RISKS` says in one clause that a wall whose time is in doubt for a day does not say it was updated.
816. **Point 2: «تم تحديث التطبيق بنجاح. لا تحتاج إلى فعل شيء» from the start, not as a fallback.** A word that needs its vowels to be read has no place in a row that cannot draw them, and «تم …» is how the app already says a thing is done («تم تأكيد التاريخ والوقت»). The second stays as plan B has it; if the overflow test or the picture shows it cut at 1280x720, its shorter form is approved now: «لم ينجح التحديث، والتطبيق يعمل بالإصدار السابق. لا تحتاج إلى فعل شيء». Both subject to the lint; every PNG to me as ruling 570 says.
817. **Point 3, UX-B6: in 1.0.3 as the separate commit ruling 803 named, with these words and this order.**
     - **Sentence:** «تعذّرت قراءة ملف الأمان. اضغط F3 ثم «نسيت الرقم السري؟»، أو اتصل بالدعم.» «ملف الأمان» is the glossary's name (ruling 635f), the address is singular, and the button is quoted by its label (ruling 738): F3 then leads to the prompt that explains and to the card with the steps, so the row sends the person somewhere that helps. **Condition:** the builder confirms that in every state in which the row is shown F3 opens that prompt. If there is one where F3 opens the settings with no prompt (no PIN was ever set), the row there reads «تعذّرت قراءة ملف الأمان. اتصل بالدعم.»
     - **When:** only after ruling 665's quiet re-read has failed, so a file that is busy at start never flashes the row; gone when the store reads again; no countdown.
     - **Colour: the warning colour, not the danger colour.** Red on the wall tells the congregation that something they rely on is wrong; this is the operator's matter and the prayer times are sound. The triangle stays.
     - **Order: as proposed** (restore incomplete, security file, restore warning, rolled back, updated).
     - **Against a time warning:** the time warning keeps its place and is never pushed out by this row. Both are drawn only if both fit with plan B's 20 px at 1280x720; otherwise the time warning is drawn and this row waits, which costs it nothing since it does not run out.
     - Its pictures at the three sizes come with D8's.

### 2026-12-20 — Lane W's last three: the undo by key, a deck that comes back at start, one missing entry

818. **UX-D22: no new key.** A key combination is not something our operator finds, and a second way to undo already exists and is reached by the arrows. The toast gains a second line that names it by its label and its tab (ruling 738): «أو اختر «تراجع عن آخر تغيير» في قسم «…»», the tab's name taken from the code, not typed. The row's own behaviour is untouched. A test: with the toast showing, the row is reachable by keys alone and undoes the same change. If the line does not fit the toast at x-large on 1280x720, the row moves to 1.0.4 with its table line; nothing else is tried.
819. **UX-B4: it comes back, and gives the wall back by itself.** A deck that was open under 30 minutes before the stop reopens on its page as today, for the person who was reciting when the power blinked. But until the first key or click after that start it is not somebody's open deck: after 3 minutes with none it closes and the wall shows, the place kept as it is already stored. From the first key or click it is an ordinary open deck and nothing closes it.
     - **It does not come back at all** when the wall has a time warning to show at that start (Doubt, Zone or Unset): the wall's line is what the room must see first. The place is kept.
     - **One line on the resumed deck until the first key:** «عاد التطبيق إلى هذه الصفحة بعد إعادة التشغيل. اضغط أي زر للبقاء فيها، وإلا ظهرت أوقات الصلاة بعد ٣ دقائق.» Subject to the lint and to the glossary's names; one picture at the three sizes, to me.
     - Tests: the three cases (no key: closes at 3 minutes; a key: stays; a time warning: never opens), the minutes on the monotonic clock (ruling 621's table).
820. **`regions.read_failed`: yes, one catalogue entry with the shared hint of ruling 812,** on that ruling's condition (it is a file of the app that is damaged or missing, which the reviewer confirms for this entry too), and with a code that is free in every table that lists codes (as ruling 618 asked for 9117).

### 2026-12-20 — Lane W's words, and three questions

821. **The sentences: approved, one amended, all subject to the lint.**
     - 1 «اختر صورة شعار أخرى.»; 2 «أعد تشغيل التطبيق ثم حاول مرة أخرى.»; 3 the editor's two pairs; 4 D15's two, the wait in the first taken from core as ruling 692 has it; 5 «أو اختر «%1» في قسم «%2».»: as written.
     - **6 is amended:** «إعداداتك كما هي. حاول مرة أخرى، وإن تكرّر ذلك فأعد تشغيل التطبيق.» «ولو» is speech, not the app's register. «إعداداتك كما هي.» for the import without tables: as written.
     - **7: yes, 1.0.4's terms work,** for the hints that need new sentences and not only a word (`hijri.correction_invalid`, `security.device_limit`, `security.auth_failed`, the three `slideshow.*`, `update.no_trusted_key`), listed there by key with the note that D1 now shows them. The word-for-word moves already made stand.
822. **(a) Yes: a slideshow command from a paired phone counts as somebody being there,** the same as a key or a click at the wall, and ends ruling 819's three minutes. Only a slideshow command, not a phone that is merely connected or asks for status. A test pages from the phone and finds the deck still open after the three minutes.
823. **(b) Ratified: the count is exact.** A number that only forbids more would leave room for the next read after one is removed. Whoever removes a read lowers the number in the same commit, and the check's message says so.
824. **(c) Left for 1.0.3 as built.** Telling a backup of our own that was cut short from a file that was never one, and saying «اختر نسخة أخرى» for the first, is a 1.0.4 item with the backup's other words.

### 2026-12-20 — The package rules as built: three points

825. **U+0131: keep.** Ruling 447 asks for equality in both directions, and a name the app refuses and the launcher takes is the case it exists for. Because the same function serves the data-folder rule, one test is added before the review closes: a data folder whose path holds U+0131 inside an ordinary name (a Turkish user name) is still accepted; only a name that folds to a reserved one is refused. If the reviewer finds any real path that the change would refuse, it comes back.
826. **Signing refuses what the gate refuses: yes, now.** `sign.py` runs the same check as `--verify`'s rules before it signs and signs nothing on a refusal; 1.0.3 is signed with it. No switch turns the check off. Tests that need a signed package the rules refuse build it by their own helper with the test key, not through `sign.py`. It is signing: the critical-builder's commit, the critical-reviewer's verdict, and the key stays where it is (local, never in GitHub).
827. **`mup_tool unpack` applies the device's path rules: yes, in the same small commit.** A package that names a path outside its folder is refused whole and nothing is written, not skipped entry by entry. Tests: `../x`, an absolute path and a drive path each leave the target folder and its parent untouched.
     - Noted: the splash's plan is being drafted by the critical-builder and comes to me before any build (ruling 804).

---

### 2026-12-20 — The plan for the launcher's splash words (UX-B7 with UX-D25): verdict of record

828. **APPROVED WITH CHANGES. Read in full, sections 1 to 6 and the three questions.** The plan is sound where it matters most: it changes no wait, deadline, counter, kill or rollback; the first paint stays the wordless picture, so the start gates measure what they measured; a strip that cannot be drawn leaves the picture as it is; and the words are made in ci by the same Qt and font as the goldens and only turned into data by the launcher's build.
829. **The finding is a fault of its own and a Major: a wall that shows the Windows desktop for up to 300 seconds after a healthy app has died.** It gets its own row in the table, it is fixed in 1.0.3 in its own commit before the words, and it holds the release whatever happens to the words (question 1: yes). Critical-builder and critical-reviewer, as for everything in the launcher.
     - **With the fix, three things are pinned by tests that are red or absent today:** the splash is up in every wait, as the plan has it; no splash after an operator's quit or the installer's stop, exactly as today; and the splash never comes up over a running app.
     - **One thing the plan does not say and must:** how a technician reaches the desktop while the splash stands for ever in a crash loop. It is stated (which key, or that the window is not kept above others), shown in the acceptance job, and written into the guide's section 9. If today's answer is "he cannot", that comes to me before the fix is built, because the fix makes that state last longer.
     - README 8 and 10 and the guide's section 9 are corrected in the same commit as the fix; they describe a behaviour the launcher never had.
830. **The sentences.**
     - **A, approved as written:** «انتظر قليلاً، ولا تطفئ الجهاز.» It names no cause and is true at a start, during an update and before a first restart; during an update it is the sentence that keeps a hand off the power.
     - **B, first line amended:** «التطبيق لا يعمل الآن، والجهاز يحاول تشغيله من جديد وحده.» "Tries", because the launcher cannot promise that it succeeds, and this sentence stays on walls for years. **Second line as written:** «إن بقيت هذه الشاشة ١٠ دقائق أو تكرّرت، فاتصل بالدعم.»
     - **Question 2: yes,** «فاتصل بالدعم» without a name or a number. The launcher reads no settings and must not start to; the card and the help carry whom to call.
     - **Question 3: no.** B does not advise restarting the PC: the launcher retries by itself, and the advice would be read as "cut the power".
     - Both subject to the glossary lint through `words.json`, as the plan has it.
831. **When B is shown: as the plan has it.** From the fourth failure in a row, or from the first once the wall has been without the app for 60 seconds; A otherwise; B stays until the app is on the wall; A again after a run of ten minutes. **Two texts, not B alone:** A is what a person reads during an update, which is when a silent picture is most likely to be switched off.
832. **The rest, with three conditions.**
     - **The size:** before anything is drawn the builder reads today's `launcher.exe` size from the last ci run and says what remains under the cap of 576,000. The cap is not raised by this work; if the words do not fit under it, it comes back with the numbers.
     - **The start gates decide:** START GATES: MEASURED, PASS on the words' own run, with the larger exe. If the cold median moves over its line, the doubling at 1440 lines goes first, then A, in the plan's order, and it comes back before anything else is cut.
     - **The pictures:** the whole screens of A and B at the four sizes come to me before the merge, and the acceptance job's screenshot of the fourth wait is looked at by a person once, whether or not its pixels match.
     - Left out by the plan's own order if needed: the doubling first, then A. Never the fix.
833. **The words hold 1.0.3 as well. This settles what ruling 802 left open.** Only the installer replaces the launcher, the first mosque is to be installed from 1.0.3, and ruling 536 names the splash's words in what that installer carries: a wall installed without them keeps a wordless screen in its worst state until somebody reinstalls it by hand. No date was given. If the words fail on the cap or on the start gates after the cuts of ruling 832, that is the one case that comes back to me, and then ruling 536's sentence and the handover page change by a ruling, not by silence.
     - **Order:** the fix on top of the package rules, its own run with START GATES: MEASURED, PASS; then the words on top of it. One critical-builder continued, the one who drafted the plan.
     - Noted: both halves of `l103-note` and all pieces of `l103-d1` accepted by their reviewers; their ci and pictures still to come.

### 2026-12-20 — The wall's notice row: twelve pictures (UX-D8, UX-B6)

834. **The twelve pictures of `l103-note` are APPROVED.** Looked at: the sheet (1920x1080 and 1280x720 of the four scenes), and in the files `updated`, `rolled-back` and `security-file-crowded` at 1280x720; the four at 1366x768 on the coordinator's look.
     - **`updated`, `rolled-back`:** one quiet line under the place, «تم تحديث التطبيق بنجاح. لا تحتاج إلى فعل شيء» and «لم ينجح تحديث التطبيق، فرجع إلى الإصدار السابق وهو يعمل. لا تحتاج إلى فعل شيء», whole at 1280x720 with the long mosque name, the announcement and the default-place line above and below it. Ruling 816's short form is not needed and is not built.
     - **`security-file`:** «تعذّرت قراءة ملف الأمان. اضغط F3 ثم «نسيت الرقم السري؟»، أو اتصل بالدعم.» whole in its band with the triangle, not red.
     - **`security-file-crowded`:** the band, the default-place line and the red zone warning all drawn, the clock and the five times whole below them, «الوقت غير مؤكد» in place of the countdown. The time warning is not pushed out (ruling 817) and is the one red thing on the wall.
     - **For 1.0.4's layout list:** in the crowded wall the band sits above the time warning. The order by who must act (the time's line first, since it is the room's) is decided there with the other rows, not by moving one row now.
835. **Point 1, the band taking the occasion's accent: accepted for 1.0.3, a 1.0.4 item.** On a day whose accent is near the danger red the band is close to it, as the default-place line already is. In 1.0.4 the warning colour of a notice does not follow the occasion. The guide naming no colour is right until then.
836. **Point 2, the guide's line 605: approved as written.** «ويزول السطر خلال نحو خمس دقائق من عودة الملف مقروءاً، أو فوراً بعد نجاح الخطوات أدناه. والملف التالف لا يعود وحده.»
     - **Noted:** the splash fix accepted on condition of ci, the start gates and the acceptance pictures; a technician leaves the splash by Ctrl+Shift+Esc or the Windows key and the guide says so. That answers ruling 829's question: he can.

### 2026-12-20 — Lane W's pictures (UX-D1, D11, D14, D15, D22, UX-B4)

837. **The 31 pictures of `l103-d1` are APPROVED, except the unavailable prompts, whose words change by ruling 838.** Looked at on the two sheets (1280x720 at normal and x-large); the 1366x768 and 1920x1080 ones on the coordinator's look.
     - **Wrong PIN, gate and quit (ruling 814):** the title with the attempts left and the hint «تأكّد من الرقم السري وحاول مرة أخرى.» stand at both sizes; at x-large the «٤ إلى ٨ أرقام» line and the prompt's body have given way and the keys are the size they were in ruling 797's pictures. Accepted; the size of those keys is on 1.0.4's list.
     - **The undo toast (ruling 818):** «أو اختر «تراجع عن آخر تغيير» في قسم «متقدّم».» whole under «تم الحفظ» at x-large. UX-D22 stays in 1.0.3.
     - **The resumed deck (ruling 819):** the line whole in its band at both sizes, clear of the text above.
     - **The editor over its limit, the pasted short link, the gate while checking:** title and hint, nothing cut, the on-the-spot form of ruling 810.
838. **The unavailable prompts: two word changes now, since D1 is what put them on the screen and their pictures are in this lane.**
     - **The hint loses its tail.** «لحماية الإعدادات رُفض الطلب. أعد تشغيل التطبيق.» and nothing after it: the code and the contact line follow on the same panel, so «ولو تكرّرت المشكلة تواصل مع الدعم» says support twice, in a register and with a verb the app does not use (rulings 812 and 821). The same cut, and only the cut, is made in every catalogue hint that ends in that tail and is drawn in the full form; the builder lists them in the commit. Hints that need a new sentence stay for 1.0.4's terms work (ruling 821, point 7).
     - **One label for one act:** the gate's «إعادة المحاولة» becomes «حاول مرة أخرى», as the quit dialog has it and as the hints say it.
     - The pictures that change by these two come back on the coordinator's comparison and are approved by it if only those words differ and nothing moves out of its panel.
     - **For 1.0.4's list:** the hint says "restart the app" on a panel whose first button is "try again"; which of the two the person should do first is decided with the terms work.
839. **The eight whole screens are APPROVED for the merge.** Looked at: the sheet of A and B at the four sizes, and `splash-retry-1280x720.png` in the file, the tightest. The Arabic is joined and shaped as it should be, the shadda of «تكرّرت» and the tanween of «قليلاً» sit right, the digits are «١٠», both lines of B are whole and centred under the minaret's line with margin left and right at 1280x720, and A reads at a glance. The sentences are those of ruling 830.
     - **Point 1, doubling only from 1440 lines and 1920 columns: accepted, and it is the right reading of my ruling,** which named the lines and did not think of an upright screen. Below that the words are 40 px. At 1920x1080 that is small for the hall and enough for the person who walks up to the screen, who is the one B speaks to. Accepted for 1.0.3. A middle size for 1080 lines needs a third strip under the cap and is noted for the next installer that changes the launcher, not promised.
     - **Point 2, 10 px under the line and 70 px between B's two lines: accepted as drawn.**
     - **Point 3, the picture doubled from the first paint on screens from 1920x1440: accepted,** with one sentence in the gate record: the start gates time the first paint at the runner's size, so the doubled first paint is not measured by them.
     - **Still conditions of the merge, unchanged from ruling 832:** the real size of `launcher.exe` from ci under 576,000 (the estimate of 549,000 is not the record); START GATES: MEASURED, PASS on this branch's run; the acceptance job's screenshot of the fourth wait, which now passes only on B pixel for pixel, looked at once by a person all the same.
     - **Noted:** all other lanes merged on `l103-int` in run 50608475670; ruling 815 built and accepted; the package-rules test about a name beginning with U+FEFF corrected to what Qt's reader does (refused whole), the rule untouched. That last one is the right direction: the vectors say what the device does.
840. **(a) The words: approved with five corrections; everything not named stands as drafted.** Read: `notes-draft.md` whole. The reviewer's seven mendings are right and stay.
     - **The app's own word for the state:** «وإذا كان الوقت غير مؤكد فقط، تبقى الأوقات ظاهرة ومعها تنبيه، ويُكتب «الوقت غير مؤكد» بدل العدّ التنازلي.» not «مشكوكاً فيه»: the reader will see «غير مؤكد» on the wall and must find the same word here.
     - **The glossary's spelling (R-SHD, ruling 775) in both places:** «حين يتغير وقت الجهاز أو منطقته الزمنية» and «فلا يتغير الموقع بلمسة خاطئة». The lint reads the notes as it reads the guide.
     - **The needless question, said as it is (ruling 732, point 1): both conditions together, not either.** The second paragraph of «أسئلة الوقت الجديدة» reads: «وقد تسأل دون حاجة قرب موعد تغيير التوقيت الصيفي، إذا كانت المنطقة الزمنية في ويندوز غير منطقة المسجد. في الأحساء لا يحدث ذلك إذا كانت المنطقة الزمنية في ويندوز صحيحة.» The draft's "or" told every country with summer time that it would be asked for nothing.
     - **The slideshow:** «إذا أُعيد تشغيل التطبيق وهو يعرض الأدعية فقد يعود إليها، ثم تظهر أوقات الصلاة بعد ٣ دقائق إن لم يضغط أحد أي زر.» "May", because it does not come back after half an hour or when the wall has a time warning (ruling 819).
     - **The launcher's line:** «(بقاء شاشة البداية ظاهرة، والجملة المكتوبة فيها، وفحص أشدّ لملفات التحديث)» in place of «وفحص الحزم الأشد».
841. **(b) One of the four comes in, as a clause; three stay out.** In «أسئلة الوقت الجديدة», after the first sentence: «وقد تعرض وقتين، وقت الشاشة ووقت ويندوز، وتسأل أيّهما الصحيح.» A technician who meets that screen should have read of it. The security-file row, the sentences of a held update and the phone's pairing name are detail the screens explain themselves; they stay in the guide.
842. **(c) «هذا أول إصدار ننصح به لمسجد» stands as written.** It is published only after the gate has passed, and what ruling 536 rested it on is now in the candidate: the time hole closed, and an installer that carries the launcher's path rules, its event table, the splash that stays up and its words. If the gate drops any of those four, the sentence comes back to me before the notes are published; otherwise it needs no further ruling.
     - **Noted:** ruling 838's pictures and the x-large undo toast looked at by the coordinator and committed (13bf5fa), which is what rulings 837 and 838 allowed; the version set to 1.0.3; the three launcher commits accepted by their reviewer; run 50608475670 red on Linux only for those five pictures; run 50610854092 the full run on f3d2023.

### 2026-12-20 — Four decisions after the critic's verdict on 1.0.3's gate record

843. **(M1) Yes: one combined measured run on the commit that lands on `rebuild` stands in place of the per-lane runs that rulings 803, 832, 833 and 839 asked for.** Those rulings wanted each launcher change measured before it was built upon; the lanes were joined on `l103-int` instead and their own runs cancelled, so that is no longer to be had, and measuring three superseded commits now would prove nothing about what ships. What is required of the one run: it is complete; START GATES: MEASURED, PASS with the new launcher, which the acceptance job installs; the real size of `launcher.exe` printed and under 576,000; the two write timings of ruling 784. If it fails on a start gate, the three launcher lanes are measured apart to find which one moved it, before anything is changed. The gate record says in one sentence that the per-lane measurement was replaced by this ruling. From 1.0.4 on the rule is kept as written: a branch that touches the launcher is not merged into an integration branch before its own measured run has finished.
844. **(M4) Each item that slid, with its release. None holds 1.0.3.**
     - **1.0.4, terms and layout:** `storage.corrupt` 1005 and `config.migration_failed` 6008 losing their instruction when the lines give way under a keypad (the «نسيت الرقم السري؟» button on the same panel is what there is until then); `messages_ar.cpp:297` and `:329` gaining ruling 799's five seconds.
     - **1.0.4, the phone page:** F9, F11, F13c, F13d, F15, F16, F17 of the page review; the two L1 and L2 pairs of the page's later rounds (the standing selection, the text-size change, the box assertion); `l103-pair`'s L2 (the test of `busy` with the previous token), with lane P's next C++ change; the `showArmed` scroll on old iOS and Chrome.
     - **1.0.4, the settings:** A1 and A2 of 84b5d47, taken together.
     - **1.0.4, tooling:** the verdict counts and the FAIL and Loc lines.
     - **1.0.5, coherence:** one shared click guard for the three cards that ask; the monotonic clock for the phone's two-tap gap.
     - Each gets its line in `LATER-104` or the 1.0.5 list with this ruling's number, so that ruling 541's step finds it next time.
845. **(M5) The guide's lines 113 and 337: 1.0.4, and my note in ruling 809 is corrected.** Read on `docs-103c`: both tell the reader to write the support number joined, without spaces or hyphens. That is still true advice on 1.0.3 (a joined number is drawn and linked, ruling 766) and quotes the row's label as it is today; ruling 582 let the sentence stand. The gate step is that the guide matches the screens, and these lines do. They are rewritten in 1.0.4 with the terms work, when the guide can say that spaces are allowed.
846. **(M2) Ruling 806 is closed by that reading, on two conditions and nothing more.** The mends the critic listed are committed and the same critic confirms them by their diff. And the gate record names who read the guide and the card against the final pictures after the last word changes (rulings 799, 830 and 838 came late): if that reading was part of the critic's, it says so; if it was not, a reviewer (sonnet/high) does that one reading before the tag. The ten rulings the coordinator names (545, 568 with 624, 580, 581, 695, 775, 790, 791, 792, 801) are accepted as present in the product or moved by a ruling, as the critic found.
847. **All five are 1.0.4 and none holds 1.0.3.** (1) The "file damaged" hint of the `*.read_failed` entries shown on a sharing violation: 1.0.4's terms work, with ruling 812's condition narrowed there (a file that is only locked gets "try again", not "reinstall"); until then the advice costs a needless reinstall in a rare case and loses nothing. (2) A phone whose browser keeps no storage: 1.0.4, phone page. (3) The limit line hidden while the text is changing and (4) the extra warning when the phone goes back to the opened text: 1.0.4, the text dialog. (5) `addImam` silent over 40 names: 1.0.4, the settings, with a sentence at the limit as ruling 645 has for text. Each line in `LATER-104` takes this ruling's number.
     - **Seen in the same notes, accepted as built:** a restart within 30 minutes brings the deck back each time for its 3 minutes; that is ruling 819 working, not a fault.
848. **The words of the guide's and card's mends (`b827ca1..fee1828`): approved with nine replacements; everything else stands.** Words only; truth is the reviewer's re-read. All replacements stay on their own lines, so no line number moves (462 checked: the same line before and after). The lint has the last word on spelling (775).
    - **(a) Card: both additions accepted**, one page. Step 3 stands as written (it quotes the page's labels, rule 738). The message section takes the heading's own «إن» in place of the two question forms, and loses the power-cut condition (the zone line is also a time line). In `CARD-AR.md` and `card-ar.html` alike:
      - «اقرأها **إلى آخرها** وافعل ما تقوله. إن قالت «اتصل بالدعم» فاتصل. **«رمز الدعم»**: **اقرأ الرقم كما هو**.»
      - «إن ظهر سطر عن الوقت: `F3` ثم **«الوقت»**.»
    - **(b) OPS:660: the doubt is right; the sentence may promise neither words nor picture.** The parenthesis becomes: «(هذه الكلمات، والجملة الآتية، لا تظهر إلا في جهاز ركّبتموه بملف التثبيت الخاص بالإصدار 1.0.3. أما الجهاز الذي وصله 1.0.3 بالتحديث عبر الإنترنت أو بالفلاش فقد لا تظهر فيه هذه الكلمات ولا الصورة، وقد يظهر سطح المكتب بضع دقائق. انتظروا فيه أيضاً ولا تفعلوا شيئاً، وإن بقي كذلك أكثر من ١٠ دقائق فاتصلوا بالدعم.)» The ten minutes are the splash's own figure; the reviewer confirms nothing in 829 contradicts them, else the last clause is dropped.
    - **(c) OPS:671: shortened; the screen's own line already says the three minutes.** From «وإن كان عرض الأدعية» to the end of the line: «وإن كان عرض الأدعية مفتوحاً قبل الانقطاع بأقل من نصف ساعة فقد يعود وحده على صفحته، وعليه سطر: «عاد التطبيق إلى هذه الصفحة بعد إعادة التشغيل. اضغط أي زر للبقاء فيها، وإلا ظهرت أوقات الصلاة بعد ٣ دقائق.» فافعلوا ما يقوله. ولا يعود العرض إن مضى أكثر من نصف ساعة، ولا إن كان على الشاشة تنبيه وقت.» It stays on line 671. The parenthesis at ~509 stays: it answers a different question (what delays the update).
    - **(d) The rest stands, with these word mends:**
      - One verb for a touch on the phone, the page's own «اضغط»: ~449 «بعد نقرتين على اسمها» → «بعد ضغطتين على اسمها»; ~338 «ويمكن الاتصال بالرقم من هناك بلمسه» → «ويمكن الاتصال بالرقم من هناك بالضغط عليه»; ~675 «ويُتصل بالرقم من هناك بلمسه» → «ويُتصل بالرقم من هناك بالضغط عليه».
      - ~449, the subject: «فتتغير فوراً» → «فيتغير بها الموقع فوراً» (the city does not change, the location does; it now mirrors «لا يتغير بها شيء»).
      - ~204/206, order: the frame is named before the row that has it. Line 204 ends «…يحلّ «الوقت غير مؤكد» محلّ المدة المتبقية.» and line 206 becomes «- صف مربعات **أوقات الصلاة**. المربع المحاط بإطار ذهبي هو الصلاة القادمة، ولا يُحاط أي مربع بإطار ما دام تنبيه الوقت ظاهراً.»
      - ~430: «بعد الرمز» misleads on the camera path, where no code is typed. The line becomes «- **٥.** على الجوال، اختاروا إحدى الطريقتين الآتيتين، وبعدها اكتبوا اسماً للجوال في خانة «اسم هذا الهاتف» واضغطوا «ربط»:»
    - Left as they are: «تبويب» for the phone page beside the wall's «قسم» (each is its own surface's word); the nested quote at ~365 (it is the bar's string); ~488, ~603, ~244, ~254, ~258, ~356.
    - Tier: runner (haiku/medium) applies these as a mechanical edit checked by its diff and the lint; no further director call unless the lint or the reviewer's truth re-read refuses a sentence.

    - **Addition to 848, after the reviewer's two facts.** (b) is replaced: 1.0.2's launcher does show its picture when a start begins, and the desktop stands between tries for up to 300 s. Final OPS:660 parenthesis: «(هذه الكلمات، والجملة الآتية، لا تظهر إلا في جهاز ركّبتموه بملف التثبيت الخاص بالإصدار 1.0.3. أما الجهاز الذي وصله 1.0.3 بالتحديث عبر الإنترنت أو بالفلاش فتظهر عليه الصورة القديمة بلا كلمات، وقد يظهر سطح المكتب بين المحاولات بضع دقائق. انتظروا فيه أيضاً ولا تطفئوا الجهاز، وإن بقي سطح المكتب أكثر من ١٠ دقائق فاتصلوا بالدعم.)» The ten-minute clause stays: the longest gap is 300 s. OPS:507-509: line 508's list stays whole (the deck does delay the update); only line 509 changes, and (c)'s "the parenthesis at ~509 stays" is withdrawn. Final line 509: «  وإن نسيتموها أُغلقت وحدها بعد عشر دقائق بلا أي ضغط على زر، إلا عرض الأدعية فيبقى مفتوحاً حتى ٣ ساعات (والعائد وحده بعد إعادة التشغيل: ٣ دقائق). أما محرّر الأدعية وفيه نص لم يُحفظ بعد» The tracker is not in that list and is not added.
849. **The splash under another window (829 half fixed): fix now, in 1.0.3; no loosened check.** The launcher changes only by the installer (451), so what ships in 1.0.3 is what a wall keeps. The three pictures of run 50608475670 looked at (`splash-wait-4`, `splash-windows-key`, `splash-task-manager`): the runner's console stands in the middle in all three, green around it, the taskbar below.
    - **(a) approved with three conditions.** The raise is `SetWindowPos(HWND_TOPMOST, SWP_NOACTIVATE|SWP_SHOWWINDOW)` then `HWND_NOTOPMOST` at once, never kept above, focus not taken. (i) It is keyed to the hidden-to-shown change only (`Splash::show()` already returns when visible); the plan says what hides the splash inside a crash loop (`hideSplash` on each app start, `main.cpp:187-190`) and therefore how often a technician's window is covered: if a failed start hides and shows again on every try, the raise happens on every try, and that must be decided in the plan, not found in a run. Ruling: a try that never put the app on the wall does not hide the splash. (ii) The raise comes after the app's end is seen (`supervisor.cpp:96`), on the kill path and the hang path alike, so Windows' own choice of the next foreground window cannot land above it afterwards; if the picture still shows the other window, one re-raise on the first timer tick after the show is allowed, no loop. (iii) The show in the waits no longer uses the activating `ShowWindow(SW_SHOW)`.
    - **(b) not approved as written: cause first.** `WM_MOUSEACTIVATE` already returns `MA_NOACTIVATEANDEAT` (`splash.cpp:181-182`) and the click still put `launcher.exe` in front, so a second mechanism for the same symptom is a guess. The builder names the cause before changing the style, and says how the check decides "in front" (foreground window, or window at the point). Candidate to test, not to assume: the click gives `launcher.exe` the last-input right and the next activating show takes the foreground; then (a)(iii) is the fix and `WS_EX_NOACTIVATE` after the first show is a second guard, allowed as such. If the cause is not found in one pass, it goes to the judge tier (opus/medium, fresh context), not to a third variation: this is 829's second fix round, the last (max two).
    - **(c) approved:** the first show at boot unchanged.
    - **(d) approved:** both checks stay strict; one full run with START GATES MEASURED PASS, `launcher.exe` at or under 576,000 bytes, and the pictures of waits 1 to 4, the Windows key and the Task Manager looked at (832's conditions, again). The fourth wait's words are read in that run.
    - **The taskbar is acceptable in 1.0.3.** Hiding it needs the foreground or topmost for good, which locks the technician out (the opposite Major). It gets: a RESIDUAL-RISKS line that lands with this code (781): in the waits the taskbar is seen, and a window opened after the app died stays in front of the picture; a look at guide OPS:657-663 and the release notes for any sentence this makes untrue (words back to me only if one is); and the clean-wall look (nothing else open, Windows 7 too) on the rehearsal-walls step of the gate, since ci proves neither. A full-screen splash over the taskbar: 1.0.4 list.
    - **Record:** ruling 839 approved the splash's words from goldens; it did not and could not see the z-order. The acceptance job caught it, as 832 required.
    - **Tier:** critical-builder (opus/medium), the one who made the words, with a short plan first (cause of finding 2, the hide/show trigger); critical-reviewer (opus/medium) for the launcher. The plan comes to me only if it departs from the above.
850. **The fix of 849 as built (`l103-front`, 032cb0d): accepted; three points.** The cause is named (the refused `SW_SHOW` leaves the splash active in its own thread, and a click lifts it without `WM_MOUSEACTIVATE`), so `WS_EX_NOACTIVATE` after the boot show is no longer a guess and is approved as part of the fix, not only as a guard. The correction to 849(a)(i) is taken: `hideSplash` runs only when the app is healthy or 15 s after its first heartbeat, so the ruling there is already the code, pinned by the new portable test.
    - **(1) RESIDUAL-RISKS.md:144: approved with one added sentence.** The last cell gains, after «(لم تُقَس الحالتان).»: «وإن بقيت نافذة أمام الصورة فأغلقوها، والتطبيق يعود وحده.» The rest stands as written, subject to the lint (775).
    - **(2) The open case (a foreign window holding the front from boot, and an app that dies before it ever worked): accepted as a written risk for 1.0.3.** It needs another program at boot on a single-purpose PC and a never-healthy app together; what is lost is the look of the wait, not the supervision; and the row already says it unmeasured. It does not hold the gate. It is measured in 1.0.4 (below).
    - **(3) 849's 1.0.4 item "a splash that covers the taskbar" is dropped:** it covers it now. One narrower 1.0.4 item replaces it: measure the two unmeasured cases of the row (a window set always-on-top; the front held from boot with a never-healthy app) and the look on Windows 7 and 10. The clean-wall and Windows 7 look stays on the rehearsal-walls step of the 1.0.3 gate (849 point 5).
    - **Then:** with the critical-reviewer's final acceptance, `l103-int` is fast-forwarded and the one full run goes; conditions as 849 point 4 (both checks strict, START GATES MEASURED PASS, `launcher.exe` at or under 576,000 bytes, the pictures of waits 1 to 4, the Windows key and the Task Manager looked at, the fourth wait's words read whole). A red there returns to me; this was 829's last fix round.
851. **1.0.3's order: B. Publish tonight; the 00:30 rehearsal proves the walls on 1.0.3.** This is 536's order (sign and publish, published-release check, both walls) and the order 1.0.2 had. A forced rehearsal of 1.0.2 tonight exercises no 1.0.3 code and only tests the scripts, which the 00:30 run tests anyway. That run serves 719/805's "nightly rehearsal on it"; this ruling corrects the wording there. Appended to the scratch rulings file (title now 316–851).
    - **1. Before the tag, all of:**
        - Soak B (50630753741) green.
        - **START GATES MEASURED PASS on 47892d8 in at least one ci run, and no MEASURED FAIL in any.** 832's condition is on the shipped launcher, and the launcher changed after f3d2023's measured pass; NOT MEASURED twice is not a pass.
        - The published-release check, after publishing.
    - If no run of the SHA is MEASURED by 23:30 Riyadh, re-run ci on the same SHA and publishing waits for it. Then it is tomorrow, with the walls tomorrow night, and nothing is loosened. A MEASURED FAIL returns to me.
    - **2. Nothing else in your facts blocks the gate.** Two things are recorded, not blocking:
        - **COLD APP median 9278 ms against 10000** on a noisy runner: one gate-record sentence, and a watch item on the 1.0.4 list for the margin.
        - **The runner's console above the splash in the Task Manager picture:** a window brought forward by someone's own key or click after the splash rose, which is the intended side of row 144. In the post-tag docs commit the row gains, after «تبقى أمامها»: «وكذلك نافذة أعادها إلى الأمام ضغط أحد على زر أو نقرة».
    - **3. If a wall fails after publishing:** first tell harness from product (the same scripts passed 1.0.2).
        - **Harness:** fix the script and re-dispatch; no change to the release.
        - **Product:** withdraw the offer at once (1.0.3 marked pre-release so 1.0.2 is again the latest offered, by the reviewed publishing path). The tag and its files are never moved, deleted or re-used; the fix ships as 1.0.4; the handover does not name 1.0.3.
        - The product case returns to me before anything is withdrawn, unless a wall is left without prayer times: then withdraw first and tell me.
    - **4. Until both walls pass,** HANDOVER and FINAL-TABLE's closing text are not written. The release notes keep their sentence «هذا أول إصدار ننصح به لمسجد» (840–842); it is the release's own claim.
    - **5. The tag is 47892d8 and never moves.** FINAL-TABLE's closing text (line 1022) is written after the walls, not before the tag. Every gate document written after the tag goes in docs-only commits on `rebuild`, citing the tag's SHA and the run numbers: FINAL-TABLE's rows and closing text, the gate record, RESIDUAL-RISKS additions, handover. Check each such commit with `git diff --stat <tag>..HEAD` showing only `docs/`. 541's reconciliation step runs on that state.
    - **6. Tier:** runner for the dispatches and checks. Publishing goes by the signing path already reviewed; no new step there without the critical-reviewer. No further director call if all gates are green and both walls pass; I read the gate list (536 shape) once, after the walls.
852. **Verdict of 1.0.3: PASSED.** The gate of ruling 536 is met on `v1.0.3` = `47892d8`, and 1.0.3 is the first release advised for a mosque, installed with its own setup file. Read once, after both walls (`FINAL-TABLE.md` lines 803–1022 at 4824154); the director checked that the tag's `ci.yml` has no `continue-on-error` on the `timedate.cpl` step and that `git diff --stat v1.0.3..` is `docs/` only. The verdict's text is FINAL-TABLE's "Verdict of 1.0.3". One condition stays open and does not block: ruling 812's second.
    - **The four acts:** (a) RESIDUAL-RISKS rows marked «يُغلق عند صدور 1.0.3» are closed where FINAL-TABLE names the closing commit; the row stays and the mark becomes «أُغلق في 1.0.3 (صدر 2026-12-20). ويبقى قائماً على جهاز لم يصله 1.0.3.», or for a fix in the launcher or the installer «… ويبقى قائماً على جهاز لم يُركَّب بملف تثبيت 1.0.3.»; a row whose closing commit is not in the tag keeps its mark and is named to the director. (b) OWNER-HANDOVER for 1.0.3 now (builder and reviewer, sonnet/high, against FINAL-TABLE; back to the director only if it claims more than the verdict). (c) One push of the docs commits to `rebuild`, `docs/` only over the tag. (d) `l103-front-exp` deleted, local and remote; lane branches merged into `v1.0.3` may go in the same sweep; `main` and `legacy-electron` untouched.
    - **Next phase, 1.0.4 "reading":** step 0, one list of every 1.0.4 item with its ruling and area (researcher, checked by a reviewer), to the director for the split. Lane L first and alone: the lint green. Lane S after L: the words (singular «اضغط» G45, 778's footer, the pairing labels, 791, the hints, 812's entries one by one with 847's false case), its sentences to the director first. Lane J parallel to L, critical: jump detection (rest of UX-D6), a design meeting first. Lane K after step 0: layout (on-screen Arabic keys, 814, 788, 835), pictures named first. Then D9 part two, the ledger and the ci measurements owed (850's two cases, the Windows 7 and 10 look, 851's cold-start margin). At most three builders at once (533); the gate keeps 536's shape; 1.0.5 is planned when 1.0.4's list is split.
853. **1.0.4 "reading": the list with the review's corrections is enough to split; one part is re-gathered inside its own lane, not before the split.** Row numbers are LIST-104's; M-numbers are the review's.
    - **(1) The list.** A runner (haiku/medium) applies the review's corrections mechanically and writes `LIST-104.md` version 2 with a lane column from (3): row 77 deleted, row 73 to the unsure list, row 3 cut to the two remaining lines, rows 1/6/19/31 with the tree's lines, the conflict bullets the review resolved removed, M1 to M8 added as rows, M9 as a lane note. The review's resolutions are accepted as written, and my own label in 852 is corrected: "D9 part two" is the Arabic keys (row 32) only; 795 and 794 (rows 33, 34) are separate items of the text dialog. The unsure list stays out of 1.0.4 unless a lane names an item to me.
    - **(2) What holds 1.0.4 and what rides.** Holding: the lint failing and green (10, M8); the words sweep that makes it so, with G45, G01, G02 and G48 (rows 1–6, 12, 13, M2, M3, M4); ruling 812's entries and the false case (8, 9); the three wall Majors UX-B8, B9, B10 (M1); jump detection (68, 69); the ledger (54, 55); Enter that installs unseen (39). Everything else rides if it is green at the gate and moves to 1.0.5 with one line in the table if not, without a new ruling, except a critical row, which is named to me before it moves. Row 76 is not built (not promised).
    - **(3) The lanes, branches `l104-<lane>` from `rebuild`, integration on `l104-int`** (the 1.0.3 pattern; this answers 386's question of where M-G2 is built).
      - **L, the lint (tooling only):** 10, M8's rules, a G45 rule (the lint has none), the rule for «منطقة المسجد»/«منطقة الوقت», GLOSSARY.md:11 and :98 brought up to the owner's answer. Its output is the words lanes' work list. It stays report-only; the switch to failing is the last commit of the words work. This corrects 852's "the lint goes green first".
      - **S1, words in the app:** 1, 2, 3, 4, 7, 8, 9, 12, 13, 17, 19, 31, 72's sentence, 75, M3, M4, M5, M6, and the wall's half of 5.
      - **S2, words on the phone page and protocol:** 5, 6, 42, 45, M2 (with rule 738's test).
      - **S3, documents, after S1 and S2:** 11, 14, 15, and the guide's lint hits.
      - **J, time (critical):** 68, 69, 70, 71, 74, and what 72 needs in behaviour.
      - **U, update and install (critical):** 54, 55, 56, 57, 58, 38, 39, M7.
      - **K, the wall's layout (M-G2):** M1's rows, 16, 18, 20, 21, 22, 23, 24, 25, 26.
      - **C, the PIN card (critical: auth):** 27, 28, 29, 30.
      - **D, the text dialog and the keys:** 32, 33, 34, 35, 36, 37.
      - **W, the phone page's behaviour:** 40, 41, 43, 44, 46, 47, 48, 49 (area confirmed by its reviewer), 50, 51, 52, 53.
      - **T, tooling and measurements:** 59, 60, 61, 62, 63, 64, 65, 66, 67. Ruling 843's rule holds for any branch that touches the launcher (M9); T measures and changes no launcher source unless a measurement fails, and then it returns to me.
    - **(4) Order.** Wave 1: L; J's design meeting; the check of M1's rows; T as a slot frees. Wave 2: S1 and S2 (after L's list exists); U's plan. Wave 3: K, C, D, W. Wave 4: S3, the lint's switch to failing, the reconciliation, the gate in 536's shape. At most three builders at once (533); a meeting's two drafters count as two.
    - **(5) Tiers.** L, S1, S2, S3, K, D, W: builder (sonnet/high), reviewer (sonnet/high). J, U, C: critical-builder and critical-reviewer (opus/medium); in W, rows 51 and 52 are read by the critical-reviewer; M7 is U's. T: runner (haiku/medium) for runs, builder (sonnet/high) for 64–67. List and row checks: researcher (haiku/high) with a reviewer. No Fable worker.
    - **(6) Plans that come back to me, as verdict of record:** J's meeting (two critical-builder drafts, a judge, then me); U's plan (ruling 689 asked for it); every new sentence of S1, S2 and S3 in one table per lane before it is built (a glossary substitution the lint dictates does not come); K's plan with its pictures' names, then the pictures; D's layout on paper for the keys (646); C's plan in a page. L, T and W do not come unless they depart from this or need a sentence.
    - **(7) The part re-gathered: M1.** Before K has a plan, a researcher (haiku/high) reads each of the 29 rows and the two "also" parts against the 1.0.3 tree and the spec ruling 357 approved, and says for each: open, done in 1.0.3 (with the commit), or changed in meaning; a reviewer (sonnet/high) checks every "done" and the three Majors. That table is K's input. Nothing else is re-gathered.
    - **(8) First dispatch, now, together:** (a) the runner for LIST-104 version 2; (b) lane L's builder; (c) J's two drafters, each with rulings 601, 377, 802, 732 point 6, 709 and 695, the trust states and `trustOf()`, and the question "what does every wall do when its clock jumps, and what is shown"; no code; (d) the researcher for (7). The version line moves to 1.0.4 on `l104-int` when the first lane lands.
    - **Record:** the scratch copy of the rulings was lost with the scratchpad; `docs/rebuild/PHASE8-RULINGS.md` is the copy from here on, and each ruling's text is in my report and in `r<number>.md` in the scratchpad.
    - **Record (2026-12-21):** M-G2's approved plan and its judgement, and M-G5's, lived only in a scratch folder and were recovered from the design meeting's workflow journal into `docs/rebuild/phase8/M-G2-PLAN.md`, `M-G2-JUDGEMENT.md`, `M-G5-PLAN.md` and `M-G5-JUDGEMENT.md` (text unchanged except machine paths). The branch `g2-layout` held nothing past `v1.0.3` and was deleted in 852(d)'s sweep. The owner's picture answers Q1, Q4 and Q5 (ruling 385) are still open; they are asked from ci's compare sheets after lane K builds.

---

## Open at the time of writing

---

---

## Open at the time of writing (2026-12-20, refreshed at ruling 542; the remote `rebuild` and the tag `v1.0.2` at 4a4cff9)

Stale in part: the paragraphs and bullets below were written at ruling 542 (the tag `v1.0.2` at 4a4cff9) and describe that day. Since then (rulings 543-846) the 1.0.3 lanes were built and merged on `l103-int`, whose tip `f3d2023` holds the splash words (merge 312a1d9) and the version line (b5ae34b); the 1.0.3 gate is open and is recorded in `phase7/FINAL-TABLE.md` ("1.0.3 gate: SHA of record"). Only the bullets for 1.0.4 and 1.0.5 are kept current here.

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
- **1.0.4 "reading" (ruling 424):** the shipped strings in the glossary's words (the lint becomes failing here, with the rule of ruling 525), COH-C4 (one label table), the content-data rewording (ruling 497) (`wall_strings.cpp:44` and OPS:251, «منطقة المسجد», moved into 1.0.3 by ruling 625 and done), the goldens redone once; M-G2 on `g2-layout`. Added at the 1.0.3 gate (the rulings named, and the notes of the 1.0.3 lanes; every item below is also in `phase7/FINAL-TABLE.md`, "Reconciliation of 1.0.3"; ruling 844 gives each slid item its release and none holds 1.0.3): UX-D6's jump detection, deferred by ruling 377 and put in 1.0.4 by 601 and 802, and whether the last-seen stamp follows a corrected place (732 point 6); UX-D9 part two, the Arabic keys the app draws (646, 802); the layout list (708, 772, 773, 785, 788, 834, and 795's sentence of a failed write in the dialog's message slot): the message over the clock, the order of rows (the security-file band above the time warning, 834), the architecture lines, the callout gap, the place card's centring; the notice's warning colour not following the occasion's accent (835); the stick question opening on «لا» and appearing without pulling the stick, and its buttons centred by their ink (797, 799); larger PIN keys at x-large on 720p (814, 837); the "restart the app" hint on a panel whose first button is "try again" (838); the terms work (775, 795, 821, 824): `hijri.correction_invalid`, `security.device_limit`, `security.auth_failed`, `slideshow.*`, `update.no_trusted_key`; the two forms of the verb «تغيّرت» and «يتغير» decided in one place (775); `remote/web/app.js:1008`, «لم يُعتمد الموقع على الشاشة. لم يتغير شيء.», which becomes «رُفض الموقع على الشاشة. لم يتغير شيء.» (791); the guide's lines 113 and 337, which tell the reader to write the support number joined and are rewritten when the guide can say that spaces are allowed (845); 45 hints reworded with shipped strings (631, 651); «الهاتف» at `index.html:208-210` (535) and the G01 page sweep («الهاتف» to «الجوال» in `remote/web`, `remote/server/protocol.cpp` and the e2e specs, in one commit with the wall's `TimeStepPhone` that quotes the page's button); the plural footer and the pairing steps in the plural (778, 780); the no-network line (794); numbers with a no-break space and an en dash (755); the golden tolerance bound, measured per region or by a smaller share (748); "not staging again" (668); the ledger's stamp naming the version (672, 689); the phone-set time under a zone warning (709); the auto-repeat rule (714); a request that survives a restart (717); the K1 measurement (718, 723); a process that cannot install (725); a stick overtaken by the feed (752); a field of its own for the `clock_behind` overlap, with the 1.0.4 protocol items (695); the body of the guide's time section cut by what was asked and what was never needed (790); the sentence of the Unset wall reached from a saved correction alone, and whether «تاريخ الجهاز» should read «التاريخ المعروض» (792); a middle size of the splash words for 1080 lines, which needs a third strip under the cap, noted for the next installer that changes the launcher and not promised (839); ruling 844: `storage.corrupt` (1005) and `config.migration_failed` (6008) losing their instruction when their lines give way under a keypad (the «نسيت الرقم السري؟» button on the same panel is what there is until then); `core/errors/messages_ar.cpp:297` and `:329` gaining the five seconds of ruling 799; on the phone page F9, F11, F13c, F13d, F15, F16 and F17 of the page review, the L1 and L2 pairs of its later rounds (the standing selection, the text-size change, the box assertion), `l103-pair`'s L2 (the test of `busy` with the previous token, with lane P's next C++ change) and the `showArmed` scroll on old iOS and Chrome; in the settings A1 and A2 of 84b5d47 taken together; in the tooling the verdict counts (cold and warm runs) and the FAIL and Loc lines of a failed step; from the lanes' own notes (ruling 847): the "file damaged" hint of the `*.read_failed` entries is false on a sharing violation; a phone whose browser keeps no storage is told «الشاشة لا تعرف» after a drop, and an in-memory copy of the token would cure it; the limit line hidden while text is changing; an extra warning when the phone goes back to the opened text; `addImam` over 40 names is silent.
- **1.0.5 "coherence" (ruling 425):** the city table, COH-R2, COH-S6, COH-S2, the one source for the card (ruling 488) and the rest. Added at the 1.0.3 gate: the quit dialog's contact as a stored function with ruling 414's parameter (811); the raw-clock check by line or call site (809); one shared click guard for the three cards that ask, and the monotonic clock for the phone's two-tap gap, both 1.0.5 and not 1.0.4 (844; review of 13029eb).
- With the owner: the real-PC check and watching elderly operators (rulings 346, 360); the six pictures (ruling 385).
887. **The wall of 1.0.6 is the design the owner approved on 2026-12-24** («اعتمده وزد الميزانية وابدأ التطبيق»), in place of every earlier wall look. (885 and 886 were written for a wall that was dropped; they are not used.)
     - The channel divides now (clock, mosque, date) from the prayers below. Information first, a light ornament, nothing written twice; no arch, frame, card, pill, glow or box behind a text. Noto Naskh Arabic, with its own bold cut.
     - Four plates and their colours. The hours at which they change are a proposal, kept in one file (`app/wall/wall_looks.h`): day from sunrise, maghrib from 60 minutes before maghrib to 45 after, then night; a martyrdom wins all its day.
     - One bottom line: an event of the day or an announcement stays; otherwise the coming event and the salawat take turns, once a minute, with no animation.
     - Unchanged: the safety notices are always visible, the clock keeps its minimum, all ink stays inside its box, text keeps 7:1.
888. **The other screens of 1.0.6** (consultation 5 and the coordinating session, 2026-12-24).
     - **The time tab while a time question is open: this amends 706(c) and 736(c2).** One time: the red line where it is shown, the date, the time, the question, the answers, then the sentence about the zone and the steps. Two times: the question, the date, both times, the answers, the sentence, the time before the change. The question is as large as a row's label. The question, the date, the times and the answers do not shrink: every level of yielding is tried at the large sizes before the close ones, and the explanation scrolls. The focus starts on the answer that confirms nothing (151), and what lies below the view is marked (691). A cell where this does not fit comes back with its numbers.
     - **The PIN pad:** digits at least 44 design px, «مسح» at least 32. While an error is shown the prompt gives way before «٤ إلى ٨ أرقام»; the line of whom to call is the last of the message to go. A number of the wrong length cannot be sent.
     - **«إغلاق» is always at the left:** at the top on full screens (settings, library, dua, rakah counter), at the bottom where a QR picture or a row of answers has the top (pairing, the choice of the place).
     - **Hours are written without a leading zero** wherever a person reads one; not in countdowns, entry boxes, logs and file names.
     - **The phone page:** «يظهر هذا النص أسفل الشاشة. اتركه فارغاً لإخفائه.»; under the heading «متابعة الصلاة» the state is «مغلقة»; the kind of an event is left out where its title says it.
889. **The lines of the wall of 1.0.6.**
     - The line of the default place and another notice share one row in turns, by the minute: the news of an update has the row one minute in three, a safety notice two in three. The news' 24 hours run through the turns (815). The warning about the time has a row of its own and takes no turns (817).
     - The time an announcement is shown stands still while another screen covers the wall.
     - A title that says its kind twice is said once.
     - The times of the prayers keep at least 90% of the approved size at the default text size; about 75% is the floor, and only where a warning about the time, another notice and an event or announcement come together. Less than that comes back with its numbers.
890. **A press on «نعم» that the click guard refuses starts the guard again** (review of the last fixes of 1.0.6, 2026-12-24; it makes 435, 734 and 735 stricter).
     - Everywhere a «نعم» saves a time or a place (the time tab, the review of a typed time, the card of a time a phone proposed, the card of a place, the first-run and settings place screens): a double click that began just inside the second no longer answers with its second press. On the time tab the steps under the answers wait as well.
     - «لا», «رجوع» and Esc wait no longer than before. Somebody who presses «نعم» more often than once a second is not answered until they pause a second.
     - The USB card of an update stays as 435 has it: it confirms no time and no place.

891. **The gate of 1.0.6** (Fable, 2026-12-24): go under the condition in `docs/rebuild/phase7/FINAL-TABLE.md`, "1.0.6 gate".
     - Seven items of the plan of 1.0.6 that were not built move to 1.0.7: none is a regression, none can save a wrong time, none is worth a new ci and a new five-hour soak. In this order: the date of `wallStamp` (row 17), the undo that reverts a phone's change (M5), then E Missed 3, A-2, S-10, A-1 (fill), UX-D23.
     - Ruling 890 is confirmed as written. The keys of the card of a place a phone proposed stay outside the guard: that card always opens on «لا». «نعم، استعادة» of a backup is outside it too.
     - For 1.0.7: a refused «نعم» says so everywhere, as the time tab does; the question of the two times says to compare with a phone or a watch; a test in which the time card is replaced, «نعم» refused, and «لا» accepted at once.

892. **A running wall takes the keyboard back from a window nobody can see** (Fable, 2026-12-25; 1.0.8). 849 and 877 are amended in one point: a running wall takes the front back from a window that is not shown, is minimised or is the desktop behind the wall, and that is not showing a menu, after three looks a second apart, at most three times until it has held the front for a minute; a window a person can see is never taken from, and the wall never stays topmost.
     - Seen on Windows 10 (a virtual machine, 1.0.7): in 4 of 5 starts of one night no key reached a wall that looked right; recorded once, the front belonged to a window of Copilot, which Windows starts at logon; one click gave the keyboard back. The next morning 8 of 8 starts were good: a race. Reproduced at will with a hidden window that asks for the front.
     - Seen in the trial of the fix: after the last window over the wall is closed, the front goes to the desktop behind the wall and stays there. The same fault, the same answer.
     - From the review: nothing is taken while any window that can be seen stands over the wall (a technician's window, a menu drawn as a window), nor while the wall waits for its own file dialog, is minimised or is on another virtual desktop.

893. **The coming event is never away from the bottom line, and the wall says nothing about updates** (the owner, 2026-12-26: «ابدأ الإصلاح», and of the update's line «ما ابيها تظهر لانها تخرب على المصلين»; the limits: Fable, the same day; 1.0.9). In place of 815, 816, the pictures `updated` and `rolled-back` of 834, the turns of the news in 889, and what 887 let a notice do to the bottom line.
     - No notice takes the bottom line. The warning about the time and the shared notice row stand above it.
     - A coming event 14 days away or less has the line alone; a farther one (up to 40 days) takes turns with the salawat by the minute, as in the approved picture of 887 («بعد ٣٣ يوماً»); with none coming the salawat stands alone. An announcement takes turns with today's event as before, and now with the coming one.
     - Nothing is said on the wall after an update, neither «تم تحديث التطبيق بنجاح» nor the line about a return to the older version; the settings say the version that runs and the version that failed. The notice in `update-state.json` and its count of drawn minutes are gone; a file of 1.0.3 to 1.0.8 that still has them is read without them.
     - The times keep 90% of their approved size at the default text size with one notice, and 75% with the time's warning and another notice together (889's floor, now without the third condition).

894. **The settings are a list of eight sections at the right with their rows beside it** (the owner, 2026-12-27: «ابيها تكون مرتبه و مريحه للعين», and «اي» to the pictures; the arrangement and most names: Fable, the same day; 1.0.10). In place of the five tabs across the top and of «الأساسية» and «متقدّم».
     - Sections: «المسجد», «الشاشة», «الصلاة», «الموقع», «الوقت», «الجوالات والرقم السري», «التحديث», «النسخ والدعم». Every row stays; none was removed. Rows of one subject stand on one ground under one heading, and a heading never repeats its section.
     - 204 is amended in one point: the zone and the Fajr angle are read under «تفاصيل الحساب» in «الموقع», since «متقدّم» is gone. A named place still shows no coordinates.
     - The six prayer corrections stand in two columns, filled by column, so that down goes from «الفجر» to «الشروق».
     - Shorter labels, the same in the settings, the help, the list of changes and the guide: «شكل الساعة», «التحديث تلقائياً», «المناسبات من المغرب إلى المغرب», «شعار المسجد», «تغيير المدينة».
     - What is in view when «الوقت» opens and what has the focus there does not change (151, 206, 691, 706, 736, 749).

895. **No question about an update on a stick within an hour of a prayer** (the owner, 2026-12-27, under a picture of the question: «ما ابيها تطلع لا قبل الصلاة بساعة ولا بعدها بساعة»; the details: Fable, the same day; 1.0.11). Amends 231b, 434 and 862.
     - From 60 minutes before to 60 after fajr, dhuhr and maghrib, the prayers the wall shows, a stick with an update brings no question and no message, a refusal included. The log has one line. It is not kept for later: the next insertion or start asks. The guide says so.
     - The question alone: when an update is applied (10 minutes before to 30 after the five prayers, 02:00 to 03:30), the weekly restart and "install now" do not change.
     - The question of the forgotten PIN comes at any hour. A question already open stays until it is answered or closes by itself (373). With the time Unset there are no prayer times, and the question comes with its own text on «لا» (641).
     - The hour is judged when the question or the message would come, so one that waited behind another question is not shown late (review).
     - One text at any hour: «... ثم يُثبَّت في وقت هادئ بعيداً عن أوقات الصلاة. تتوقف الشاشة نحو دقيقة أثناء التثبيت.» The text «ويُثبَّت بعد الصلاة» and the words «تعود الشاشة بعد دقيقة تقريباً» are gone: near asr and isha the question comes and the update still waits, so the second was not true there (review).

896. **The wall for eyes far away** (the owner, 2026-12-27, after the critique for old people and people who know little of computers: «شوفو الحل الافضل كلل شي و طبقه على طول»; the decisions of 896 to 900: Fable, the same day; 1.0.12). Amends 625, 817, 834, 887 and 889, and the sizes of 893.
     - The times of the prayers are larger and their names bold, in the colour of the text; the size falls only where the gap between two times or two names would close, or where the row of a warning leaves less height (with no warning a time at the largest text is at least 1.15 of the one at "large" with the 12-hour clock, 1.08 with the 24-hour one). The colon is round on the wall and in the corner clock, so that it is not taken for «٠». «القائمة» has three lines beside it. An event of today stands at 72, a birth as a martyrdom.
     - One warning at most, in one row under the channel, in one of four sentences: three name «القائمة», the fourth sends to the support. The unreadable security file is said where the settings and the pairing ask for the PIN (the question of stopping the program keeps its own words), and the zone of a time that is tied in the section of the time and on the phone. The older backup counts as read only when its sentence was on the wall as the settings opened (review).
     - Refused: dimming what the warning speaks of, a frame or a ground behind «القائمة», ص and م on the wall.

897. **The pages of a dua, and one shape for what is pressed** (2026-12-27; 1.0.12).
     - Three lines a page, two at the largest text on 16:9; a phrase that fits a page is not split over two; the last word of a phrase does not stand alone. Two lines are at least 2.15 em apart, so that no mark meets the line under it: the plan's 2.02 was not enough on one page of 10 thousand (the corpus test), and the default size gives 3 % for it.
     - Previous and next stand under the page, never over it. What is pressed has one ground and one edge, except the keys of the PIN, the question of stopping the program, the button of a message and «القائمة». «إعادة» of the counter takes two presses.

898. **The screens for work** (2026-12-27; 1.0.12). Amends 107, 204, 379, 434, 559 and 769.
     - «+» is at the left; explanations stand closer; one form of the time; the rows of an announcement show when there is a text. The section of the time says what to do in Windows after its button is pressed, and has no pairing button.
     - The help is whom to call and five things people want to do. In an error an ordinary number is the largest line. The question of a stick is its title. Pairing is three steps.
     - The card of the forgotten PIN says first to use the stick that was made for it.

899. **The library is what the books confirm, in Arabic** (the owner, 2026-12-27: «انا طلبت انه يسوي بحث و يتاكد ان كل الاذعية صحيحة من لمصادر الرسمية و عربية ١٠٠٪؜»; 1.0.12). In place of 878's "the library stays as it is".
     - Every visible deck was compared with digital texts of Mafatih al-Jinan, Misbah al-Mutahajjid, al-Kafami, al-Iqbal, the Sahifa and the Quran, and the result reviewed twice. Missing passages and wrong words are restored from the books by script; where no older book decides, the deck keeps its word.
     - 60 decks are hidden, each with its reason in `content/review/hidden-decks.tsv` (the same text twice, incomplete, or not recited). Titles are Arabic, 116 decks moved to the tab they belong to, and Indian letter shapes became Arabic ones without changing a word.
     - Not done: printed pages, the vowels one by one, a scholar's reading (`text-open.tsv`).
     - The library screen has no import or export; own duas travel with the backup of the settings. The phone's list has the five times of the wall; its steps say «الصفحة» or «الركعة»; first, last and the icons of the four tabs are gone.

900. **Kept as it is in 1.0.12** (2026-12-27): the six corrections, and every row of 894 except what 898 names; the guide is corrected, not rewritten; the PIN is still removed only by a stick with the folder made for it.

901. **Nothing that is pressed stands before the worshippers** (the owner, 2026-12-27, under the pictures of the dua and the counter: «المصلين بيشوفون الازرار و الخربطة ذي ظاهره لهم», then «ممتاز» to the three points; the details: Fable, the same day; 1.0.12). Amends 146 and 897.
     - A dua and the counter open and run without buttons, by phone, keyboard or menu; moving the mouse shows none. A click shows them for 6 seconds and presses nothing itself; the next click presses, and the second press of a double click does not, nor does the one that opened the screen (for a second after it). An open list of imams keeps the buttons for 30 seconds at most. A key does not bring the pointer back. The line of keys leaves the first page of a dua.
     - «إعادة» of the counter still takes two presses, by mouse or by Home. Home shows nothing; what it armed ends after 6 seconds, or at the click that shows the buttons.
     - The phone shows the text of the page on the wall, whole or not at all, changes the size of the text, and chooses the prayer and the imam from the list. These commands count as somebody being there. Another prayer takes two taps when the count is past the first rakah. A failure to keep the size a phone chose goes to the log, never to the wall.
     - The counter shows all its buttons after a click, not a few: without a phone the prayer and the imam have no other place.

902. **Two screens** (the owner: «العرض في اللابتوب و المصلين بيشوفونه في بروجكترو شاشات ثانيه اصلا»; the release after 1.0.12). 892 covers both windows. One button sets the projector up (the owner, 28 December 2026: «المهم المستخدم ابيه ب زر واحد يسوي كل شي»).
     - When Windows extends the desktop, the worshippers' screen has the wall, a dua and the counter only, drawn as today. The laptop's has the opened menu, library, settings, pairing, help, questions, PIN, quit, toasts and errors; with nothing open it shows what is on now (name, page, page text) and the reserve buttons, always visible. With one screen, or two that show the same, nothing changes.
     - The operator's screen is the panel built into the laptop, whichever screen Windows calls the first; where there is none, Windows' primary. The worshippers' is the other; if several, the largest. One button swaps the two, and the choice is kept in the app's prefs file, not the config schema.
     - A projector plugged in while running: after 2 seconds of quiet the wall moves to it and the laptop's window appears. Removed, or dropped by Windows: the wall returns to the laptop as the single window and the open panel goes with it. Off with the cable in: Windows keeps the screen, so nothing changes. Another size: the pages are cut again and the same passage stays up.
     - The screens are read once before the first show; the swap choice survives a restart and an update.
     - The button is the first entry of «القائمة», and nothing in the settings. While Windows shows one desktop it says «تجهيز شاشة المصلين»: the program tells Windows to extend; with two outside screens the message names the way to turn them round. While Windows shows two or more it says «تبديل الشاشتين» and turns them round. The keyboard's choice stays on «الإعدادات».
     - The program changes Windows' display mode only on that press, and never while Windows already shows two screens. With no second display plugged in it says so; when Windows refuses, its own chooser opens and the message says what to choose there.
     - 877 and 892 are amended in one point: when the window in front did not answer the START's request for the front, the wall asks again once a second for 20 seconds at most, while that window, the taskbar or the desktop is in front; any other window in front ends it. Seen in the update trial of 1.0.12 on an overloaded machine: the taskbar stayed over the wall and F3 was dead.
     - 892 is amended once more (1.0.14): for 20 seconds after a second screen came, the taskbar Windows made for it, or the one before the worshippers, is put behind the wall, and the front is taken from it when it has it, three times at most; from nothing else, and never after a screen went. While a person uses a window of another program, the front is left alone too. Seen on Windows 10 with 1.0.13: that taskbar got the front itself, or nobody had it, and the bar stayed over the worshippers' screen.
     - The firewall step (1.0.14; ruling 8 is changed, 120, 130, 144, 161 and 163 stay). Seen with the published 1.0.13 on a clean Windows 10 with that day's Defender definitions: after «نعم» to the phone question Defender logged Behavior:Win32/DefenseEvasion.A!ml right after the elevated step and deleted the setup file; after «لا» nothing. A build with the same step passed another run with «نعم», so the detection does not come every time. The step was a hidden elevated cmd.exe with a loop of netsh commands. It is now Windows' own netsh.exe, started by its full path with one prompt and one plain command generated from firewall.json: no cmd.exe, no loop, nothing deleted first. The installer shows it in an ordinary window, the app minimised and without taking the front. There is ONE rule, for `app\mithnah.exe`; the second one for `app.old\` is withdrawn (existing installs keep theirs), because netsh takes one program per call. The rule is added only when the check says it is missing, also with /FIREWALL. For the app the rule must be for the running program's own path; an old version running in place from `app.old\` does not trust the installer's record, offers its button and never writes the record. The uninstaller deletes this install's own rule only, because another Windows user's program trusts its record without looking again. No exclusion and no concealment is ever added for an antivirus.
