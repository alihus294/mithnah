cmake_minimum_required(VERSION 3.16)
# C is enabled for vendored third-party C code (core/third_party/fdlibm); our own code is C++17.
project(Mithnah VERSION 1.0.12 LANGUAGES C CXX)

# Qt 5.15.2 only (official binaries; see docs/rebuild/CONVENTIONS.md). Qt 6 is not an option: Windows 7 floor.
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(MithnahDefaults)
include(MithnahModules)

option(MITHNAH_BUILD_TESTS "Build the unit tests (ctest)" ON)
option(MITHNAH_SANITIZE "Build own code with AddressSanitizer + UndefinedBehaviorSanitizer (Linux only)" OFF)
# Phase 7 ruling 135: the acceptance build (same source) adds four test switches, the throwaway-key option and the loopback feed to
# app/mithnah.exe. Never for a release: release.yml fails when it is on, and the shipped exe is checked for none of the names.
option(MITHNAH_ACCEPTANCE_BUILD "Compile in the acceptance test switches (never for a release)" OFF)

find_package(Qt5 5.15 REQUIRED COMPONENTS Core Gui Widgets Network WebSockets)   # the last two: the phone remote, linked by app/integration
if(MITHNAH_BUILD_TESTS)
  find_package(Qt5 5.15 REQUIRED COMPONENTS Test)
  enable_testing()
endif()

add_subdirectory(core)
add_subdirectory(app)
add_subdirectory(launcher)
# remote/server plugs in by existing (Phase 5A owns it).
if(EXISTS "${PROJECT_SOURCE_DIR}/remote/server/CMakeLists.txt")
  add_subdirectory(remote/server)
endif()
if(MITHNAH_BUILD_TESTS)
  add_subdirectory(tests)
endif()
