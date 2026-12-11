# Mithnah rebuild: engineering conventions

Binding for every phase. Where a rule here conflicts with an older note, this file wins; where it conflicts with a director decision
(`docs/rebuild/PHASE1-ORDERS.md`, `docs/rebuild/spec/DIRECTOR-VERDICT.md`), the director wins and this file gets fixed.

## 1. Toolchain and language level
- **C++17**, `CMAKE_CXX_EXTENSIONS OFF` (no GNU dialect). Qt **5.15.2** (official binaries only), CMake >= 3.16, Ninja.
- Windows: ONE **32-bit** build with the official MinGW **8.1.0** (`win32_mingw81`, posix threads, DWARF-2 unwinding), floor Windows 7 SP1 x86.
  `cmake/MithnahDefaults.cmake` refuses a 64-bit toolchain. Linux: gcc 11 in `tools/env/Dockerfile` / `ubuntu-22.04` in CI.
- Everything we compile uses `-Wall -Wextra -Werror`, on every platform. Windows adds `-D_WIN32_WINNT=0x0601 -DWINVER=0x0601
  -DNTDDI_VERSION=0x06010000 -DUNICODE -D_UNICODE -march=i686 -msse2` and PE OS/subsystem version 6.1, `--nxcompat --dynamicbase`.
  Never lower a warning to make a build pass: fix the code. CI asserts these flags on the real compile lines (check W2).
- Every own target calls `mithnah_target_defaults(<target>)`; do not copy flags into individual CMakeLists.

### MinGW 8.1 / GCC 8.1 limits (write for the oldest compiler)
- **No `std::filesystem`** (absent/unreliable on MinGW 8.1). Use `QDir`, `QFileInfo`, `QFile`, `QSaveFile`, `QStandardPaths`.
- No C++20 library: no `std::span`, `<bit>`, `<format>`, `std::string::starts_with/ends_with`, `map::contains`, `std::ranges`. Use Qt or hand-rolled helpers.
- No `std::from_chars`/`to_chars` for floating point. Parse with `QString::toDouble` (locale-independent `QLocale::c()`) or `strtod` guarded for locale.
- `std::optional`, `std::variant`, `std::string_view`, structured bindings, `if constexpr`, `std::thread`, `<atomic>` are fine.
- Windows C runtime is the in-box `msvcrt.dll` (no UCRT, no VC++ redistributable): no `_wfopen_s`-style secure CRT assumptions; use Qt file classes for I/O.
- One copy of `libgcc_s_dw2-1.dll`, `libstdc++-6.dll`, `libwinpthread-1.dll` ships in `app\` and is shared by the exe and the Qt DLLs
  (rationale: `spikes/README.md`). **Exception: `launcher.exe` links fully static** because it sits outside `app\` and has no Qt.
- No Windows API newer than Windows 7 SP1 (`audit.py` enforces it per imported symbol). Windows 8+ APIs may only be reached through
  `QLibrary`/`GetProcAddress` with a working fallback, and only after the director agrees.

## 2. Modules and dependencies
```
core/      QtCore only. Static library `mithnah_core`. Never includes QtGui/QtWidgets. Public headers: core/include/mithnah/<module>/*.h
app/       Qt Widgets. Depends on core. The one GUI process (`mithnah.exe`).
remote/    server (QtCore/QtNetwork/QtWebSockets), phone page, protocol schema.
launcher/  Win32 only, no Qt. Separate exe.
tools/     build-time scripts and tools; never shipped.
```
- Dependencies point downward only (`app -> core`, never the reverse). `launcher` shares nothing with Qt code at link time.
- Public interfaces take/return plain C++ or Qt value types; no `QObject*` ownership transfer across a module boundary without a comment.
- Namespace `mithnah::<module>` (the version unit is `mithnah::`). No `using namespace` in headers.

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
- Source files are UTF-8 **without BOM**. Arabic literals are written directly as `QStringLiteral("...")` (the compiler's input and execution
  charset is UTF-8). Never `QString::fromLatin1`, `tr()`, or locale-dependent conversions on Arabic. Test fixtures may contain literal Arabic.
- UI strings live in one table per module (Phase 4 defines it), not inline in logic. One language, one direction: the application layout
  direction is right-to-left, set once at start.
- Text is laid out and painted by Qt's own `QTextLayout`/`QPainter` (Phase 0 decision 1, path A). No hand-rolled bidi, shaping or line breaking.
- Fonts: Scheherazade New for dua/Quranic text, Noto Naskh Arabic for UI (decision 2). Final builds bundle them and do **not** depend on system
  font fallback (the skeleton still uses system fonts and says so in `app/main.cpp`).
- Engine: FreeType, hinting off, set explicitly before `QApplication` exists (`-platform windows:fontengine=freetype`) and on the application
  font (`QFont::PreferNoHinting`). The running engine is written to `<tick-log>.startup` and asserted by the smoke test and by CI.
- Never normalize, strip or reorder stored Arabic (tashkeel, waqf marks, honorific ligature characters, ZWJ/ZWNJ, bidi marks). The folded form
  used for search is a separate derived string. Content transforms (such as the waqf-after-digit move) happen at pack time only.
- Do not use `Qt::AlignLeft/Right` for text that should follow direction; use `Qt::AlignLeading/Trailing` or the layout direction.
- Digits: do not hard-code a digit script in logic; formatting goes through one presentation function.

## 8. Tests
```
tests/unit/         QtTest, one executable per unit under test, registered through mithnah_add_unit_test(); runs on Linux + Windows (ctest)
tests/golden/       committed golden fixtures (prayer, tz, hijri) generated by tools/golden
tests/integration/  real files/sockets in temp dirs, still deterministic
tests/e2e/          Playwright against the real binary (phone page)
tests/visual/       offscreen screenshot goldens, pinned to Qt 5.15.2
tests/soak/         accelerated-clock two-year soak
tests/content/ tests/data/   owned by the content/data pipelines (pytest)
```
- Tests are deterministic: no wall-clock sleeps for correctness, fixed time zones via explicit input, temp dirs (`QTemporaryDir`), no network.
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
# the same under AddressSanitizer + UndefinedBehaviorSanitizer
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD":/src mithnah-qt-dev bash -c \
  "cmake -S /src -B /tmp/bs -G Ninja -DCMAKE_BUILD_TYPE=Debug -DMITHNAH_SANITIZE=ON && cmake --build /tmp/bs && ctest --test-dir /tmp/bs --output-on-failure"
# PE audit of a Windows tree (e.g. unpacked CI installer) and Qt provenance (W1)
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD":/src mithnah-qt-dev python3 -I /src/tools/pe-audit/audit.py /src/out/ci/tree
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD":/src mithnah-qt-dev python3 -I /src/tools/pe-audit/qt_provenance.py /src/out/ci/tree --own launcher.exe --own app/mithnah.exe --work /src/out/qt-archives
```
- Omit `--user` and docker writes root-owned files into your checkout. Leave `build*/` and `out/` out of git (`out/` is ignored).
- Add `-DMITHNAH_BUILD_TESTS=OFF` to skip tests. The launcher target exists only for Windows builds.
- Windows artifacts come from CI (`.github/workflows/ci.yml`): installer `mithnah-installer`, evidence `ci-evidence` (`footprint.json`,
  `qt-provenance.json`, `pe-audit-*.json`, screenshots, tick logs). Download with `gh run download <id> -n ci-evidence`.

## 10. CI gates (all must be green on `rebuild`)
Linux: configure, build, ctest, ASan+UBSan build + ctest. Windows (windows-2022, Qt 5.15.2 win32_mingw81): W2 flag assertion, ctest incl. the
real-platform app smoke test, windeployqt + prune, launcher argument/exit-code check, **W1** (every shipped Qt/MinGW file byte-identical to an
archive whose SHA-256 and SHA-1 both match what download.qt.io publishes and what `tools/pe-audit/qt-5.15.2-win32_mingw81.pins.json` pins),
**W3** (PE audit of staged and installed trees and the installer), NSIS installer, install + footprint regression (`tools/ci/footprint.ps1`:
installer <= 20 MB, installed <= 45 MB, private working set <= 80 MB, idle CPU <= 2%, silent install <= 30 s, FreeType engine + hinting none,
under the 10%-of-one-core cap: tick lateness < 250 ms, first paint <= 5 s; with a CPU hog in the same capped job: no crash, minute rollover
<= 2 s late, lateness < 250 ms again after the hog stops), silent uninstall.
