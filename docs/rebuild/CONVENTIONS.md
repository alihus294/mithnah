# Mithnah rebuild: engineering conventions

Binding for every phase. Where a rule here conflicts with an older note, this file wins; where it conflicts with a director decision
(`docs/rebuild/PHASE1-ORDERS.md`, `docs/rebuild/spec/DIRECTOR-VERDICT.md`), the director wins and this file gets fixed.

## 1. Toolchain and language level
- **C++17**, `CMAKE_CXX_EXTENSIONS OFF` (no GNU dialect). Qt **5.15.2** (official binaries only), CMake >= 3.16, Ninja.
- Windows: ONE **32-bit** build with the official MinGW **8.1.0** (`win32_mingw81`, posix threads, DWARF-2 unwinding), floor Windows 7 SP1 x86.
  `cmake/MithnahDefaults.cmake` refuses a 64-bit toolchain. Linux: gcc 11 in `tools/env/Dockerfile` / `ubuntu-22.04` in CI.
- Everything we compile uses `-Wall -Wextra -Werror`, on every platform. Windows adds `-D_WIN32_WINNT=0x0601 -DWINVER=0x0601
  -DNTDDI_VERSION=0x06010000 -DUNICODE -D_UNICODE -march=i686 -msse2` and PE OS/subsystem version 6.1, `--nxcompat --dynamicbase`.
  **Every target on every platform (x86/x86-64)** also gets `-msse2 -mfpmath=sse -ffp-contract=off`: x87 extended precision or fused multiply-add
  would change the last bit of the prayer-time results, which must equal the golden fixtures bit for bit. That includes vendored C
  (`core/third_party/fdlibm`, via `mithnah_third_party_defaults`, which adds these flags but keeps the upstream warning level).
  Never lower a warning to make a build pass: fix the code. CI asserts these flags on EVERY compile line (derived from `compile_commands.json`, no
  hard-coded list) and the OS/subsystem 6.1, DEP and ASLR fields in the PE header of every built exe (check W2).
- Every own target calls `mithnah_target_defaults(<target>)`; do not copy flags into individual CMakeLists.

### MinGW 8.1 / GCC 8.1 limits (write for the oldest compiler)
- **No `std::filesystem`** (absent/unreliable on MinGW 8.1). Use `QDir`, `QFileInfo`, `QFile`, `QSaveFile`, `QStandardPaths`.
- No C++20 library: no `std::span`, `<bit>`, `<format>`, `std::string::starts_with/ends_with`, `map::contains`, `std::ranges`. Use Qt or hand-rolled helpers.
- No `std::from_chars`/`to_chars` for floating point. Parse with `QString::toDouble` (locale-independent `QLocale::c()`) or `strtod` guarded for locale.
- `std::optional`, `std::variant`, `std::string_view`, structured bindings, `if constexpr`, `std::thread`, `<atomic>` are fine.
- Windows C runtime is the in-box `msvcrt.dll` (no UCRT, no VC++ redistributable): no `_wfopen_s`-style secure CRT assumptions; use Qt file classes for I/O.
- One copy of `libgcc_s_dw2-1.dll`, `libstdc++-6.dll`, `libwinpthread-1.dll` ships in `app\` and is shared by the exe and the Qt DLLs
  (rationale: in the git history, commit ad229593, `spikes/README.md`). **Exception: `launcher.exe` links fully static** because it sits outside `app\` and has no Qt.
- No Windows API newer than Windows 7 SP1 (`audit.py` enforces it per imported symbol). Windows 8+ APIs may only be reached through
  `QLibrary`/`GetProcAddress` with a working fallback, and only after the director agrees.

## 2. Modules and dependencies
```
core/      QtCore only. `mithnah_core` = INTERFACE aggregate (no sources) of the version unit (static library `mithnah_version`) + every module below.
           Never includes QtGui/QtWidgets. A module never links `mithnah_core`: it links the modules it uses (`mithnah_version` for "mithnah/version.h").
  common/      shared value types and seams: CivilDate, UtcMs, Result<T>, Clock (target mithnah_common; every other module links it)
  prayer/ time/ hijri/ events/      one directory per module, one library target each (mithnah_prayer, mithnah_time, ...)
  third_party/fdlibm/               vendored C, target `fdlibm`
app/       Qt Widgets. Depends on core. The one GUI process (`mithnah.exe`).
remote/    server (QtCore/QtNetwork/QtWebSockets), phone page, protocol schema.
launcher/  Win32 only, no Qt. Separate exe.
tools/     build-time scripts and tools; never shipped.
```
- Dependencies point downward only (`app -> core`, never the reverse). `launcher` shares nothing with Qt code at link time. Between core modules: a
  module may link `mithnah_common` and modules below it in the table of its work order; no cycles.
- Public interfaces take/return plain C++ or Qt value types; no `QObject*` ownership transfer across a module boundary without a comment.
- Namespace `mithnah::<module>` (the version unit is `mithnah::`; the shared types are `mithnah::common`). No `using namespace` in headers.
- **Include spelling.** `core/` is the include root of every core module: `#include "common/civil_date.h"`, `#include "prayer/prayer_service.h"`.
  A module's public headers sit next to its sources in `core/<module>/`; helpers that other modules must not use go in `core/<module>/detail/`.
  (The old version unit keeps its place: `core/include/mithnah/version.h`, included as `"mithnah/version.h"`.)
- **No Qt private headers in shipped code** (Phase 2 ruling 6). `app/`, `core/`, `launcher/` never include `<private/...>` or `*_p.h`; CI greps for it.
  The one tool that needs a private header, `tests/unit/font_engine_probe.cpp` (which Qt font engine really runs), is a test and never ships.
- **No direct OS clock reads in core** except `core/common/clock.cpp`: code takes a `const mithnah::common::Clock&` (CI greps `core/` for
  `QDateTime::current*`, `time()`, `GetSystemTime` ...). Tests pass `FakeClock`.
- **Failure values:** `mithnah::common::Result<T>` / `Result<void>` (`core/common/result.h`) carry an `Error{code, message}`; `code` is a stable
  "area.reason" string. Reading the value of a failed result aborts the process (programming error), it does not throw.
- **Dates and instants:** `CivilDate{y,m,d}` is a calendar date without a zone; `UtcMs{ms}` is a real instant (ms since 1970-01-01T00:00Z).
  Day numbers are days since 1970-01-01 (`daysFromCivil`/`civilFromDays`); weekday 0 = Sunday. Never pass raw `int64` milliseconds across a module
  boundary when a `UtcMs` fits.

## 2b. How a module plugs into the build (no shared CMake file is edited)
`core/CMakeLists.txt` and `tests/CMakeLists.txt` discover modules by directory. To add a module you create files only inside your own directories.

| You create | What happens |
|---|---|
| `core/<module>/CMakeLists.txt` | picked up for EVERY directory `core/<module>/` that has one (glob, sorted, `CONFIGURE_DEPENDS`; work order 3-0), so `storage`, `config`, `security`, `session`, `content`, `log`, `errors`, `diagnostics` plug in with no edit to `core/CMakeLists.txt`. The name must be lower_snake and the file must define the target `mithnah_<module>` (`mithnah_geo` for `geo`), otherwise configure stops with an error; `mithnah_core` (an INTERFACE aggregate) links it automatically; the module itself never links `mithnah_core`, and CI (`tools/ci/check_link_cycles.py` over `cmake --graphviz`, self-test `tools/ci/test/test_check_link_cycles.py`) fails on any link cycle, on any module that links it, and on a `core/` module missing from the graph (it reads the Linux target graph, so a link inside `if(WIN32)` is not seen). Not modules: `common` (added first, target `mithnah_common`), `include`, `src` (the version unit, target `mithnah_version`, linked by `mithnah_core` and by modules that need `"mithnah/version.h"`, e.g. `mithnah_update`) and `third_party/` (vendored code, listed by name in `core/CMakeLists.txt` with its own target, e.g. `third_party/fdlibm` -> `fdlibm`). |
| `tests/unit/<module>/CMakeLists.txt` | every `tests/unit/*/` directory that has one is added. |
| `tests/golden/CMakeLists.txt` | added when present (tests that read the committed fixtures). |

Module CMakeLists, normal case:
```cmake
# core/prayer/CMakeLists.txt
mithnah_add_core_module(prayer SOURCES adhan.cpp prayer_service.cpp LIBRARIES fdlibm)   # -> STATIC mithnah_prayer, include root core/, links mithnah_common + Qt5::Core, -Wall -Wextra -Werror + fp flags
```
Vendored C (no `-Werror`, but the same architecture and fp flags):
```cmake
# core/third_party/fdlibm/CMakeLists.txt
add_library(fdlibm STATIC e_exp.c ...)
target_include_directories(fdlibm PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
mithnah_third_party_defaults(fdlibm)
```
Tests:
```cmake
# tests/unit/prayer/CMakeLists.txt        (target names are global: prefix with the module)
mithnah_add_unit_test(test_prayer_adhan)                                       # builds test_prayer_adhan.cpp, links mithnah_core + Qt5::Test, registers with ctest
mithnah_add_unit_test(test_prayer_golden SOURCES golden.cpp helpers.cpp TIMEOUT 300)
```
- Every test gets the compile definitions `MITHNAH_SOURCE_DIR` (repository root), `MITHNAH_GOLDEN_DIR` (`tests/golden`) and `MITHNAH_CONTENT_DIR`
  (`content`), all absolute string literals with forward slashes: `QFile f(QStringLiteral(MITHNAH_GOLDEN_DIR "/prayer-Egyptian.json.gz"))`.
  Never compute the fixture path from the executable's location or the working directory.
- The helper sets `QT_QPA_PLATFORM=offscreen` and the sanitizer options, and sets no `TZ` (see section 8). A test whose binary needs another
  library lists it in `LIBRARIES`.
- Compile and link flags are never copied into a module CMakeLists: `mithnah_add_core_module`, `mithnah_add_unit_test` and `mithnah_target_defaults`
  apply them. A shared file (`CMakeLists.txt`, `cmake/`, `core/CMakeLists.txt`, `tests/CMakeLists.txt`, `ci.yml`) is changed only by the work order that owns it.
- A module that needs another module writes `target_link_libraries(mithnah_hijri PUBLIC mithnah_time)` in its own CMakeLists (order of `add_subdirectory` does not matter).

**The app (`app/`, work order 4-1).** `app/CMakeLists.txt` discovers sub-libraries the same way: every `app/<dir>/CMakeLists.txt` is added (glob, sorted,
`CONFIGURE_DEPENDS`; the directory name must be lower_snake) and must define the target `mithnah_app_<dir>`, normally with
```cmake
# app/slideshow/CMakeLists.txt
mithnah_add_app_module(slideshow SOURCES slideshow_overlay.cpp pages.cpp LIBRARIES mithnah_app_shell mithnah_app_text FEATURE)
```
`mithnah_add_app_module` builds the static library `mithnah_app_<dir>` (include root `app/`, so `#include "shell/overlay.h"`; links `mithnah_core` and `Qt5::Widgets`; same warning and fp flags) and the executable `mithnah` links every discovered module. A library is a **feature** when its module is
built with `FEATURE` and defines `void mithnah::app::registerFeature_<dir>(mithnah::shell::FeatureHost& host);` (a generated `feature_table.cpp` calls the
features in directory-name order, after the shell is built and before the wall is chosen). A feature uses the `FeatureHost` it is handed (`clock`, which is now as the wall shows it; `osClock`, the raw PC clock, only for what must not move when a time is confirmed; files,
logger, config, secrets, session, `AppState`, theme, `OverlayManager`, `ToastHost`, `KeyRouter`, `IdleMonitor`) and registers: overlay factories
(`host.overlays().registerFactory("settings", ...)`; the well-known ids are in `shell/overlay.h`), global keys (`host.keys().bindToggle(...)`), the wall
(`host.setWallFactory(...)`), and connections to `AppState::changed` / `ConfigStore::changed`. Rules every feature follows: (1) no key listener of its own
(an overlay declares a `KeyMap`; `KeyRouter` is the only filter, so typing in a field never reaches the slideshow and Esc closes exactly one layer);
(2) no `QTimer` that fires without a reason (idle gate; use `IdleWatch` / a timer to the next real event); (3) text only through `text::layoutText`
(policy line boxes, bundled fonts, Arabic-Indic digits via `text/arabic_digits.h`), colours and sizes only from `theme::` (`ThemeController`, `Metrics`);
(4) user-visible strings of a module in one table; errors shown through `ErrorPresenter` (catalogue text + support number), never a raw message;
(5) no Qt private headers. App tests live in `tests/unit/app_<area>/` (they link the `mithnah_app_*` libraries, not the exe) and use `shell/AppRuntime`
with a temp data folder, a `FakeClock` and an offscreen platform; send keys through the window (`QTest::keyClick(window->windowHandle(), ...)`), never by calling the router.

**Visual tests (`tests/visual/<dir>/`).** `tests/CMakeLists.txt` (a shared file) discovers `tests/unit/*` only, so a visual test directory is pulled in from the
`CMakeLists.txt` of its owner's `tests/unit/<dir>/` with `add_subdirectory("${PROJECT_SOURCE_DIR}/tests/visual/<dir>" "${CMAKE_CURRENT_BINARY_DIR}/visual_<dir>")`
(4-1 does this for `tests/visual/text`; a later work order that owns `tests/CMakeLists.txt` may replace it by a glob). A test that needs the real content pack
builds its own copy with `tools/content/pack.py pack content/decks -o <build dir>/<name>.pack --no-validate` (custom command in its own directory).

## 3. Error handling (decision: no exceptions across module boundaries)
- **We do not throw.** Own code reports failure with return values: `bool` + out-parameter, `std::optional<T>`, or a small result struct
  carrying an error code and a developer-facing message. Public APIs never rely on a caller catching.
- Exceptions from the standard library (`std::bad_alloc`, `std::length_error`) are treated as fatal programming/resource errors: they are
  caught only at the three outer edges (`main()`, a worker-thread entry function, a test), logged, and end the process with a non-zero
  exit code so the launcher restarts it. Do not catch them in the middle.
- Qt does not support exceptions leaving a slot (https://doc.qt.io/qt-5/exceptionsafety.html): a slot or event handler must never throw.
- We do **not** compile with `-fno-exceptions` (the standard library and Qt headers need them); the rule is behavioural.
- Parsers and validators (config, content, protocol, version) are total: any input yields a result or an error value, never UB, never a crash.
  They are fuzz/negative-tested and run under ASan+UBSan in CI.
- Fail closed for security decisions (PIN, pairing, update verification): an error means "denied".
- Users never see developer messages: friendly Arabic text plus a short support code; the detail goes to the log.

## 4. Naming and layout
- Files: `lower_snake.h/.cpp` (current units are single words: `version.h`). One primary type per header pair. `#pragma once`.
- Types and enums: `PascalCase`. Functions and variables: `camelCase`. Data members: `name_` (trailing underscore). Constants/enumerators: `kName`.
  Macros only for build metadata (`MITHNAH_*`). Qt-style `get` prefixes are not used (`size()`, not `getSize()`).
- A free function must not share a name with something QtTest/Qt finds by argument-dependent lookup (e.g. `toString(const T&)`): the
  version unit uses `versionToString` for exactly that reason.
- Include order: own header first, then project headers, Qt, standard library; each group alphabetical.
- Comments say why, not what. No commented-out code. No TODO without a phase/owner (`TODO(phase 6): ...`).

## 5. Logging
- Use Qt's categorized logging: `Q_LOGGING_CATEGORY(lcPrayer, "mithnah.prayer")` per module; levels debug/info/warning/critical.
- Log lines are English, key=value style, one event per line (`event=config.write result=ok bytes=1234`). They never contain Arabic user text
  from content, PINs, PIN hashes, device tokens, or full config; paths are fine.
- Until the Phase 3 logging module exists (rotating 5 x 1 MB files in `%APPDATA%\Mithnah\logs`), use `qInfo/qWarning` only.
- The app log keeps WARNING and above (`AppRuntime` `logLevel`), so a line that support or an acceptance step must find is logged at WARNING, once per run or per day, and is not a fault (precedent: `update_controller.cpp:301`, the update check; the city list's `event=city.list result=ready`).
- The wall never shows a log line or a Qt message box. Anything the operator may see is a designed Arabic message.
- Windows GUI builds have no console: do not rely on stdout/stderr in shipped behaviour (tests may). `QCommandLineParser::process()` and
  `--help` pop a modal box on Windows GUI builds: use `parse()` and handle errors yourself, as `app/main.cpp` does.

## 6. Threading
- **The main event loop owns all state** (config, app state, slideshow, tracker, pairing, server, UI). No locks in domain code.
- Worker threads exist only for content loading and update verification. They receive immutable inputs, return values by queued signal or
  `QtConcurrent`/`QFuture` result, and never touch `QObject`s of another thread directly or hold references to main-thread state.
- Cross-thread connections are `Qt::QueuedConnection`; never `Qt::DirectConnection` across threads. Do not call `QWidget` APIs off the main thread.
- No `QThread` subclassing, no `std::thread` for anything that needs an event loop. No global mutable state; singletons are constructed in `main()`
  and passed by pointer/reference.
- Timers use the wall clock for anything shown to the user (clock ticks are aligned to the second; check W6 measures their lateness).

## 7. Arabic text rules
- Every new or touched Arabic string (app, phone page, errors catalogue, installer, guide, card) follows `docs/rebuild/GLOSSARY.md` (ruling 460). `tools/ci/glossary_lint.py`
  flags retired words from the glossary's own rule block (run it locally: `python3 tools/ci/glossary_lint.py`); it is report-only until 1.0.4 (`--strict` fails on any hit).
- Source files are UTF-8 **without BOM**. Arabic literals are written directly as `QStringLiteral("...")` (the compiler's input and execution
  charset is UTF-8). Never `QString::fromLatin1`, `tr()`, or locale-dependent conversions on Arabic. Test fixtures may contain literal Arabic.
- UI strings live in one table per module (Phase 4 defines it), not inline in logic. One language, one direction: the application layout
  direction is right-to-left, set once at start.
- Text is laid out and painted by Qt's own `QTextLayout`/`QPainter` (Phase 0 decision 1, path A). No hand-rolled bidi, shaping or line breaking.
- Fonts: Scheherazade New for dua/Quranic text, Noto Naskh Arabic for UI (decision 2). Final builds bundle them and do **not** depend on system
  font fallback (the skeleton still uses system fonts and says so in `app/main.cpp`).
- Engine: FreeType, hinting off, set explicitly before `QApplication` exists (`-platform windows:fontengine=freetype`) and on the application
  font (`QFont::PreferNoHinting`). The app reports the engine it asked for (`font_engine_request=freetype`, `hinting=none` in `<tick-log>.startup`, asserted by the smoke test and the footprint run); the engine that really renders is proven by `font_engine_probe` (ctest on the real Windows platform plugin, and against the staged Qt DLLs in CI). The shipped exe uses public Qt API only.
- Never normalize, strip or reorder stored Arabic (tashkeel, waqf marks, honorific ligature characters, ZWJ/ZWNJ, bidi marks). The folded form
  used for search is a separate derived string. Content transforms (such as the waqf-after-digit move) happen at pack time only.
- Do not use `Qt::AlignLeft/Right` for text that should follow direction; use `Qt::AlignLeading/Trailing` or the layout direction.
- Digits: do not hard-code a digit script in logic; formatting goes through one presentation function.

## 8. Tests
```
tests/unit/         QtTest, one executable per unit under test, registered through mithnah_add_unit_test() (section 2b); tests/unit/<module>/ per module; Linux + Windows (ctest)
tests/golden/       committed golden fixtures (prayer, tz, hijri) generated by tools/golden
tests/integration/  real files/sockets in temp dirs, still deterministic
tests/e2e/          Playwright against the real binary (phone page)
tests/visual/       offscreen screenshot goldens, pinned to Qt 5.15.2
tests/soak/         accelerated-clock two-year soak
tests/content/ tests/data/   owned by the content/data pipelines (pytest)
```
- Tests are deterministic: no wall-clock sleeps for correctness, fixed time zones via explicit input, temp dirs (`QTemporaryDir`), no network.
- **Every test must be green under `TZ=UTC`, `TZ=Asia/Baghdad` and `TZ=America/New_York`** (Linux; Windows ignores `TZ`). CI runs the whole suite three
  times with `tools/ci/ctest-tz.sh <build-dir>`. A test that depends on the machine zone is a bug: take times as input or inject a `Clock`.
  `test_clock` fails (`MITHNAH_REQUIRE_TZ=1`) if the requested zone did not really take effect, because a missing zone database silently means UTC.
  Locally in docker mount the host zone database: `-v /usr/share/zoneinfo:/usr/share/zoneinfo:ro` (the image has none; the script refuses to run a vacuous matrix).
- Fixtures: the committed golden files are read through `MITHNAH_GOLDEN_DIR` (section 2b). They are LF/binary by `.gitattributes` (section 11).
- A unit test of a QtCore-only unit uses `QTEST_APPLESS_MAIN`; tests that need widgets run on the `offscreen` platform (set by the helper).
- Every parser/validator gets negative cases next to the positive ones. Every bug fix lands with the test that failed first.
- ctest is the single entry point. CI runs it Release, then again from an ASan+UBSan build. LeakSanitizer stays on for unit tests; it is off for
  `app_smoke` only because the Qt offscreen plugin and fontconfig never free their screens/caches (every leak seen had only third-party frames).
- Windows: ctest needs `<Qt>\bin` and the MinGW `bin` on `PATH` (exit code `0xc0000135` means a DLL was not found).

## 9. Running things locally (no sudo needed: docker only)
```bash
docker build -t mithnah-qt-dev tools/env            # reuses the cached layers of the Phase 0 image; first build downloads Qt (~1.5 GB)
# build + test (Release)
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD":/src mithnah-qt-dev bash -c \
  "cmake -S /src -B /tmp/b -G Ninja && cmake --build /tmp/b && ctest --test-dir /tmp/b --output-on-failure"
# the whole suite under the three zones CI uses (the image has no zone database: mount the host's, otherwise the script refuses to run)
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD":/src -v /usr/share/zoneinfo:/usr/share/zoneinfo:ro mithnah-qt-dev bash -c \
  "cmake -S /src -B /tmp/b -G Ninja && cmake --build /tmp/b && /src/tools/ci/ctest-tz.sh /tmp/b"
# the same under AddressSanitizer + UndefinedBehaviorSanitizer
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD":/src mithnah-qt-dev bash -c \
  "cmake -S /src -B /tmp/bs -G Ninja -DCMAKE_BUILD_TYPE=Debug -DMITHNAH_SANITIZE=ON && cmake --build /tmp/bs && ctest --test-dir /tmp/bs --output-on-failure"
# PE audit of a Windows tree (e.g. unpacked CI installer) and Qt provenance (W1)
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD":/src mithnah-qt-dev python3 -I /src/tools/pe-audit/audit.py /src/out/ci/tree
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD":/src mithnah-qt-dev python3 -I /src/tools/pe-audit/qt_provenance.py /src/out/ci/tree --own launcher.exe --own app/mithnah.exe --work /src/out/qt-archives
```
- Omit `--user` and docker writes root-owned files into your checkout. Leave `build*/` and `out/` out of git (`out/` is ignored).
- Add `-DMITHNAH_BUILD_TESTS=OFF` to skip tests. The launcher target exists only for Windows builds.
- Windows artifacts come from CI (`.github/workflows/ci.yml`): installer `mithnah-installer`, evidence `ci-evidence-build` (`qt-provenance.json`, the PE audits of the
  build) and `ci-evidence` (`footprint.json`, the PE audits of the installed tree, tick logs), and `ci-evidence-start-gates` (`coldstart.json`, the start-gates verdict). Download with `gh run download <id> -n ci-evidence`.

## 10. CI gates (all must be green on `rebuild`)
Linux: hygiene greps (no Qt private headers, no stray clock reads), configure, build, ctest under the three zones, ASan+UBSan build + the same three-zone
ctest. Content job: `validate.py --expect`, `migrate.py --check`, `pack.py check`, `tests/content`, `tests/data/run.sh` (after `npm ci` in `tools/golden`), protocol schema.
Pack-windows job: a fresh Windows clone must produce the same pack SHA-256 as Linux (`tools/ci/pack_report.py`). Windows (windows-2022, Qt 5.15.2 win32_mingw81): W2 flag assertion on every compile line and on the PE header of every exe, the FULL ctest incl. the
real-platform font-engine probe and app smoke test, the probe again against the staged Qt DLLs, cold first paint (`tools/ci/coldstart.ps1`: uncapped cold
first paint <= 5 s is a gate evaluated last; capped is reported), windeployqt + prune, launcher argument/exit-code check, **W1** (every shipped Qt/MinGW file byte-identical to an
archive whose SHA-256 and SHA-1 both match what download.qt.io publishes and what `tools/pe-audit/qt-5.15.2-win32_mingw81.pins.json` pins),
**W3** (PE audit of staged and installed trees and the installer), NSIS installer, install + footprint regression (`tools/ci/footprint.ps1`:
installer <= 20 MB, installed <= 45 MB, private working set <= 80 MB, idle CPU <= 2%, silent install <= 30 s, FreeType engine + hinting none,
under the 10%-of-one-core cap: tick lateness < 250 ms, first paint <= 5 s; with a CPU hog in the same capped job: no crash, minute rollover
<= 2 s late, lateness < 250 ms again after the hog stops), silent uninstall.

## 11. Line endings and binary files
`.gitattributes` makes a Windows checkout (`core.autocrlf=true`, the default on the GitHub runners) byte-identical to Linux for everything that is
hashed or compared byte for byte: `content/`, `tests/golden/`, `remote/protocol/`, `tests/content/`, `tests/data/` are LF; `content/tz/**` (TZif) and `*.gz`
are binary; shell/python/cmake/C++ sources are LF. After touching it run `git add --renormalize . && git status` (nothing may change) and
`git ls-files --eol content tests/golden remote/protocol` (no `w/crlf`). CI checks the same on Linux and on a fresh Windows clone, and compares the pack SHA-256.

## 12. Cold start (open risk, Phase 2 ruling 8)
First paint on a cold machine is dominated by Qt's font database reading the system fonts folder on the first text draw (measured 6.6-21.7 s in Phase 1).
`tools/ci/coldstart.ps1` measures process creation -> first paint, 5 cold runs for each of: uncapped / capped (1 core, 10%, 512 MB) x Defender exclusion off / on.
"Cold" = fresh copy of the app folder in a new directory + standby (file cache) list purged right before the launch; the standby size before/after and a warm
control run are recorded so a purge that did not work is visible. Gate: uncapped cold first paint, worst run of both Defender legs, <= 5 s. The Phase 6
launcher paints an instant splash regardless of this number.
