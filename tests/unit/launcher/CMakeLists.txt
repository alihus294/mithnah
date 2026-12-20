# Unit tests of the launcher core (work order 6A). The core is Qt-free; the tests use QtTest like every other unit test.
mithnah_add_unit_test(test_launcher_formats LIBRARIES mithnah_launcher_core)
mithnah_add_unit_test(test_launcher_supervisor LIBRARIES mithnah_launcher_core)
mithnah_add_unit_test(test_launcher_data_dir LIBRARIES mithnah_launcher_core)
mithnah_add_unit_test(test_splash_words LIBRARIES mithnah_launcher_core)
mithnah_add_unit_test(test_launcher_fault_injection LIBRARIES mithnah_launcher_core TIMEOUT 600)

# The producer side of launcher.log (rulings 442, 448): the real supervisor and update applier write every event of launcher/client/events.h in small
# stories, and what they write is the fixture the consumers' tests read (tests/fixtures/launcher). Plain C++, no Qt, no QtTest.
add_executable(test_launcher_events test_launcher_events.cpp launcher_scenarios.cpp)
target_link_libraries(test_launcher_events PRIVATE mithnah_launcher_core)
target_compile_definitions(test_launcher_events PRIVATE "MITHNAH_FIXTURE_DIR=\"${PROJECT_SOURCE_DIR}/tests/fixtures/launcher\"")
set_target_properties(test_launcher_events PROPERTIES AUTOMOC OFF)
mithnah_target_defaults(test_launcher_events)
add_test(NAME test_launcher_events COMMAND test_launcher_events)
set_tests_properties(test_launcher_events PROPERTIES TIMEOUT 120
  ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:abort_on_error=0;UBSAN_OPTIONS=print_stacktrace=1")

# The launcher's half of the package rules (ruling 447): the shared vectors through the real parser. Plain C++, no Qt, no QtTest.
add_executable(test_launcher_rules test_launcher_rules.cpp)
target_link_libraries(test_launcher_rules PRIVATE mithnah_launcher_core)
target_compile_definitions(test_launcher_rules PRIVATE "MITHNAH_RULES_FILE=\"${PROJECT_SOURCE_DIR}/tests/data/update_package_rules.json\"")
set_target_properties(test_launcher_rules PROPERTIES AUTOMOC OFF)
mithnah_target_defaults(test_launcher_rules)
add_test(NAME test_launcher_rules COMMAND test_launcher_rules)
set_tests_properties(test_launcher_rules PROPERTIES TIMEOUT 60
  ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:abort_on_error=0;UBSAN_OPTIONS=print_stacktrace=1")

# tests/visual/splash: the words on the splash as pictures (goldens), drawn with the app's font
add_subdirectory("${PROJECT_SOURCE_DIR}/tests/visual/splash" "${CMAKE_CURRENT_BINARY_DIR}/visual_splash")

# The Windows-only integration test lives in tests/integration/launcher (not auto-discovered): plug it in from here.
if(EXISTS "${PROJECT_SOURCE_DIR}/tests/integration/launcher/CMakeLists.txt")
  add_subdirectory("${PROJECT_SOURCE_DIR}/tests/integration/launcher" "${CMAKE_BINARY_DIR}/tests/integration/launcher")
endif()
