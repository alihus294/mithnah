# Unit tests: QtTest, one executable per unit under test, registered with ctest. Layout rules: docs/rebuild/CONVENTIONS.md.
function(mithnah_add_unit_test name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE mithnah_core Qt5::Test)
  mithnah_target_defaults(${name})
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;ASAN_OPTIONS=detect_leaks=1:abort_on_error=0;UBSAN_OPTIONS=print_stacktrace=1")
endfunction()

mithnah_add_unit_test(test_version)

# App smoke test: start the real app for 2 s, require clean exit and the explicit font settings to have taken effect.
# On Windows this runs on the real "windows" platform plugin (the one that must report the FreeType engine).
if(TARGET mithnah)
  add_test(NAME app_smoke
    COMMAND ${CMAKE_COMMAND} -DAPP=$<TARGET_FILE:mithnah> -DWORK=${CMAKE_CURRENT_BINARY_DIR}/app_smoke
            -P ${CMAKE_CURRENT_SOURCE_DIR}/app_smoke.cmake)
  # LeakSanitizer is off for this one test only: Qt 5.15's offscreen platform plugin and fontconfig never free their screens/caches at
  # exit (verified: every reported leak had only libQt5*/libqoffscreen/libfontconfig frames). The unit tests keep leak detection on.
  set_tests_properties(app_smoke PROPERTIES TIMEOUT 150
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0;UBSAN_OPTIONS=print_stacktrace=1")
endif()
