# Mithnah rebuild: director verdict (architecture + plan)

All six spec files were read in full. Nothing was built or run beyond read-only checks, so every size, RAM and install-time figure below is labelled measured, cited or estimate.

## 1. Decision

**Stack: C++17 + Qt 5.15.2 Widgets, one 32-bit MinGW 8.1 build, supported floor Windows 7 SP1 through Windows 11 (x86 and x64).** The wall UI is painted with QPainter in software (no GPU dependency), text is shaped by Qt's bundled HarfBuzz, and the phone remote stays a small web page served by an embedded HTTP + WebSocket server. A tiny Win32 launcher supervises the app and applies updates. Installer is NSIS.

**This is conditional on the Phase 0 gate (section 4). The pre-decided fallback is Electron 22 ia32.** Phases are ordered so stack-neutral work survives a switch.

Why this stack:
- **Windows floor:** Qt 5.15 officially lists Windows 7, 8.1, 10 and 11 on x86 and x86_64 with MinGW 8.1 (https://doc.qt.io/qt-5/supported-platforms.html). Official 5.15.2 `win32_mingw81` binaries exist, built for Windows 7 (https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/qt5_5152/qt.qt5.5152.win32_mingw81/).
- **No prerequisites:** MinGW builds need only the in-box `msvcrt.dll` plus three small runtime DLLs we ship. No .NET, no VC++ redistributable, no WebView.
- **Arabic:** HarfBuzz-NG is Qt 5's default shaper (https://code.qt.io/cgit/qt/qtbase.git/commit?id=7304c9a4e800f803221f99d5768ced03ca354654). The Windows plugin documents `fontengine=freetype` (https://doc.qt.io/qt-5/qguiapplication.html), which should give identical glyphs on Windows 7/10/11 and Linux CI. Neither is proven on the shipped binary yet; that is gate 0a.
- **One port for the remote:** `QWebSocketServer::handleConnection(QTcpSocket*)` exists since Qt 5.9 (https://doc.qt.io/qt-5/qwebsocketserver.html), so HTTP and WebSocket can share a port.
- **Dev loop:** the dev box is Ubuntu 24.04 with no cmake, Qt, MinGW or Wine installed. Qt 5.15 is installable there (apt candidate 5.15.13), so agents can build, run offscreen and screenshot. Windows artifacts come from GitHub Actions (the repo has `.github/workflows`).

Honest caveats:
- **Frozen foundation.** The 5.15.2 binaries date from November 2020. Every Windows 7-capable option except .NET Framework is frozen, so "EOL" is not what separates Qt from Electron 22; footprint is.
- **LAN-facing Qt code** is only `QTcpServer`/`QTcpSocket` and `QWebSocketServer`. The Qt advisories I found for 5.15 concern TLS, the HTTP client and HTTP/2, none of which we use (https://wiki.qt.io/List_of_known_vulnerabilities_in_Qt_products). Phase 0 re-checks that list against the modules we ship.
- **Licence:** Qt is LGPLv3; we link dynamically and ship the licence text plus a Qt source offer (https://www.qt.io/licensing/open-source-lgpl-obligations). The app itself can stay MIT.
- **XP/Vista are out.** Qt removed them in 5.7; 5.6 (2016) is the last (https://code.qt.io/cgit/qt/qtbase.git/tree/dist/changes-5.7.0). Supporting XP would mean a 2016 toolkit and compiler for a negligible install base. Windows 8.0 is untested by Qt and unlisted; we treat it as best-effort.

### Size and install-time expectations

| Stack | Installer | On disk | RAM idle | Install time on a weak HDD PC | Status of figures |
|---|---|---|---|---|---|
| Qt 5.15 Widgets (pick) | 12–18 MB | 30–40 MB | 30–60 MB | under 20 s | all estimate until Phase 0 |
| Electron 22 ia32 | 60–70 MB | ~230 MB | 150–250 MB | 1–2 min | runtime zip 91.2 MB **measured** (GitHub release asset); rest estimate |
| Tauri + fixed WebView2 109 | 150 MB+ | "over 250 MB" runtime | Chromium-class | minutes | 250 MB **cited** (Microsoft); rest estimate |
| .NET Framework 4.8 WPF | 5–10 MB app | small | 60–120 MB | seconds on Win10/11; framework install first on Win7 | estimate |

### Rejected alternatives

| Alternative | Disqualifying fact |
|---|---|
| Electron 22 | Last version for Windows 7/8/8.1 (https://www.electronjs.org/blog/windows-7-to-8-1-deprecation-notice). Works, but the runtime alone is 91 MB zipped; kept as fallback only. |
| Current Electron | Electron 23+ does not run below Windows 10 (same source). |
| Tauri 1/2 | WebView2 ended Windows 7/8.1 support at v109 (https://blogs.windows.com/msedgedev/2022/12/09/microsoft-edge-and-webview2-ending-support-for-windows-7-and-windows-8-8-1/); fixed runtime is "over 250 MB" (https://learn.microsoft.com/en-us/microsoft-edge/webview2/concepts/distribution); Rust's Windows 7 targets are Tier 3. |
| Rust GUIs (Slint, egui, iced) | Rust 1.78+ requires Windows 10; `*-win7-windows-msvc` targets are Tier 3, not built or tested (https://blog.rust-lang.org/2024/02/26/Windows-7/). I found no citable source on their Arabic shaping, so I do not claim one. |
| Qt 6 | Requires Windows 10 1809+ (https://doc.qt.io/qt-6/supported-platforms.html). |
| .NET Framework 4.x WPF/WinForms | No 4.x is in-box on Windows 7 (https://learn.microsoft.com/en-us/dotnet/framework/install/versions-and-dependencies), so offline Win7 PCs need a framework install first; also cannot be run or screenshotted on the Linux dev box. |
| Modern .NET | .NET 8 supports Windows 10 1607+ only (https://github.com/dotnet/core/blob/main/release-notes/8.0/supported-os.md). |
| Flutter desktop | Windows 10/11 only; "Unsupported: 8 and earlier" (https://docs.flutter.dev/reference/supported-platforms). |
| Sciter | Free tier is closed binary, source is paid (https://sciter.com/prices/); wrong foundation for an MIT project with one maintainer. |
| C++ Win32 + Direct2D/DirectWrite | Not researched; rejected on judgement: every settings form, list and layout would be hand-built, and rendering would differ per Windows version. |
| Qt via Python/Rust bindings | Adds a second frozen runtime (Python 3.8 for Win7, from memory) or the Tier 3 Rust problem. |

## 2. Architecture

**Processes**
- `launcher.exe`: Win32 only, no Qt. Holds the single-instance lock, starts the app, watches a heartbeat, restarts on crash or hang with backoff, applies staged updates and rolls back. Its logic is a portable state machine with injected filesystem and process interfaces, so it is tested on Linux.
- `app\mithnah.exe`: one GUI process. Core, UI and server share the main-thread event loop, so config mutations are serialized with no locks. Content loading and update verification run on a worker thread.

**Modules and boundaries**
- `core/` (QtCore only, no GUI): prayer, time, hijri, events, config, content, slideshow, tracker, security, update.
- `app/` (Widgets): shell with one overlay manager (one keyboard owner, one Esc order), wall, slideshow, settings, onboarding, library, tracker, pairing, theme tokens.
- `remote/`: server (C++), phone page (plain HTML/CSS/JS, no build step, compiled into resources), and one protocol schema file that both sides are tested against.

**Single source of truth**
- One `ConfigStore` in core: strict schema with numeric bounds, one `changed` signal carrying the diff, undo stack of 10 that excludes security and onboarding fields and coalesces rapid edits.
- One `AppState` (slideshow, tracker, pairing, update state). The wall binds to it and the phone receives the same pushes. Slideshow pages, not base slides, are the unit, so wall and phone always agree on "page X of Y".

**Time model**
- Config stores the mosque's IANA zone; the app bundles TZif data (RFC 8536) and never uses Windows' timezone database or ICU.
- The Windows wall clock is treated as truth, because that is what a caretaker can see and fix. UTC is derived from it with the bundled rules.
- A plain Arabic warning appears when Windows' offset disagrees with the bundled rules, or when the date is earlier than the build date or the last-seen timestamp (dead CMOS battery).
- A paired phone can correct the time in one tap; this replaces the NTP check, which cannot work offline.

**Persistence**
- Data lives in `%APPDATA%\Mithnah`: `config.json`, `secrets.json` (PIN hash, device tokens; never sent to UI, phone or export), `session.json`, `custom-content.json`, `logo.png`, `logs/`, `backups/`.
- Writes go temp file → flush → atomic replace, keeping the last good copy. A corrupt file falls back to the last good copy; a transient read error is retried, never treated as corruption. A future-schema file is never overwritten.
- Seven daily backups plus one before every migration.
- Crash-resume: `session.json` restores the open deck and page if the last update is under 30 minutes old.

**Security**
- Settings PIN: 4–8 digits, PBKDF2-HMAC-SHA256, awaited verification, fail closed, persistent rate limit, separate "is a PIN set" query. Changing or clearing requires the current PIN.
- Forgotten PIN: a marker file on a USB stick plus on-wall confirmation resets it. No environment variables.
- Pairing: on-demand screen showing a QR with a one-time token (valid 2 minutes) and a 6-digit fallback code, 5 attempts per code. Success issues a 256-bit device token, stored hashed, listed and revocable in settings.
- Every WebSocket message requires the token. Origin and Host are checked on upgrade. HTTP serves only fixed embedded resources.
- Wall-only actions: PIN changes, config import, quit, update install. Phone may control slideshow, library, tracker, announcement text, Hijri correction, location and time sync.
- No TLS on the LAN (accepted, documented). The server binds to private IPv4 interfaces only.

**Install and privilege model**
- Per-user install to `%LOCALAPPDATA%\Programs\Mithnah`, so updates never need elevation.
- The installer requests elevation once to add a Windows Firewall allow rule for the app exe (local subnet, private and public profiles). If declined, the app still works and the pairing screen explains the one prompt Windows will show.
- The exe path is stable: updates swap the `app\` directory by rename, so the firewall rule and autostart entry stay valid.
- Autostart is an HKCU Run entry pointing at the launcher. Recovery after a power cut also needs BIOS "power on after AC loss" and Windows auto-login; the operator guide covers both.
- The app blocks display sleep and suppresses Windows crash dialogs.

**Offline policy**
- The app makes no network requests except the optional update check. Online place search (Nominatim, Overpass) is replaced by a bundled offline city database.

**Updates**
- One package format, `.mup`: a zip plus a manifest of SHA-512 file hashes, signed with Ed25519 (vendored Monocypher; public key compiled in, with a second slot for rotation). Built by our own `tools/update` script.
- Two kinds: full (works from any version, recommended for USB) and file-level delta (only changed files). Qt DLLs, fonts and usually content do not change, so a typical delta is the app exe, roughly 1–2 MB (estimate). Binary diffing is not needed at this size.
- Online: a signed `latest.json` over HTTPS, fetched with Windows' own WinINet so we ship no TLS library. Downloads resume with HTTP Range and per-file hashes. On Win7 machines without TLS 1.2 the check fails quietly and USB remains.
- USB: the app notices a `.mup` on an inserted drive, verifies it and shows a large Arabic prompt.
- Apply: verified files wait in `staging\`. The app picks a quiet moment (no slideshow or tracker open, not within 10 minutes before or 30 after a prayer, preferably 02:00–03:30, or next start). The launcher builds `app.new\`, verifies every hash, then renames `app → app.old`, `app.new → app`, with a journal so a power cut at any step completes or reverts.
- Rollback: the new version must report healthy within 60 seconds; otherwise the launcher restores `app.old`, restores the pre-update config snapshot and marks the version bad.
- Existing tools do not fit: none I know of does USB + delta + rollback without elevation or .NET (from memory, not researched).

**Self-recovery and logging**
- Launcher restart on crash or hang; optional weekly restart in the quiet window.
- Rotating logs (5 × 1 MB). Users only ever see friendly Arabic messages with a short support code.
- A "save diagnostics to USB" button exports logs and config without secrets. No telemetry.

**Content**
- Source of truth stays reviewable JSON in `content/decks/`, with per-deck `reviewed` metadata. A build step validates and packs it into one compressed file with an index; decks load lazily.
- Search uses a folded form (no tashkeel, unified alef/ya/ha), so "كميل" finds "كُميل".

**Testing**
- **Prayer fixtures, layer 1:** generated once by Node from adhan 4.4.3 under several `TZ` values and committed. Many cities (high-latitude summer, southern hemisphere, far-from-UTC), all 15 methods, both madhabs, with `Rounding.None` and `Nearest`. The C++ API takes a civil date and returns UTC instants, so tests do not depend on the machine's zone.
- **Prayer fixtures, layer 2:** generated from the old `calculator.js` itself for shar'i midnight, maghrib delay and adjustments.
- **Tolerance:** adhan floors to whole seconds before rounding, so results must match to the second; a case whose unrounded value sits within a hair of a boundary is listed and judged by the critical reviewer, not silently tolerated.
- **Timezone:** golden against Node's Intl for every bundled zone across DST edges.
- **Hijri:** golden against the Umm al-Qura table and ICU `islamic-civil`.
- **Config:** real temp directories; corruption, migration and power-cut simulation.
- **Server:** real sockets; an auth matrix proving every command fails without a token; malformed input under ASan.
- **Contract:** Playwright drives the real phone page against the real app binary. This is the test that would have caught the old dead remote.
- **Launcher:** fault injection at every step of apply and rollback.
- **UI:** offscreen screenshot goldens. A soak test runs two simulated years through an accelerated clock and checks memory stays flat.
- **CI:** the suite runs on Linux and on the Windows 5.15.2 build; Linux goldens are pinned to 5.15.2. Workers are told MinGW 8.1's C++17 gaps (from memory: `std::filesystem` is unreliable; use Qt classes).

**Repo layout**
```
core/  app/  remote/{server,web,protocol}/  launcher/
content/{decks,events.json,marjas.json,methods.json,cities.json,tz,fonts}/
tools/{golden,content,update}/  tests/{unit,golden,integration,e2e,visual,soak}/
packaging/nsis/  docs/
```
The old Electron code is archived under a tag, not carried along.

## 3. Keep, change, drop

**Keep as specified**
- Method parameters (Jafari 16/14/4, JafariWide 18/14/4, QatifShia 15.5/90/4, Tehran 17.7/14/4.5) and all Arabic method strings.
- Shar'i midnight computed before the maghrib delay; delay 0–60; per-prayer adjustments; madhab; `Auto` with region priority; polar guard.
- Five-step next-prayer sequence with the `>=` rule; 5-cell Shia row.
- Occasion theming and override; maghrib pivot; event strip; announcement marquee; undo-10 with Arabic diffs; onboarding; F1/F3/F4/F5 and presenter keys; rakah tracker and Tasbih al-Zahra; logo upload; config export/import; Qibla computation; alias table and display order; two-tap destructive actions on the phone; burn-in drift; large-text default.

**Change (deviations from must-keep lists, with consequence)**
- **PIN hash:** scrypt → PBKDF2 (Qt has no scrypt). Old hashes are dropped and the operator sets a new PIN. The old PIN never worked anyway.
- **Online place search:** replaced by an offline city database (GeoNames is my suggestion; licence and size not yet verified). The roughly 110-city list with wrong coordinates (Karaj, Tyre, Hail, Kerman) is replaced, not ported.
- **NTP clock-skew check:** replaced by the offline time checks and phone time sync above.
- **Chunker (2 lines/160 chars) plus DOM repagination:** replaced by one deterministic paginator, default two lines per page, so the page badge, wall and phone agree.
- **Phone GPS handoff:** cannot work as built. Browsers allow geolocation only in secure contexts (https://developer.mozilla.org/en-US/docs/Web/API/Geolocation_API), and the page is plain HTTP on a LAN IP; wake lock has the same limit (https://developer.mozilla.org/en-US/docs/Web/API/Screen_Wake_Lock_API). My pick: the phone chooses a city from the offline list or types coordinates. I reject self-signed HTTPS because of the browser warning page. See question 5 for an optional GPS route.
- **50 km location guard:** becomes a confirmation, never a block (it currently breaks first-run setup).
- **Custom duas:** move from browser storage into the data folder so backup covers them; the old export format (`mithnah.custom-content` v2) is importable.
- **Marja presets:** become data; choosing one suggests a method and asks, instead of silently overwriting the operator's method.
- **Kiosk lock:** implemented for real (close requires the PIN). It is not an OS-level kiosk; Alt+Tab and the Windows key remain.
- **Auto-content:** implemented properly as "today's dua" (suggestion card, optional auto-open), with the mapping tables kept.
- **Zoom levels:** replaced by one text-size setting.

**Drop**
- All environment variables, hard-coded PIN and per-device PIN derivation, light theme, UI zoom keys, PowerShell hotspot detection (keep guidance and the settings deep link), duplicate calendars `intl-islamic` and `islamic-tbla`, dead helpers, the 4.3k-line CSS, string-grep tests, agent plan files.

**Needs the owner or a religious reviewer**
- **Hijri default.** I checked ICU 78 on this machine: the old "jafari" calendar is ICU's astronomical `islamic`, which differs from Umm al-Qura on sampled dates and runs a day ahead (for example 24 May 2020 shows 2 Shawwal versus 1 Shawwal). My recommendation: `jafari` uses the Umm al-Qura table as its base. The operator's ±1 correction applies to the current month only and expires at month end. Precedence: operator correction > month-start data shipped in an update > base table. The old global offset is discarded on migration with a notice.
- **QatifShia isha.** In adhan 4.4.3 `ishaInterval` is added to sunset, not to the 4° maghrib, although the old comment says "after maghrib". The port reproduces adhan; a scholar should confirm which is intended.
- **Angle-based maghrib** is used by adhan only when it falls between sunset and isha. Reproduced; noted for review.
- **Event dates:** imam-hadi-shahadah, masumah-shahadah, imam-sajjad-birth, prophet-hijra; missing events such as the shahadah of Imam Hasan al-Askari.
- **Marja list and methods:** unsourced.
- **Incomplete texts:** ziyarat arbaeen, al-hujja and jamia-kabira and the asr taqib end in "…". They ship hidden until completed and reviewed.
- **Persian letters** in 11 files (1,382 slides): ھ/ہ → ه is mechanical; ی can be ي or ى, so the tool produces a review list rather than replacing blindly.
- **Wording:** ﷺ glyph use, the hadith citation, "مضاف من القائم".
- **Imam line-check** against printed Mafatih: still pending for the whole corpus.

## 4. Phase plan

Critical areas here: prayer math, timezone, Hijri, PIN/auth/LAN server, persistence and migration, launcher and updater.

| Phase | Deliverable | Done-criteria (deterministic) | Depends on | Workers |
|---|---|---|---|---|
| 0. Gate | Throwaway spikes + stack-neutral fixtures | see below | none | 2 builder, 1 critical-builder, 1 reviewer |
| 1. Foundations | CMake/CI skeleton; content pipeline and pack; protocol schema; city, tz, events, marja data files | CI green on Linux and Windows; 542 decks validate; pack round-trips byte-exact; review lists generated | 0 | 2 builder (skeleton; content), 1 critical-builder (protocol), 1 reviewer |
| 2. Core domain | prayer, time/tz, hijri + events | all golden suites pass under 3 `TZ` values on both OSes | 1 | 3 critical-builder in parallel (`core/prayer`, `core/time`, `core/hijri`+`events`), 2 critical-reviewer |
| 3. State | ConfigStore, secrets/PIN, session resume, old-config importer, logging | corruption, migration and power-cut tests pass; old `prayer-config.json` v2 imports | 2 | 1 critical-builder, 1 builder (logging, diagnostics), 1 critical-reviewer |
| 4. Wall UI | shell, dashboard, slideshow, settings, onboarding, library, tracker, pairing screen | screenshot goldens; keyboard-ownership tests; paginator unit tests | 3 | 1 builder for the shell first, then 3 builders on disjoint directories, 2 reviewer |
| 5. Remote | server, phone page, contract tests | auth matrix; Playwright contract suite; malformed-input suite under ASan | 3 | 1 critical-builder (server), 1 builder (phone page + e2e), 1 critical-reviewer plus a refuter pass |
| 6. Ship path | launcher, update tool and signing, installer, release workflow | fault-injection suite; delta and full apply; rollback; resumed download | 3 | 2 critical-builder (launcher; updater), 1 builder (NSIS, CI), 1 critical-reviewer, completeness critic |
| 7. Hardening | soak, perf budget, Arabic operator guide, Windows matrix | 2-year soak with flat memory; owner checklist on Win7 x86, 8.1, 10, 11 | 4–6 | 1 builder, 1 runner, 1 critical-reviewer |

Phases 4, 5 and 6 run in parallel after 3. Runners execute the checks of record once per round.

**Phase 0 gate**
- **0a Arabic (builder):** a script picks about 60 strings from the corpus (densest tashkeel, honorifics, ﷲ and ﷺ, Persian-letter samples). The Windows CI artifact itself renders them and dumps glyph runs, compared with a HarfBuzz reference. It also proves `fontengine=freetype` takes effect in the official build. Pass = glyph IDs match and an Arabic reader approves the screenshots (clipped marks are not caught by IDs).
- **0b Footprint (builder):** a hello-wall app (clock tick, marquee, one slide) built on CI with the real installer. CI reports installer and on-disk size; the owner measures RAM, idle CPU and install time on a reference weak PC and a clean Windows 7 SP1 x86 machine. Proposed pass: installer ≤ 20 MB, working set ≤ 80 MB, idle CPU ≤ 2%, install ≤ 30 s.
- **0c Remote transport (builder):** HTTP and WebSocket on one port against a real Android and iPhone browser. If it fails, use two ports.
- **0d Fixtures (critical-builder):** prayer and timezone fixture generators. These survive a fallback.
- **Verdict:** if 0a or 0b fails, I call the Electron 22 fallback. Content pipeline, fixtures, protocol, phone page and update format carry over unchanged.

## 5. Risks and questions for the owner

1. **Test hardware.** Do you have a real Windows 7 SP1 32-bit PC and one typical weak mosque PC? Without them "runs on Windows 7" cannot be a done-criterion. Recommended: yes, name both before Phase 0.
2. **Arabic rendering on the shipped Qt build is unproven** until gate 0a. Recommended: accept the gate and the Electron 22 fallback.
3. **Auto-update default.** Recommended: on, silent download, apply at the quiet hour, with a settings switch; rollback makes this safe.
4. **Signing.** The Ed25519 update key is yours and must be kept offline. A Windows code-signing certificate (to avoid the SmartScreen warning on the installer) is separate. Recommended: start unsigned, pursue the SignPath application later.
5. **Phone GPS.** Recommended: city list and manual coordinates now. Optional later: a static HTTPS helper page that reads GPS on the phone and hands coordinates back to the LAN address; it needs phone internet and I have not verified the hand-back works in all browsers.
6. **Hijri default and day change.** Recommended: Umm al-Qura base with per-month correction; show the new Hijri day from maghrib (as "ليلة …") when the pivot is on. The old app changed the displayed date at midnight.
7. **Religious review.** Recommended: unreviewed decks stay visible but marked; incomplete texts stay hidden.
8. **C++ maintenance.** It is a harder language than JavaScript for one maintainer. Mitigations are the test suites, sanitizers and the watchdog; I judge the footprint gain worth it for these PCs.

## 6. Data migration

- **542 dua files** (`src/main/shia-content/data/`, 4.6 MB): moved to `content/decks/` through a one-time tool that keeps every field, maps ھ/ہ, writes the ی review list and adds review metadata. Diffs are reviewed before commit.
- **Hard-coded ziyarat (12) and taqibat (6):** converted to the same JSON shape; where a fuller `ziarat-*` file exists, the stub is retired after review.
- **Events (37), marjas (13), methods (16), region boxes, tasbih, auto-content maps:** become data files; event dates corrected only after review.
- **Cities and timezone table:** replaced by the offline city database with IANA zones; the 16 UI presets are kept as shortcuts.
- **Fonts:** reduced to three families chosen in Phase 0 (dua text, headings, UI); current vendor fonts total 3.3 MB.
- **User data on existing installs:** `prayer-config.json` v2 is imported on first run (fields mapped, PIN hash dropped with a notice, global Hijri offset dropped with a notice); `mosque-logo.png` is copied; custom duas come in through the old export file, since browser storage is not readable from the new app.

Spec files: `/home/ali/work/mithnah/.rebuild-spec/` (all six). Old method factories checked: `/home/ali/work/mithnah/src/main/prayer-times/methods.js`.