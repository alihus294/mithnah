**Mithnah read-only audit, root and docs/ (36 files, 10,605 lines).** Paths are relative to the Mithnah repo root. Working notes with quotes: /tmp/claude-1000/s/303728979244/scratchpad/notes.md. Status key: FIXED = marked fixed in a sprint note or doc; OPEN = still listed open in the docs; DISPUTED = docs disagree; CONFLICT = docs contradict each other; UNVERIFIED = claim not checked in code in this pass (package.json, .github and src/main were out of scope for direct reading).

**Product intent & users**
- Purpose: "A free, open-source mosque display for Shia Ithna Ashari (Twelver) communities. Fully offline, global-ready, and free forever." (README.md:1-4). Windows Electron wall display for prayer times, Hijri date, events and a dua slideshow. Controlled by F-keys, a Logitech R400 presenter, and a phone on the LAN (mobile-control, port 3100).
- Users: operator/caretaker, often non-technical, with an Arabic guide (docs/FOR-MOSQUE-OPERATORS.md:1-10; README.md:44-48). Congregation views the wall, read "from 3-10 m" (docs/DESIGN-PROMPT.md:19-22) and "readable from 5+ metres" (docs/DESIGN-PROMPT.md:374). Maintainer: single, "Personal-use project. Pull requests welcome but reviewed on a best-effort basis." (README.md:152-155; CONTRIBUTING.md:97-102).
- Scope: Shia Twelver only; Sunni methods are user-selectable (CONTRIBUTING.md:7-26).
- Content rule: each dua, ziyarah or event needs a source field, exact Arabic text, a `fiqh: 'shia'` tag and scholar review (CONTRIBUTING.md:30-47). Imam line-check against printed Mafatih still pending: "Needs imam line-check against printed Mafatih before live use." (CHANGELOG.md:33-36).
- Privacy and network: no telemetry (docs/SUSTAINABILITY.md:15); offline-first, with vendor redirects and blocking gated by MITHNAH_ALLOW_NETWORK (CHANGELOG.md:123-127; README.md:141-150).
- Design constraints (docs/DESIGN-PROMPT.md): RTL, Arabic-Indic digits, no figurative imagery of prophets, imams or Allah, CSS only, CSS budget "<=20 KB". CONFLICT: REVIEW.md:35 measured 136.7 KB.
- Decisions recorded: Shia-only scope; offline-first; no telemetry; PIN-protected kiosk quit (docs/ARCHITECTURE.md:280-283).
- DECISION OPEN: whether QR and PIN appear on the wall. CHANGELOG.md:39-41 and docs/FOR-MOSQUE-OPERATORS.md:42-44 say no; docs/SUSTAINABILITY.md:125 says "App opens fullscreen with QR code, PIN". CONFLICT.
- DECISION OPEN: Friday khutbah timer and Qibla badge. ROADMAP.md:23-26 asks for them; PROJECT_BRIEF tombstones fridayKhutbahTimer and the Qibla badge (defaults.js:140-145).
- DECISION OPEN: Arabic-only mobile UI, deferred (AGENT_D_PLAN.md:174-176).
- Version: CONFLICT across docs: v0.1.5 (PROJECT_BRIEF.md), 0.5.0 (PROJECT_CONTEXT.md:47; PROJECT_REVIEW.md:4), [0.8.x] top of CHANGELOG.md:8, example 0.5.1 (RELEASE.md:31).

**Known defects**

Security and main process:
- OPEN, critical: settings PIN check is async but not awaited, so a truthy Promise lets a wrong PIN through in app:verify-settings-pin and app:kiosk-quit. Source: PROJECT_CONTEXT.md:488-498 (ipc-handlers.js:106,112,176,181; app-features.js:71). No FIX_PLAN item covers it (checked in notes).
- OPEN, critical: app:set-settings-pin does not verify the current PIN, so XSS can rotate it. Source: AGENT_A_PLAN.md:62-72; index.js:1780-1796.
- OPEN, critical: phone API mismatch. The phone UI calls /api/auth, /api/phone-dashboard, /api/tracker/command, /api/shia/catalog, /api/slideshow/open, /api/config, /api/location/set. The server defines GET /api/health, GET /api/state, POST /api/pin, POST /api/command, POST /api/slideshow/:cmd. Source: PROJECT_CONTEXT.md:360-377 and 358-378. CONFLICT with CHANGELOG.md:65-68 ("single /api/phone-dashboard endpoint").
- OPEN, high: network-policy install functions are never called (installGeolocationPermission, installOfflineNetworkPolicy, installContentSecurityPolicy; network-policy.js:91,113,149,178). Source: PROJECT_CONTEXT.md:396-400. CONFLICT with CHANGELOG.md:123-132 and SECURITY.md:52. UNVERIFIED in code here.
- OPEN, high: mobile CSP has no script-src ("default-src 'self' 'unsafe-inline'"). Source: index.js:570-578; AGENT_A_PLAN.md:37-45. CONFLICT: AUDIT_ULTIMATE.md:36-50 describes a strong CSP that PROJECT_CONTEXT.md:389 says is not installed.
- OPEN, high: sandbox:false on the main BrowserWindow (index.js:1320-1334; REVIEW.md D6-13; PROJECT_CONTEXT.md:151-158). CONFLICT on webSecurity: SECURITY.md:71-72 says false, PROJECT_CONTEXT.md:151-158 says true.
- OPEN, high: default PIN = sha256(hostname + username + 'mithnah-pin-v1'), first 6 hex digits mod 1e6, so it is deterministic per machine and user (index.js:86-102; AUDIT_ULTIMATE.md:84-94). A per-install salt is only planned (AGENT_A_PLAN.md:76-85; FIX_PLAN.md A.4). SECURITY.md:56 says "different on every install", which is misleading for copied profiles.
- OPEN, high: kiosk-quit has no rescue path; only the saved PIN works. Planned env MASJID_KIOSK_RESCUE=1 (index.js:1871-1888; AGENT_A_PLAN.md:25-33). The env name differs from the MITHNAH_ prefix (PROJECT_REVIEW.md:180).
- OPEN, high: lockout counter is keyed by IP only (index.js:600), so one NAT'd mosque Wi-Fi phone can lock out everyone (AGENT_A_PLAN.md:89-98). CONFLICT: docs/ARCHITECTURE.md:156 says IP plus cookie is implemented; PROJECT_REVIEW.md:181 says planned.
- OPEN, medium: lockout TOCTOU, count incremented after the compare (index.js:635-661; AGENT_A_PLAN.md:169-178).
- OPEN, medium: settings PIN limiter is 10 min / 8 failures (app-features.js:14-15), but mobile is 5/15. SECURITY.md:55 and CHANGELOG.md:112-114 describe 5/15 as shipped (AGENT_A_PLAN.md:157-165).
- OPEN, medium: /api/config accepts number or null for text fields, so a number silently resets mosqueName (index.js:730; AGENT_A_PLAN.md:135-153).
- OPEN, medium: GPS handoff accepts any distance (index.js:1020-1078; AGENT_A_PLAN.md:102-113). CONFLICT: docs/ARCHITECTURE.md:160 says "±50 km sanity".
- OPEN, medium: updater accepts plain http feeds (updater/index.js:252; AGENT_B_PLAN.md:72-85).
- OPEN, high, blocked on certificate: no publisher or signature validation in the updater (updater/index.js:273; AGENT_B_PLAN.md:20-35).
- OPEN, medium: settings import (importConfigFrom) silently migrates older exports; a future schemaVersion is not rejected (app-features.js:111-124; AGENT_A_PLAN.md:182-192). Also silent v1-to-v2 migration (REVIEW.md D3-15; config.js:202-233).
- OPEN, low, accepted: mobile PIN travels in the socket.io handshake without TLS (AUDIT_ULTIMATE.md:555-568, S-3; index.js:103). No HTTPS on LAN (SECURITY.md:75-76).
- OPEN, low: config temp names use randomBytes(6) (config.js:306; AUDIT_ULTIMATE.md:572-579).
- OPEN, medium: clock-skew check is planned via a HEAD to api.github.com (AGENT_A_PLAN.md:117-131). CONFLICT: docs/ARCHITECTURE.md:79 says NTP to pool.ntp.org.
- OPEN, low: MAX_ACTIVE_SESSIONS=500 evicts silently (index.js:382-396; REVIEW.md D3-11).

Main-process runtime and content:
- OPEN, high: autoContent.start()/stop() are called (lifecycle.js:100,142) but not exported (auto-content.js:82). Errors are swallowed by try/catch (PROJECT_CONTEXT.md:559-563).
- OPEN, medium: duplicated logic between index.js and lifecycle.js (single-instance lock, Chromium switches). config/constants.js is not on the path. Legacy build-output files are packaged (PROJECT_CONTEXT.md:615-620).
- OPEN, medium: remoteSessionTokens shape drift between legacy and extracted server (PROJECT_CONTEXT.md:619).
- OPEN: auto-content maps only 9 events (EVENT_TO_DECK, auto-content.js:10-28). Fatima and Hasan shahadat and 11 other imam dates are missing (AUDIT_ULTIMATE.md:203-228 UC-1). PROJECT_BRIEF.md:100 claims 4 mappings.
- OPEN: pickAutoDeck is untested (AUDIT_ULTIMATE.md:408-417 A-3).
- OPEN, high (repo hygiene): a NUL file in the repo breaks git indexing on Windows (PROJECT_CONTEXT.md:577-584).
- OPEN, medium: npm test glob excludes src/main/__tests__, which holds window-manager, lifecycle, ipc-handlers and integration tests (PROJECT_CONTEXT.md:594-611; package.json:24).
- OPEN, medium: no React, renderer, a11y or E2E tests (AUDIT_DEEP.md:439-449 NEW-T-1; AUDIT_ULTIMATE.md:632-661). No lint or format (AUDIT_DEEP.md:461-478).
- OPEN, low: console.log only, no levels or rotation (AUDIT_ULTIMATE.md:287-311 UC-4).
- OPEN, low: chunker 2 lines / 160 chars (chunker.js:26-27) does not match DuaPicker page count (DuaPicker.jsx:138; AUDIT_ULTIMATE.md:254-283 UC-3).

Elderly UX and accessibility, wall and phone:
- DuaPicker.jsx:701 window.confirm is silent in the packaged kiosk, so custom-dua delete fails. OPEN. VERIFIED 100% in VERIFICATION.md:17-61. Repeated across AUDIT_UX_CX, AUDIT_DEEP and AUDIT_ULTIMATE. Contradicts "inline modals ... kiosk-safe" (AUDIT_DEEP.md:850-865). Fix C.5.
- DuaPicker.jsx:349-353 silently slices custom dua to 200 title / 20000 body, and the textarea (DuaPicker.jsx:788-795) has no maxLength. OPEN, verified (VERIFICATION.md:399-456). Fix C.12.
- DuaPicker.jsx:65-71 localStorage.setItem has no try/catch. OPEN (AGENT_C_PLAN.md:18-29; C.1). DuaPicker.jsx:90 catch(_){} swallows quota errors (AUDIT_DEEP NEW-M-5).
- Imam-list remove button: 32x32 default, 40 in largeText, still under 44 (styles.css:3552-3553, 3729). OPEN, verified (VERIFICATION.md:345-395). Fix C.11.
- .settings__adjust-btn 40x40, no largeText override (styles.css:2727-2728). OPEN, verified (VERIFICATION.md:458-504). Fix C.13.
- .dua-picker__edit and __delete 40x40 default, 44 in largeText (styles.css:2011-2026, 3690-3691). CONDITIONAL on largeText being off (VERIFICATION.md:288-341). Fix C.10.
- .dua-picker__welcome-close 36x36 (styles.css:1871-1875). OPEN, low (VERIFICATION.md:808-850). Fix C.14.
- SalawatLine sm = 14px (Ornaments.jsx:134-135) at 6 call sites. OPEN, verified (VERIFICATION.md:65-108). Fix C.6.
- AlayhiSalam star sizes 9-11 (Dashboard.jsx:216, 246; SlideshowOverlay.jsx:506). OPEN, needs visual test (VERIFICATION.md:112-161). Fix C.7.
- .event-strip countdown-kind 10px with no override (styles.css:495-500). OPEN, medium (VERIFICATION.md:219-284). Fix C.9.
- Arabic letter-spacing: 5 wall selectors (styles.css:390, 499, 528, 711, 2265) and 5 mobile selectors (mobile-control.html:314, 333, 398, 510, 562). OPEN, verified (VERIFICATION.md:165-215, 508-534). Fixes C.8, B.7. Uppercase on Arabic at styles.css:2266 (AUDIT_DEEP NEW-V-2). .pin-badge__label (styles.css:1066) is dead code and was withdrawn.
- Mobile nav labels 11.2-15.3px (mobile-control.html:39, 273). OPEN, medium (VERIFICATION.md:538-595). Fix B.8.
- Mobile lib__tab 44px meets WCAG; recommendation only (VERIFICATION.md:599-625). Not a defect.
- PIN unlock gate has no length hint; pattern \d{4,8} (SettingsOverlay.jsx:446-459). OPEN, easy (VERIFICATION.md:698-744). Fix A.12.
- Kiosk-unlock: the primary button is the destructive "نعم، إيقاف" (Dashboard.jsx:562-573). Sprint 1 added autoFocus to cancel (SPRINT_1_NOTES.md:31-34). Visual hierarchy still OPEN (VERIFICATION.md:936-988). Fix C.15.
- Event strip auto-cycles every 12s (Dashboard.jsx:174-177). DISPUTED: UX_CX_ELDERLY.md:22 retracts it as rare; AUDIT_UX_CX.md:213-233 keeps it.
- Slideshow hint "→ السابق · التالي ←" (SlideshowOverlay.jsx:578). DISPUTED: UX_CX_ELDERLY.md:17 says correct; AUDIT_UX_CX.md:169-188 and REVIEW.md say reversed; FIX_PLAN dismissed it.
- Countdown aria-live every second (Dashboard.jsx:489-497). OPEN, very low impact (VERIFICATION.md:748-804).
- FloatingMenu fade (styles.css:3358-3372). FIXED: opacity 0.45 (AUDIT_DEEP.md:15-35).
- Focus-visible rings missing on several controls (VERIFICATION.md:1042-1078). OPEN, cosmetic.
- Settings backdrop click discards unsaved input (SettingsOverlay.jsx:409, 443, 884; REVIEW.md F-004). OPEN; same pattern DuaPicker.jsx:428.
- Pairing UI is only reachable behind the settings PIN (SettingsOverlay.jsx:1300-1322; REVIEW.md F-005). OPEN. PinBadge CSS unused (styles.css:951-1009). CONFLICT: CHANGELOG.md:60 says PinBadge.jsx was deleted; SPRINT_2_PLAN.md:81 says a new component is needed.
- HelpHint.jsx defined but not imported (REVIEW.md D2-02). OPEN.
- Phone slideshow CLOSE has a two-tap confirm (mobile-control.js:414-457). REVIEW.md D2-14 is superseded.
- Raw English error.message shown in 5 places (Dashboard.jsx:304; OnboardingOverlay.jsx:164, 179; DuaPicker.jsx:253, 368, 422; UpdateSection.jsx:73, 85; REVIEW.md D5-01). OPEN.
- Dashboard silent catches (Dashboard.jsx:51-55, 77-81, 93-98; REVIEW.md D3-18, D6-09). OPEN.
- Settings tabs lack aria-controls and arrow keys (SettingsOverlay.jsx:911-932; REVIEW.md D4-14). OPEN.
- UndoToast root announces its buttons (UndoToast.jsx:75-82; REVIEW.md D4-16). OPEN.
- Optimistic apply with no success toast; 200 ms debounce swallows the last click (SettingsOverlay.jsx:486-503, 519; REVIEW.md D3-01, D3-02). OPEN.
- Phone polls every 30 s with no socket client (grep finds none in build-output; FIX_PLAN.md B.2; REVIEW.md D3-19). OPEN.
- Phone cannot change the calculation method (index.js:695-701; REVIEW.md D3-04). Design choice, OPEN.
- Slideshow sub-page index not pushed to phone (REVIEW.md D3-05). OPEN.
- Offline searchPlaces returns [] instead of an error (ipc.js:185-188; REVIEW.md D3-13). OPEN.
- Tracker close and reset are single-tap (mobile-control.js:389-411; AGENT_B_PLAN.md:56-68). OPEN.
- Wake Lock absent on Controls tab (AGENT_B_PLAN.md:89-99). OPEN.
- No default-location warning when onboarding is skipped (AGENT_C_PLAN.md:48-65). OPEN.
- Imam-list delete has no confirm or undo (ImamListEditor.jsx:50-57, 80; REVIEW.md D2-11). OPEN.
- Arabic shadda search mismatch: "كميل" does not match "كُميل" (VERIFICATION.md:915-917). OPEN candidate, UNVERIFIED in code.
- Loading state is text only (DuaPicker.jsx:612); empty search has no recovery button (DuaPicker.jsx:630). Low.
- Honorific drift ع vs عليه السلام in arafah.json:11, faraj.json:11, kumayl.json:11 (REVIEW.md D5-06). OPEN, content.
- Method IDs shown untranslated (HelpOverlay.jsx:136, 141; REVIEW.md D5-05). OPEN.
- PIN wording: "رمز PIN" vs "رمز الدخول" (SettingsOverlay.jsx:1311; REVIEW.md D5-08). OPEN.

Fixed in working tree, uncommitted (Sprint 1 and Sprint 2):
- prefers-reduced-motion block added (styles.css:60-67). FIXED (SPRINT_1_NOTES.md:15-20).
- Slideshow root aria-live removed; sr-only page counter added (SlideshowOverlay.jsx:336, 342). FIXED (SPRINT_1_NOTES.md:22-27).
- Focus traps and restore added to kiosk modal, SettingsOverlay gates, SlideshowOverlay, HelpOverlay, OnboardingOverlay (188) and FirstRunTour (85). FIXED (SPRINT_1_NOTES.md:29-61).
- Form labels bound with htmlFor (SettingsOverlay.jsx:133-149; DuaPicker.jsx:686, 698). FIXED (SPRINT_1_NOTES.md:73-78).
- Status roles: SettingsOverlay.jsx:912-916, DuaPicker error role, PrayerTracker.jsx:320 role=alert, Dashboard.jsx:444 next-prayer live region. FIXED (SPRINT_1_NOTES.md:66-91).
- Light-theme tokens darkened (mithnah-design.css:116, 117, 119, 123; text-faint at #6e6856 deviates from the REVIEW value). FIXED (SPRINT_1_NOTES.md:93-98, 145-166). OPEN minor: --m-accent-glow still old RGB (mithnah-design.css:126; SPRINT_1_NOTES.md:176-178).
- Auto-hide timers raised to 10 s (SlideshowOverlay.jsx:150, 158; PrayerTracker.jsx:124, 132). FIXED (SPRINT_2_NOTES.md:23-35).
- PIN-gate close copy إلغاء to إغلاق (SettingsOverlay.jsx:440). FIXED (SPRINT_2_NOTES.md:37-42).
- Lockout copy in minutes (mobile-control.js:107, 168). FIXED (SPRINT_2_NOTES.md:44-49).
- Update percent in Arabic digits and ٪ (UpdateBadge.jsx:51; UpdateSection.jsx:95). FIXED (SPRINT_2_NOTES.md:51-56).
- Dua-picker icon targets raised to 48 floor; body line-height 1.55 to 1.7 on three selectors. FIXED (SPRINT_2_NOTES.md:58-74).
- Test state: 84 pass, with 21 (Sprint 1) or 10 (Sprint 2) failing for missing adhan (SPRINT_1_NOTES.md:106-110; SPRINT_2_NOTES.md:84-86).

Doctrinal and content (human decisions, no code change proposed):
- ﷺ glyph used in 13 places (hijri-events.js:26, 32, 33, 40, 43; tasbih.js; chunker.js:38; REVIEW.md D5-03). Decision OPEN.
- Hadith chain citation in PrayerTracker.jsx:396-403 (REVIEW.md D5-04). Decision OPEN.
- Hijri event dates with competing traditions: imam-hadi-shahadah (Dhul-Hijjah 3 / Rajab 3 / Jumada al-Akhirah 25); masumah-shahadah (Dhul-Qa'dah 10 / Rabi al-Akhirah 12); imam-sajjad-birth (Sha'ban 5 / Jumada al-Awwal 15) (AGENT_D_PLAN.md:156-164). Send to scholar.
- "مضاف من القائم" wording ambiguous (DuaPicker.jsx:283, 318; REVIEW.md D5-09). Operator decision.
- Imam line-check against printed Mafatih pending (CHANGELOG.md:33-36; AUDIT_ULTIMATE.md D-1). OPEN.
- Hijri events coverage unverified (AUDIT_ULTIMATE.md D-2). Adhan accuracy vs Iraqi Awqaf not verified (D-3).

Performance:
- useClock ticks every second on the wall even when hidden (Dashboard.jsx:23-30; VERIFICATION.md:1081-1101). Mobile pauses polling (mobile-control.js:777-794). Low.
- Twelve dua JSON files read synchronously at require, about 395 KB (shia-content/duas.js:33-59; REVIEW.md D6-01). JSON.parse(JSON.stringify) per call (shia-content/index.js:11-21, 78; D6-02). OPEN.
- useIdleVisibility attaches 5 document listeners and re-arms on mousemove (useIdleVisibility.js:23; AUDIT_DEEP NEW-M-2). OPEN.
- Dashboard re-renders on every tick with no memo (AGENT_C_PLAN.md:31-46). OPEN.
- customByTab rebuilt on each setState (DuaPicker.jsx:220-238; AUDIT_UX_CX T-1). OPEN.

Styling and tokens:
- styles.css is 3,700 to 4,245 lines depending on the audit (PROJECT_REVIEW.md:77; REVIEW.md:141; AUDIT_DEEP.md:689). CSS measured at 136.7 KB vs 20 KB budget (REVIEW.md D1-01). OPEN.
- Shipped tokens diverge from DESIGN-PROMPT §4 (bg, fonts Aref Ruqaa/Reem Kufi/Inter vs Changa/Tajawal/Be Vietnam Pro; REVIEW.md:342-360). OPEN.
- 52 inline style objects across 11 components; both Material Symbols and Font Awesome loaded (REVIEW.md D1-07, D1-09; index.html:41, 43). OPEN.

Documents referenced but missing (NOT FOUND in the repo root listing):
- docs/SECURITY-NOTES.md (SECURITY.md:64-65, 76).
- GOVERNANCE.md (CONTRIBUTING.md:104-106; docs/SUSTAINABILITY.md:98).
- DESIGN_PLAN.md (REVIEW.md:259, 298).
- TROUBLESHOOTING.md (REVIEW.md:261).

**Requested features / roadmap**
- ROADMAP.md:11-15: phone settings UI for method, madhab and location. OPEN.
- ROADMAP.md:16-19: EV code-signing evaluation, about $250-500/yr. OPEN.
- ROADMAP.md:23-26: Qibla, mosque announcements, Friday khutbah timer. OPEN. Conflicts with retired defaults (defaults.js:140-145).
- ROADMAP.md:27-30: user-supplied method profiles in prayer-config.json. OPEN.
- ROADMAP.md:31-33: Qibla screen via adhan.Qibla. OPEN.
- ROADMAP.md:34-36: adhan audio clip (CC0, none today). Deferred to v0.3+ (AGENT_D_PLAN.md:166-168).
- ROADMAP.md:37-39: Ramadan iqama timetable import (CSV or iCal). OPEN.
- ROADMAP.md:43-57: Linux build (AppImage/deb), Raspberry Pi, companion Android app (Capacitor), multi-display, merge build-output into src. Long-term.
- ROADMAP.md:61-67: rejected: community certificate, hosted prayer API, paid tier.
- Imsak and last-isha indicators: feature request for v0.2 (AGENT_D_PLAN.md:170-172).
- Hotspot setup for no-Wi-Fi sites (docs/FOR-MOSQUE-OPERATORS.md:87-101): claimed, UNVERIFIED.
- Planned but out of sprint scope (SPRINT_2_PLAN.md:79-86): PinBadge pairing UI (F-005); FloatingMenu idle fade (D2-12); dark text-faint on raised surfaces (D4-13); settings dirty-input guard (D2-07); honorific drift; مضاف wording.
- FIX_PLAN Round 1 (A 11 items, B 6, C 4, D 8) and Round 2 (A.12, B.7-B.8, C.5-C.15) are all still planned, not done (FIX_PLAN.md:61-880). Sprints 1 and 2 are done but uncommitted.
- Open decisions list: REVIEW.md:295-304 (10 items, including ﷺ, hadith, مضاف, DESIGN_PLAN, CSS budget, token drift, CHANGELOG versions, PinBadge, pairing guard, sandbox).

**UX requirements**
- Wall: fullscreen kiosk; dark default, light default on phone (docs/DESIGN-PROMPT.md:379-380). Clock dominant; next-prayer below clock; prayer row at bottom (DESIGN-PROMPT.md:108-120). Prayer cells: six (FOR-MOSQUE.md:39; PROJECT_BRIEF.md:103) vs five (AUDIT_ULTIMATE.md:781). CONFLICT.
- Legibility: text readable from 5 m (DESIGN-PROMPT.md:374). Floors: 16px text, 44px targets (WCAG 2.5.5 AAA), 48px base (Material), 64px elderly in largeText (SPRINT_2_PLAN.md:7-21). largeText defaults ON (defaults.js:159).
- Idle chrome: auto-hide at least 10 s (SPRINT_2_PLAN.md:15-16; SPRINT_2_NOTES.md:23-35).
- Keyboard and presenter: Right, Space, PgDn next; Left, PgUp prev; Home, End; B or . blank; Esc close; Logitech R400 HID (FOR-MOSQUE.md:62-68; DESIGN-PROMPT.md:161-166). F1 help, F3 settings, F4 duas, F5 tracker, Ctrl+=/-/0 zoom (FOR-MOSQUE.md:50-56).
- Slideshow: DOM-measured pagination; blank (B) fades body and keeps the title (DESIGN-PROMPT.md:175-177).
- Arabic typography: no letter-spacing or uppercase on Arabic; Arabic-Indic digits; body line-height 1.7 on dense surfaces (SPRINT_2_NOTES.md:67-74).
- Accessibility: focus trap and restore in every overlay; Esc closes; role and aria rules; reduced-motion honoured; focus-visible ring on all controls.
- Confirmations: no window.confirm; inline modals only; destructive actions with undo or two-tap (UndoToast; mobile two-tap at mobile-control.js:414-457).
- Destructive button hierarchy: cancel is primary, destructive is secondary (VERIFICATION.md:936-988).
- Onboarding: three steps, PIN, then marja, then GPS (FOR-MOSQUE.md:105-130).
- Phone: PIN 4-8 digits with hint; reveal PIN auto-masks after 20 s (mobile-control.js:668-699); 429 copy in minutes; live updates via socket.io; wake lock on Controls; GPS relocation confirm when moved more than 500 km (AGENT_A_PLAN.md:102-113; AGENT_B_PLAN.md:103-112).
- Errors: friendly Arabic messages with retry; no raw English (REVIEW.md D5-01).
- Defaults warning: badge when location is the Najaf default (AGENT_C_PLAN.md:48-65).
- Clock-skew toast when the system clock is more than 5 min off (AGENT_A_PLAN.md:117-131; AGENT_C_PLAN.md:69-80).
- Content: custom dua must not truncate silently; counter at 18000 chars (FIX_PLAN.md:815-829 C.12).
- Decision OPEN: whether QR and PIN appear on the wall (see Product intent).

**Release/update/signing process**
- Build: electron-builder NSIS, Windows x64; asar true (package.json:83); oneClick true (package.json:73; AUDIT_DEEP NEW-T-4). Needs Developer Mode or elevated shell (README.md:80-87; PROJECT_REVIEW.md:325-326). Installer name conflicts: "Mithnah.Setup.X.Y.Z.exe, ~170 MB" (FOR-MOSQUE.md:22) vs "Mithnah Setup X.Y.Z.exe (~165 MB)" (README.md:80).
- CI: test.yml (ubuntu and windows, Node 22); build.yml (workflow_dispatch); release.yml (tag v*.*.*, electron-builder publish to GitHub Releases) (PROJECT_BRIEF.md:116-121). Node CONFLICT: engines ">=20.10.0 <23" (PROJECT_CONTEXT.md:22) vs CI 22 vs SignPath "pinned Node 20.x" (SIGNPATH-APPLICATION.md:79-82).
- Release steps (RELEASE.md:22-60): npm test; npm version X --no-git-tag-version; commit "chore(release): vX"; local npm run dist:win dry run; annotated tag; push main and tag; CI builds; release created as DRAFT and published by hand.
- Rollback: mark pre-release, ship a higher hotfix, never reuse a version (RELEASE.md:64-75). Says "Auto-install on app quit" (RELEASE.md:71) with no matching setting in the brief. UNVERIFIED.
- Update cadence CONFLICT: "within 6 hours" (RELEASE.md:57-59; SUSTAINABILITY.md:79) vs daily at local 00:00 (AUDIT_ULTIMATE.md:168-179; PROJECT_BRIEF.md:144) vs manual "update now" with "قريباً: تحديث تلقائي" (FOR-MOSQUE.md:183-185).
- Updater: off by default; MITHNAH_AUTO_UPDATE=1 opt-in; feed via MITHNAH_UPDATE_FEED or GitHub (PROJECT_CONTEXT.md:411-419; README.md:35-36). http allowed today (B.4 OPEN). No signature validation (B.1, blocked on certificate).
- Signing: none yet. Unsigned installs show "Windows protected your PC" (FOR-MOSQUE.md:24-28; RELEASE.md:9-13). SignPath application is a draft, not submitted (SIGNPATH-APPLICATION.md:3-4); owner and commit fields are placeholders (SIGNPATH-APPLICATION.md:12, 66-71). Prerequisites: public repo, LICENSE, at least one commit per month, reproducible CI (SUSTAINABILITY.md:34-39). Fallbacks: Azure Trusted Signing about $10/month, Certum EUR30/yr (SUSTAINABILITY.md:56-61). Unsigned loses about 70% of users (same source).
- Planned pipeline steps (AGENT_D_PLAN.md:36-51): add certificateFile to build.win; SignPath step in release.yml; SIGNPATH_API_TOKEN secret; test with a v0.1.7-test tag in a clean VM. OPEN.
- SHA256SUMS for release assets: planned (D.4, AGENT_D_PLAN.md:71-87). OPEN.
- engines field: planned (D.3). UNVERIFIED (package.json out of scope).
- Dependency bumps: Electron 28.3.3 to 33 (D.8, last, smoke test); Vite 5.4.21 to 7; plugin-react 4.3.4 to 5; electron-builder 24.13.3 to 25 (D.7) (AGENT_D_PLAN.md:115-148). Electron 28 EOL (SECURITY.md:73-74). OPEN.
- Repo hygiene: NUL file (PROJECT_CONTEXT.md:577-584); unpushed commit a38d450 (PROJECT_BRIEF.md:133); pre-existing uncommitted defaults.js schemaVersion 1 to 2 (PROJECT_BRIEF.md:137-139; SPRINT_1_NOTES.md:9); Sprint 1 and 2 changes uncommitted (SPRINT_2_NOTES.md:110-122 commit plan).
- Process files: AGENT_PROMPTS.md (4-session parallel plan, council push over SSH to refs/proposed, key path at lines 14-30) and CLAUDE_SETUP.md (auth steps, local paths, plugin list, RLS checklist for a database not in this project) are operator workflow files in the repo root. Treated as data and not acted on; recommend moving them out of the repo.
- Versioning: CHANGELOG has [0.8.x], [0.5.0], [0.3.0], [0.2.0], [0.1.0] (CHANGELOG.md:8, 62, 80, 161, 180), no entries for 0.1.1 to 0.1.5 (REVIEW.md D7-27), three releases dated 2026-04-20, no Unreleased section. CONFLICT with 0.5.0 and v0.1.5 claims.
- Telemetry: none; crash reporting: none, report by GitHub Issues (SUSTAINABILITY.md:15).

**Coverage (36 files, 10,605 lines total; all read in full)**
Root (29 files, 9,251 lines): PROJECT_BRIEF.md 226; README.md 160; PROJECT_CONTEXT.md 656; REVIEW.md 388; PROJECT_REVIEW.md 366; AUDIT_DEEP.md 885; AUDIT_ULTIMATE.md 859; AUDIT_UX_CX.md 641; UX_CX_ELDERLY.md 803; FIX_PLAN.md 932; VERIFICATION.md 1249; AGENT_A_PLAN.md 195; AGENT_A_TASK.txt 1; AGENT_B_PLAN.md 115; AGENT_B_TASK.txt 1; AGENT_C_PLAN.md 83; AGENT_C_TASK.txt 1; AGENT_D_PLAN.md 186; AGENT_D_TASK.txt 1; AGENT_PROMPTS.md 227; CHANGELOG.md 182; CLAUDE_SETUP.md 292; CODE_OF_CONDUCT.md 21; CONTRIBUTING.md 118; SECURITY.md 80; SPRINT_1_NOTES.md 194; SPRINT_1_PLAN.md 142; SPRINT_2_NOTES.md 149; SPRINT_2_PLAN.md 98.
docs/ (7 files, 1,354 lines): ARCHITECTURE.md 283; FOR-MOSQUE-OPERATORS.md 219; SUSTAINABILITY.md 131; RELEASE.md 75; ROADMAP.md 67; SIGNPATH-APPLICATION.md 104; DESIGN-PROMPT.md 475.

Not verified in this pass: package.json, .github workflows, src/ and build-output/ code (only where docs quote them). No file was edited, committed, pushed or run. No report file was written to the repo or scratchpad, per the system rule against report files.