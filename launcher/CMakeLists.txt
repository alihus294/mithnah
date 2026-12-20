# launcher (work order 6A, launcher/README.md). No Qt anywhere in this directory.
#   mithnah_launcher_core  portable C++17 logic (update apply/rollback, supervisor, formats, SHA-512, data-folder rule); built on every platform so the
#                          unit tests (tests/unit/launcher) run on Linux too. Includes only the header-only core/common/result.h.
#   mithnah-launcher       the Win32 exe (launcher.exe): fully static, imports only Windows 7 system DLLs. Windows only.
add_library(mithnah_launcher_core STATIC
  core/sha512.cpp
  core/formats.cpp
  core/update_applier.cpp
  core/supervisor.cpp
  core/data_dir.cpp
  core/splash_words.cpp)
# Include root is the repository root: "launcher/core/x.h" and the header-only "core/common/result.h".
target_include_directories(mithnah_launcher_core PUBLIC "${PROJECT_SOURCE_DIR}")
set_target_properties(mithnah_launcher_core PROPERTIES AUTOMOC OFF)
mithnah_target_defaults(mithnah_launcher_core)

if(WIN32)
  add_executable(mithnah-launcher WIN32
    main.cpp
    win/win32_file_system.cpp
    win/win32_host.cpp
    win/splash.cpp
    win/read_ahead.cpp
    win/util.cpp)
  set_target_properties(mithnah-launcher PROPERTIES OUTPUT_NAME launcher AUTOMOC OFF)
  target_compile_options(mithnah-launcher PRIVATE -municode)
  # Fully static: the launcher sits next to app\ (not inside it), so it cannot share the MinGW runtime DLLs that live in app\.
  # It is a separate process, so a second copy of the runtime is harmless. Imports then are system DLLs only (checked by PE audit).
  target_link_options(mithnah-launcher PRIVATE -municode -static -static-libgcc -static-libstdc++)
  target_link_libraries(mithnah-launcher PRIVATE mithnah_launcher_core)
  # The splash bitmap and its words are compiled in as const byte arrays (win/splash_image.inc and splash_words.inc, made by splash/make_splash.py), not an .rc resource:
  # same effect (mapped with the exe, no file to open) and no windres compile line outside the W2 flag check.
  mithnah_target_defaults(mithnah-launcher)
else()
  message(STATUS "launcher: launcher.exe is Windows-only; building the portable core (mithnah_launcher_core) for the unit tests")
endif()
