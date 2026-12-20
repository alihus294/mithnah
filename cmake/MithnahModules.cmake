# Core modules and their tests plug into the build without editing any shared CMake file. See docs/rebuild/CONVENTIONS.md section 2b.
#
#   mithnah_add_core_module(<name> SOURCES a.cpp b.cpp ... [LIBRARIES <targets>...])
#     defines the STATIC library mithnah_<name>, include root core/ (so "<name>/x.h" and "common/x.h" resolve), links mithnah_common and
#     Qt5::Core, applies mithnah_target_defaults. core/CMakeLists.txt links every module found under core/ into mithnah_core.
#
#   mithnah_add_unit_test(<name> [SOURCES a.cpp ...] [LIBRARIES <targets>...] [TIMEOUT <s>])
#     QtTest executable <name> (default source <name>.cpp, linked with mithnah_core + Qt5::Test) registered with ctest. Target names
#     are global: prefix them with the module (test_prayer_adhan). Compile definitions every test gets:
#       MITHNAH_SOURCE_DIR   absolute path of the repository root (string literal, forward slashes)
#       MITHNAH_GOLDEN_DIR   MITHNAH_SOURCE_DIR "/tests/golden"
#       MITHNAH_CONTENT_DIR  MITHNAH_SOURCE_DIR "/content"
#     The test environment is QT_QPA_PLATFORM=offscreen plus sanitizer options; TZ is NOT set here so that
#     tools/ci/ctest-tz.sh can run the same binaries under several zones.

function(mithnah_add_core_module name)
  cmake_parse_arguments(M "" "" "SOURCES;LIBRARIES" ${ARGN})
  if(NOT M_SOURCES)
    message(FATAL_ERROR "mithnah_add_core_module(${name}): SOURCES is required")
  endif()
  add_library(mithnah_${name} STATIC ${M_SOURCES})
  target_include_directories(mithnah_${name} PUBLIC "${PROJECT_SOURCE_DIR}/core")
  target_link_libraries(mithnah_${name} PUBLIC mithnah_common Qt5::Core ${M_LIBRARIES})
  mithnah_target_defaults(mithnah_${name})
endfunction()

function(mithnah_add_unit_test name)
  cmake_parse_arguments(T "" "TIMEOUT" "SOURCES;LIBRARIES" ${ARGN})
  if(NOT T_SOURCES)
    set(T_SOURCES ${name}.cpp)
  endif()
  if(NOT T_TIMEOUT)
    set(T_TIMEOUT 60)
  endif()
  # ASan + UBSan runs 8 to 10 times slower and GitHub's runners differ by half again, so no limit is below 300 s there: the limit is for a
  # test that hangs, not for a slow machine (test_wall_readable: 39, 54 and over 60 s in three jobs of 2026-12-20).
  if(MITHNAH_SANITIZE AND T_TIMEOUT LESS 300)
    set(T_TIMEOUT 300)
  endif()
  add_executable(${name} ${T_SOURCES})
  target_link_libraries(${name} PRIVATE mithnah_core Qt5::Test ${T_LIBRARIES})
  target_compile_definitions(${name} PRIVATE
    "MITHNAH_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\""
    "MITHNAH_GOLDEN_DIR=\"${PROJECT_SOURCE_DIR}/tests/golden\""
    "MITHNAH_CONTENT_DIR=\"${PROJECT_SOURCE_DIR}/content\"")
  mithnah_target_defaults(${name})
  # Each test also writes its log to <build>/test-logs/<name>.txt: on the Windows runner QtTest's console output does not reach ctest, so
  # a failure there would otherwise show no reason.
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/test-logs")
  add_test(NAME ${name} COMMAND ${name} -o "${CMAKE_BINARY_DIR}/test-logs/${name}.txt,txt" -o -,txt)
  set_tests_properties(${name} PROPERTIES TIMEOUT ${T_TIMEOUT}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;ASAN_OPTIONS=detect_leaks=1:abort_on_error=0;UBSAN_OPTIONS=print_stacktrace=1")
endfunction()
