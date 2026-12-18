# Usability audit 1.0.0: disposition table of all 80 findings

Source: the 1.0.0 usability audit (workflow run wf_278ba521-e93), 80 findings in four reviews (A installer and first run, B power cut and the wall, C the phone page, D settings and errors), with refuter verdicts for the 30 Blocker and Major ones.
Release assignment: director rulings 349, 350 and 371. Test convention: ruling 359.
Status: open for every row except the four closed with a reason (D18, B14, B17, B5) and the rows marked "fixed in 1.0.2" (B2, B11, D2, D3, D13: merged on `rebuild`, not released yet). This file is the plan of record for the 1.0.1 to 1.0.4 releases; it is updated as rows close.

## How to read the table

- Severity is the severity after the refuter (`severity_should_be`); when it differs from the audit's, the audit's value is shown as "was".
- Refuter verdict: CONFIRMED, REFUTED or UNCERTAIN. Minor findings were not sent to the refuter ("not refuted (Minor)"). No finding was REFUTED.
- Release: D0 means documentation now, no release; "closed" means closed with the reason given in the row (ruling 371). "(also: ...)" marks a second part in another release; the count section counts each row once, under its first-named release.
- Test column (ruling 359): phone page = Playwright at 360 px, 130 % and 200 % font; wall = goldens at 1080p, 1366x768 and 720p; documentation and installer text = "source read only".
- Assignment of rows not named in ruling 349 follows the files they touch: phone page and pairing-message quick fixes next to C1/C3/C20 go to 1.0.2; settings, time, update, USB, error catalogue and launcher recovery to 1.0.3; wall layout, contrast, fonts, onboarding screens, installer text and naming to 1.0.4; README and guide-only fixes to D0.
- B2 source note (history, as of 1.0.0): the USB prompt did not close by itself. The idle close was blocked while a USB question was open (app/integration/integration.cpp:92-96, ruling 146; app/shell/overlay_manager.cpp:81 and 90), and tests/unit/integration/test_int_usb.cpp:108-129 asserted it stayed open even after hours. The prompt stayed until Enter or Esc on the keyboard; the auditors' finding was right. Fixed in 1.0.2 (983b388, 1000234; rulings 373, 374, 435; merged on `rebuild`, not released yet): the question answers «لا» by itself after 5 minutes without key or mouse input and has on-screen «نعم» / «لا» buttons. It is counted under 1.0.2 below.
- 1.0.1 carries no audit finding. Its only item is that release.yml attaches the printable card (the card part of A1).

## Table

| id | severity | refuter verdict | short problem | main files | release | status | test or golden that will prove it |
|---|---|---|---|---|---|---|---|
| A1 | Major | CONFIRMED | Operator guide is a 496-line .md in git only; not shipped or printable; fill-in blank needs paper. | docs/FOR-MOSQUE-OPERATORS.md, README.md, release.yml, packaging/nsis | D0 (also: 1.0.1 release.yml attaches the card; 1.0.4 guide shipped inside the installer) | open | source read only (card); CI asset list for 1.0.1 |
| A2 | Major | CONFIRMED | Guide never says to set Windows auto-login; autostart is per-user Run value (merge with B1). | docs/FOR-MOSQUE-OPERATORS.md, packaging/nsis/mithnah.nsi | D0 | open | source read only |
| A3 | Major | CONFIRMED | Firewall asks two questions in a row (NSIS Yes/No, then UAC naming cmd.exe); guide does not explain. | docs/FOR-MOSQUE-OPERATORS.md, packaging/nsis/mithnah.nsi | D0 | open | source read only |
| A4 | Major | CONFIRMED | Unsigned installer: SmartScreen needs two clicks the operator may fear; explained only in the .md. | docs/FOR-MOSQUE-OPERATORS.md, OWNER-HANDOVER.md | D0 | open | source read only |
| A5 | Minor | not refuted (Minor) | Guide names screen elements and labels that do not exist on the onboarding screens. | docs/FOR-MOSQUE-OPERATORS.md, app/onboarding/strings_ar.cpp | D0 | open | source read only (guide checked against onboarding goldens) |
| A6 | Minor | not refuted (Minor) | No first-run screen says how to answer (Enter, arrows, Esc); ChooseHint string exists but is never drawn. | app/onboarding/location_overlay.cpp, strings_ar.cpp | 1.0.4 | open | wall goldens 1080p, 1366x768, 720p (onboarding screens) |
| A7 | Minor | not refuted (Minor) | No ignore period after a card appears; a second Enter on a pre-selected tile saves a wrong village. | app/onboarding/location_overlay.cpp, key_router.cpp | 1.0.4 | open | unit test (key repeat/second Enter) + wall goldens 1080p, 1366x768, 720p |
| A8 | Minor | not refuted (Minor) | Onboarding hint, subtitle and error text are small; 20 px (2.6 % of height) at 1024x768. | app/theme/tokens.h, tokens.cpp, app/place_confirm | 1.0.4 | open | wall goldens 1080p, 1366x768, 720p |
| A9 | Minor | not refuted (Minor) | Mixed names: Mithnah vs مئذنة, الهاتف vs الجوال, التطبيق vs البرنامج across installer and app. | packaging/nsis/mithnah.nsi, app/onboarding/strings_ar.cpp | 1.0.4 | open | source read only (strings grep) + wall goldens 1080p, 1366x768, 720p |
| A10 | Minor | not refuted (Minor) | No 'installation done' message; installer closes and shows a wordless splash for up to ~10 s. | packaging/nsis/mithnah.nsi, launcher splash, guide | 1.0.4 | open | source read only |
| A11 | Minor | not refuted (Minor) | Guide says firewall prompt shows once; installer re-asks on every interactive install, even when rules exist. | packaging/nsis/mithnah.nsi, guide | D0 (also: 1.0.4 installer keeps the earlier firewall answer; D0 now corrects the guide's 'once only') | open | source read only |
| A12 | Minor | not refuted (Minor) | First run never asks for the mosque name; guide has no step for it; wall shows default 'مئذنة'. | app/onboarding/feature.cpp, location_logic.cpp, guide | 1.0.4 (also: D0 docs-only part (guide step)) | open | wall goldens 1080p, 1366x768, 720p + source read only (guide) |
| A13 | Minor | not refuted (Minor) | Default-location warning names only F3; a mouse-only wall PC is not told to use القائمة. | app/wall/wall_strings.cpp, wall_format.cpp, guide | 1.0.4 | open | wall goldens 1080p, 1366x768, 720p |
| A14 | Minor | not refuted (Minor) | Coordinates path wording is technical (خط العرض/الطول) and error 'تعذّر حفظ الموقع' gives no next step. | app/onboarding/strings_ar.cpp, location_overlay.cpp | 1.0.4 | open | wall goldens 1080p, 1366x768, 720p (onboarding error state) |
| A15 | Minor | not refuted (Minor) | README, RELEASE.md, ROADMAP describe the old Electron app; contradict the guide; no Qt installer pointer. | README.md, docs/RELEASE.md, ROADMAP.md, SUSTAINABILITY.md | D0 | open | source read only |
| B1 | Major (was Blocker) | CONFIRMED | Spec promises the guide covers BIOS power-on-after-AC-loss and Windows auto-login; the guide covers neither. | docs/FOR-MOSQUE-OPERATORS.md, spec/DIRECTOR-VERDICT.md:88, mithnah.nsi | D0 | open | source read only |
| B2 | Major | CONFIRMED | USB stick left in PC re-asks the full-screen question every start; it stays until Enter or Esc on the keyboard. | app/integration/integration.cpp, usb_prompt.cpp, overlay_manager.cpp | 1.0.2 (rank 1, ruling 341; confirmed by rulings 372-374) | fixed in 1.0.2 (983b388, 1000234) | wall goldens 1080p, 1366x768, 720p (prompt with on-screen buttons) + unit test |
| B3 | Major | CONFIRMED | Dead CMOS battery and no internet: every power cut returns the wall with wrong date and no self-correction. | core/time/time_source.h, app/wall/wall_strings.cpp, guide | 1.0.3 | open | unit test (time_source) + wall goldens 1080p, 1366x768, 720p |
| B4 | Minor | not refuted (Minor) | A deck open under 30 min before a power cut reopens at start and hides the wall until Esc. | app/slideshow/slideshow_wiring.cpp, core/session/session_store.h | 1.0.3 | open | unit test (session restore) + wall goldens 1080p, 1366x768, 720p |
| B5 | Minor | not refuted (Minor) | If settings and all backups are unreadable, defaults reset and first-run screen opens over the wall at start. | app/onboarding/feature.cpp, core/config/config_store.cpp | closed: accepted risk (RESIDUAL-RISKS, very low), plus one card line for the power-cut case (D0) | closed | source read only (card line) |
| B6 | Minor | not refuted (Minor) | Start-up load problems show as an 8 s toast only; a PIN-store failure leaves no persistent row. | app/shell/app_runtime.cpp, error_presenter.h | 1.0.3 | open | wall goldens 1080p, 1366x768, 720p (persistent row) + unit test |
| B7 | Minor | not refuted (Minor) | In a crash loop the launcher waits up to 300 s showing a wordless splash; no text or contact. | launcher/core/supervisor.cpp, launcher/splash/make_splash.py | 1.0.3 (also: with D25: a second prepared picture says the wall is restarting and whom to call, no number baked in; critical-builder and critical-reviewer) | open | source read only + launcher unit test + splash image check |
| B8 | Major | CONFIRMED | Daily prayer times are small: digit ink 3.3 % of height at 1080p, 3.1 % at 768p. | app/wall/wall_layout.cpp, tests/visual/wall/golden | 1.0.4 | open | wall goldens 1080p, 1366x768, 720p |
| B9 | Major | CONFIRMED | Text-size setting is capped by the layout: 'كبير' and 'كبير جداً' give the same effective scale. | app/wall/wall_layout.cpp, app/theme/tokens.cpp | 1.0.4 | open | wall goldens 1080p, 1366x768, 720p |
| B10 | Major | CONFIRMED | Warning rows and banner take space first; at 720p the date row shrinks to 2.0 % of height. | app/wall/wall_layout.cpp:16,176-199 | 1.0.4 | open | wall goldens 1080p, 1366x768, 720p |
| B11 | Major | CONFIRMED | Windows narrower than 1440 px drop the sunrise cell, though room exists; no sign that it is hidden. | app/wall/wall_format.h, wall_layout.cpp, wall_painter.cpp | 1.0.2 | fixed in 1.0.2 (423c2b6) | wall goldens 1080p, 1366x768, 720p |
| B12 | Minor (was Major) | CONFIRMED | Every on-wall instruction names only the F3 key in Latin; no mouse route; technical time-zone terms. | app/wall/wall_strings.cpp | 1.0.4 (also: D0 docs-only part (guide wording)) | open | wall goldens 1080p, 1366x768, 720p + source read only (guide) |
| B13 | Minor | not refuted (Minor) | Contrast: 'الصلاة القادمة' label 4.07:1 in normal theme and 2.48:1 in the shahadah theme. | app/theme/tokens.cpp, tests/visual/wall/golden | 1.0.4 | open | wall goldens 1080p, 1366x768, 720p (contrast measured on goldens) |
| B14 | Minor | not refuted (Minor) | Arabic-Indic zero in Noto Naskh is a small diamond like the colon dots; 10:00 hard to read. | app/wall/wall_format.cpp, app/fonts | closed: closed as a separate item, decided by M-G2; the pictures must show ١٠:٠٠ at each resolution | closed | decided by M-G2 (wall goldens 1080p, 1366x768, 720p show ١٠:٠٠) |
| B15 | Minor | not refuted (Minor) | القائمة button is always visible on the wall, fades only to 45 %, and covers the corner ornament. | app/shell/floating_menu.cpp, main_window.cpp | 1.0.4 | open | wall goldens 1080p, 1366x768, 720p (add a golden with the button) |
| B16 | Minor | not refuted (Minor) | Block labelled 'الصلاة القادمة' can name الشروق or الليل, which are not prayers. | app/wall/wall_model.cpp, wall_strings.cpp | 1.0.4 | open | wall goldens 1080p, 1366x768, 720p |
| B17 | Minor | not refuted (Minor) | Only Regular-weight fonts bundled, hinting off; small labels are thin at distance (inferred). | app/text/text_style.cpp, app/fonts/data | closed: closed as a separate item, decided by M-G2; bold is bundled only if the spec needs it, after licence and size are stated | closed | decided by M-G2 |
| B18 | Minor | not refuted (Minor) | Reading-screen instruction is small muted footer with Latin 'Esc'; buttons appear only after mouse move. | app/slideshow/strings_ar.cpp, slideshow_overlay.h | 1.0.4 | open | wall goldens 1080p, 1366x768, 720p (slideshow goldens) |
| C1 | Major | CONFIRMED | Announcement checkbox starts unticked: saved text sends enabled:false and nothing appears on the wall. | remote/web/index.html, remote/web/app.js | 1.0.2 | open | Playwright 360 px, 130 %, 200 % font |
| C2 | Minor (was Major) | CONFIRMED | One tap on a search-result city changes the mosque location at once; generic toast; no undo. | remote/web/app.js, index.html | 1.0.3 (also: second-tap pattern that names the city; critical-reviewer) | open | Playwright 360 px, 130 %, 200 % font |
| C3 | Major | CONFIRMED | After pairing screen closes, phone says 'scan the code now shown' but no code is shown. | remote/server/remote_server.cpp, protocol.cpp, app/pairing | 1.0.2 | open | Playwright 360 px, 130 %, 200 % font + server unit test |
| C4 | Minor (was Major) | CONFIRMED | A mistyped or rotated code says 'open the pairing screen' though it is open; no rotation hint. | remote/server/protocol.cpp, pairing.cpp, remote_server.cpp | 1.0.2 (also: size S, else 1.0.3) | open | Playwright 360 px, 130 %, 200 % font + server unit test |
| C5 | Minor (was Major) | CONFIRMED | QR fallback is a 24-character Latin address plus code (bounded fix: larger grouped address and code, plus a card line). | app/pairing/pairing_overlay.cpp, strings_ar.cpp | 1.0.4 (also: rest of the finding accepted) | open | wall goldens 1080p, 1366x768, 720p (pairing golden) + source read only (card line) |
| C6 | Minor (was Major) | UNCERTAIN | Hotspot or router without internet: Android may route via mobile data; add a conditional guide line (unverified). | docs/FOR-MOSQUE-OPERATORS.md, app/pairing/strings_ar.cpp | D0 (also: conditional line 'قد يظهر على بعض هواتف أندرويد …', marked unverified; on the owner's real-device list) | open | source read only (no real device; owner's real-device list) |
| C7 | Major | CONFIRMED | At 200 % text scale the tab bar overflows; settings tab (forget phone, location) unreachable. | remote/web/app.css, index.html | 1.0.3 | open | Playwright 360 px, 130 %, 200 % font |
| C8 | Minor | not refuted (Minor) | Auth-timeout close without retryAfterSec shows the cut-off sentence 'تعذّر الدخول، حاول.'. | remote/web/app.js:196-197 | 1.0.2 (also: size S, else 1.0.3) | open | Playwright 360 px, 130 %, 200 % font |
| C9 | Minor | not refuted (Minor) | Connection-loss texts say what happened, not what to do; 13.6 px muted banner. | remote/web/app.js, app.css | 1.0.3 | open | Playwright 360 px, 130 %, 200 % font |
| C10 | Minor | not refuted (Minor) | Four messages say 'حدّث الصفحة' but the ⟳ button does not reload the page and has no word. | remote/server/protocol.cpp, remote/web/app.js, index.html | 1.0.3 | open | Playwright 360 px, 130 %, 200 % font |
| C11 | Minor | not refuted (Minor) | Error says 'فاتصل بالدعم' but nothing on phone or wall says who or how. | remote/server/protocol.cpp:41 | 1.0.2 (also: size S, else 1.0.3; likely closed together with D3) | open | Playwright 360 px, 130 %, 200 % font |
| C12 | Minor | not refuted (Minor) | Error toasts last 5 s; 70-90 character messages vanish before an elderly reader finishes (mirror of D2). | remote/web/app.js:50-56 | 1.0.2 (also: size S, else 1.0.3; follows D2: an error stays long enough to read, or until tapped) | open | Playwright 360 px, 130 %, 200 % font |
| C13 | Minor | not refuted (Minor) | One concept, three names: ربط, إقران, اقتران; الهاتف vs الجوال across phone and wall. | remote/web/index.html, app.js, app/shell, app/pairing strings | 1.0.4 | open | Playwright 360 px, 130 %, 200 % font + wall goldens 1080p, 1366x768, 720p |
| C14 | Minor | not refuted (Minor) | Phone says 'امسح رمز QR' (Latin); wall says 'الرمز' for both picture and six digits. | remote/web/index.html, app/pairing/strings_ar.cpp | 1.0.4 | open | Playwright 360 px, 130 %, 200 % font + wall goldens 1080p, 1366x768, 720p |
| C15 | Minor | not refuted (Minor) | QR route never shows the name field; phone gets a random name the operator cannot match. | remote/web/app.js, index.html | 1.0.3 | open | Playwright 360 px, 130 %, 200 % font |
| C16 | Minor | not refuted (Minor) | Clock warning promises 'tap to propose time' but only opens settings tab; time card 1054 px down. | remote/web/app.js:101-103,152 | 1.0.3 | open | Playwright 360 px, 130 %, 200 % font |
| C17 | Minor | not refuted (Minor) | After opening a dua the page stays on the library; turning pages needs 4 taps via التحكم tab. | remote/web/app.js:647-648 | 1.0.4 | open | Playwright 360 px, 130 %, 200 % font |
| C18 | Minor | not refuted (Minor) | Controls tab: slideshow card first pushes the prayer tracker below the fold; disabled buttons low contrast. | remote/web/index.html, app.css | 1.0.4 | open | Playwright 360 px, 130 %, 200 % font |
| C19 | Minor | not refuted (Minor) | Phone help lines, status and tab labels are 13.6 px against 20 px body text. | remote/web/app.css (rem sizes) | 1.0.4 | open | Playwright 360 px, 130 %, 200 % font |
| C20 | Minor | not refuted (Minor) | Previous/next arrows point toward each other in the right-to-left layout. | remote/web/index.html:79-105 | 1.0.2 | open | Playwright 360 px, 130 %, 200 % font |
| C21 | Minor | not refuted (Minor) | Evicted phone sees 'reconnect' button, then a contradicting 'pair again' screen. | remote/web/app.js:201-206, remote_server.cpp | 1.0.3 | open | Playwright 360 px, 130 %, 200 % font + server unit test |
| D1 | Major | CONFIRMED | Most error surfaces show only the error title; the hint (what to do) is dropped. | app/library/library_dialogs.cpp, location_overlay.cpp, settings_model.cpp | 1.0.3 | open | wall goldens 1080p, 1366x768, 720p (error states) + unit test (describe) |
| D2 | Major | CONFIRMED | Error toast disappears after 8 s; hint plus title is up to 29 words. | app/shell/error_presenter.h, toast_host.cpp | 1.0.2 | fixed in 1.0.2 (e9f0911, 4f7eab1) | wall goldens 1080p, 1366x768, 720p (toast golden) |
| D3 | Major | CONFIRMED | Toast says contact support but never shows who; support number empty by default. | core/errors/messages_ar.cpp, app/help, error_presenter | 1.0.2 (also: D0 docs-only part (guide/handover), D0 part: the contact is registered in Settings (F3), tab «متقدّم», row «جهة الدعم (رقم أو اسم)»; written in the guide, section 1-b step 3 and the error-message item, and in OWNER-HANDOVER, «قبل تركيب أول مسجد») | fixed in 1.0.2 (Lane W, D3: the error toast footer now says «للمساعدة اتصل بالدعم: <الرقم أو الاسم>», or «لم يُكتب رقم أو اسم للدعم بعد. اكتبه في الإعدادات ثم متقدّم» when none is registered); the guide/handover part is written (release column); the toast golden is open; a config-load-failure toast shows the none line because the defaults are loaded (accepted) | wall goldens 1080p, 1366x768, 720p + unit test |
| D4 | Major | CONFIRMED | Zone-only warning shows the same two-step repair as a wrong clock; false 'confirmed' state. | app/settings/settings_model.cpp, strings_ar.cpp, wall_strings.cpp | 1.0.3 (also: 1.0.2 for the false 'confirmed' if size S, else 1.0.3) | open | unit test (settings_model) + wall goldens 1080p, 1366x768, 720p |
| D5 | Major | CONFIRMED | Repair route is 'Windows key, type التاريخ والوقت' (14 characters) on a frameless full-screen app. | app/settings/strings_ar.cpp, core/time/time_source.h, main_window.cpp | 1.0.3 | open | wall goldens 1080p, 1366x768, 720p + unit test |
| D6 | Major | CONFIRMED | Clock warning fires only before build time or last-seen; a wrong-but-plausible date passes silently. | core/time/time_source.cpp, onboarding | 1.0.3 | open | unit test (time_source) + wall goldens 1080p, 1366x768, 720p |
| D7 | Major | CONFIRMED | A corrupt, unsigned, not-newer or foreign update stick produces no prompt and no message. | app/integration/integration.cpp:345-392 | 1.0.3 | open | unit test (integration) + wall goldens 1080p, 1366x768, 720p |
| D8 | Major | CONFIRMED | After update or rollback the screen returns with no message saying which happened. | app/integration/update_controller.cpp | 1.0.3 | open | unit test + wall goldens 1080p, 1366x768, 720p |
| D9 | Major | CONFIRMED | Name, announcement and support texts need a physical keyboard; no on-screen keyboard or alternative. | app/settings/settings_model.cpp, dialogs.cpp | 1.0.3 | open | wall goldens 1080p, 1366x768, 720p + unit test |
| D10 | Major | CONFIRMED | Forgotten PIN is fixed by creating an empty file with an exact name; no on-screen route. | docs/FOR-MOSQUE-OPERATORS.md s.7, app/integration/integration.cpp:366 | 1.0.3 | open | source read only + unit test (reset marker) |
| D11 | Minor (was Major) | CONFIRMED | About 52 of 177 error entries say reinstall (unhelpful for a table-driven data fault). | core/errors/messages_ar.cpp | 1.0.3 | open | unit test (messages catalogue) |
| D12 | Minor | not refuted (Minor) | 'Update now' pressed inside settings only sets a flag (mayExit); no feedback that it waits. | app/integration/update_controller.cpp, integration.cpp | 1.0.3 | open | wall goldens 1080p, 1366x768, 720p + unit test |
| D13 | Minor | not refuted (Minor) | USB question answerable only by Enter/Esc; no on-screen buttons; Latin 'Enter'. | app/integration/usb_prompt.cpp, strings_ar.cpp | 1.0.2 (moved from 1.0.3: built with B2, rulings 373, 374; the question has large «نعم» / «لا» buttons and the keys named in Arabic words, «زر الإدخال (Enter)» and «زر الخروج (Esc)») | fixed in 1.0.2 (983b388) | unit test + wall goldens 1080p, 1366x768, 720p |
| D14 | Minor | not refuted (Minor) | Offline with auto-update on, Advanced shows 'تعذّر فحص التحديث — انقطع الاتصال'; reads as a fault. | app/settings/settings_model.cpp, core/errors/messages_ar.cpp | 1.0.3 | open | wall goldens 1080p, 1366x768, 720p (settings golden) |
| D15 | Minor | not refuted (Minor) | Phone time panel gives 60 s with no countdown and closes silently on timeout. | core/time/time_source.h, app/settings/time_confirm.cpp | 1.0.3 | open | unit test + wall goldens 1080p, 1366x768, 720p; Playwright 360 px, 130 %, 200 % font if the phone page is touched |
| D16 | Minor | not refuted (Minor) | Time tab prints Levantine month names (تشرين الأول); the wall and phone use another set. | app/settings/strings_ar.cpp, wall_strings.cpp | 1.0.4 | open | unit test (month names) + wall goldens 1080p, 1366x768, 720p |
| D17 | Minor | not refuted (Minor) | One concept named several ways: التطبيق vs البرنامج across settings, help and wall. | app/settings, app/help, app/shell strings | 1.0.4 | open | source read only (strings grep) + wall goldens 1080p, 1366x768, 720p |
| D18 | Minor | not refuted (Minor) | Support number is the only Latin-digit item ('رمز الدعم: 1004') among Arabic-Indic digits. | app/shell/error_presenter.cpp, core/errors/catalogue.h | closed: no change: the code is read to a supporter and searched in Latin logs and the catalogue; the card says «اقرأ الرقم كما هو» | closed | no test (no change) |
| D19 | Minor | not refuted (Minor) | Selected library row: muted page count and unfilled star at 2.26:1 contrast. | app/library/library_overlay.cpp, app/theme/tokens.cpp | 1.0.4 | open | wall goldens 1080p, 1366x768, 720p (library golden) |
| D20 | Minor | not refuted (Minor) | The only mouse entry to settings is a 45 %-opacity pill after idle; cursor hides after 10 s. | app/shell/floating_menu.cpp:170, guide s.2 | 1.0.4 (also: D0 docs-only part (guide says how to bring it back)) | open | wall goldens 1080p, 1366x768, 720p + source read only (guide) |
| D21 | Minor | not refuted (Minor) | Selected settings tab differs only by fill (1.63:1), same label colour. | app/settings/settings_overlay.cpp, tokens | 1.0.4 | open | wall goldens 1080p, 1366x768, 720p (settings golden) |
| D22 | Minor | not refuted (Minor) | The 15 s 'تراجع' undo works by mouse click only; no key binding. | app/settings/feature.cpp, toast_host.cpp | 1.0.3 | open | unit test (key route) + wall goldens 1080p, 1366x768, 720p |
| D23 | Minor | not refuted (Minor) | At 720p the settings viewport shows 5.4 rows; Advanced holds ~25 rows. | app/settings/settings_model.cpp, settings_overlay.cpp | 1.0.4 | open | wall goldens 1080p, 1366x768, 720p (settings-advanced golden) |
| D24 | Minor | not refuted (Minor) | Switching off settings backup greys out export/import with no message saying why. | app/settings/settings_model.cpp:584, strings_ar.cpp | 1.0.4 | open | wall goldens 1080p, 1366x768, 720p (settings golden) |
| D25 | Minor | not refuted (Minor) | Whenever the app is not running the wall shows a wordless minaret splash (deliberate; size L). | launcher/README.md, launcher/splash/make_splash.py | 1.0.3 (also: words are drawn into the splash image at build time; the launcher shapes no text) | open | source read only + launcher test + splash image check |
| D26 | Minor | not refuted (Minor) | Lost or damaged saved-time file prints 'تاريخ الجهاز قديم' although the date may be correct. | core/time/time_source.cpp:81, app/wall/wall_state.cpp | 1.0.3 | open | unit test (time_source) + wall goldens 1080p, 1366x768, 720p |

## Decisions (ruling 371)

The director ruled on the earlier judgement list. Nothing is left open on that list.

- C4, C8, C11, C12: 1.0.2, in the phone batch. Each must be size S (all four are S in the audit), or it moves to 1.0.3. C12 follows D2's rule: an error stays long enough to read, or until tapped.
- A15, C6: D0. C6 is a conditional guide line («قد يظهر على بعض هواتف أندرويد ...»), marked unverified and placed on the owner's real-device list.
- D25: 1.0.3. Words are drawn into the splash image at build time; the launcher shapes no text.
- D18: closed, no change. The code is read to a supporter and searched in Latin logs and the catalogue. The card says «اقرأ الرقم كما هو».
- B7: 1.0.3 together with D25. A second prepared picture says the wall is restarting and whom to call, with no number baked in. Built by critical-builder and checked by critical-reviewer.
- B14: closed as a separate item; decided by M-G2. The pictures must show ١٠:٠٠ at each resolution.
- B17: closed as a separate item; decided by M-G2. Bold is bundled only if the spec needs it, after licence and size are stated.
- C2: 1.0.3, using the second-tap pattern that names the city. Checked by critical-reviewer.
- C5: 1.0.4, bounded to a larger grouped address and code plus a card line. The rest of the finding is accepted.
- B5: closed as an accepted risk (RESIDUAL-RISKS, very low), plus one card line for the power-cut case (D0).
- A11: the guide correction goes in D0 now; the installer keeping the earlier firewall answer goes to 1.0.4.

## Counts per release

Each of the 80 rows is counted once, under the release or disposition named first. "closed" = closed with a reason (no change, accepted risk, or decided by M-G2).

| release or disposition | rows (first-named) | rows with a further part here |
|---|---|---|
| D0 | 9 | 4 (A12, B12, D3, D20 docs-only parts) |
| 1.0.1 | 0 | 1 (A1, release.yml attaches the card) |
| 1.0.2 | 12 | 1 (D4 false "confirmed", if size S); includes B2 (fixed), and D13 (moved here from 1.0.3, built with B2) |
| 1.0.3 | 26 | 0 |
| 1.0.4 | 29 | 2 (A1, guide inside the installer; A11, installer keeps the earlier answer) |
| closed | 4 | 1 (B5, one card line in D0) |
| total | 80 | |

## Check: every audit id appears exactly once

Script output (python3 -I, comparing the ids in the audit result JSON with the first column of the table above, and checking that every row has a release or a closing reason):

```
audit ids: 80 unique 80
table ids: 80 unique 80
missing from table: []
extra in table: []
duplicates in table: []
rows without a release or a reason: []
OK
```
