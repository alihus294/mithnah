# Rulings 316–417 (after 1.0.0's first release run; phase 8)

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

---

## Open at the time of writing (2026-12-18)

- 1.0.1: tagged v1.0.1 at b31998e; release run building; first rehearsal on the next scheduled night (ruling 389).
- 1.0.2: lanes L, I, R, W, S, the city list and the two-wall rehearsal in work (rulings 393, 411-416).
- Coherence round 1 running (rulings 397-409); the Electron-tree question is with the owner (ruling 407).
- M-G5 Phases 1-4 for 1.0.3 on `r103`; M-G2 on `g2-layout`; the six pictures go to the owner (ruling 385).
- With the owner: the real-PC check and watching elderly operators (rulings 346, 360).

## 2026-12-18 (continued)

418. **Dispatch confirmed** (Lane L, Lane R with the stop on Q2a, plan 3 with its forbidden files, plan 5, Lanes W and I continuing). This file is committed as `docs/rebuild/PHASE8-RULINGS.md`, linked from `PHASE7-RULINGS-2.md`, after the path check. From now on each batch of rulings is appended in the same commit as, or the commit right after, the work it orders.
