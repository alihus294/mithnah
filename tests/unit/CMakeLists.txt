# Unit tests of core/common and the app smoke test. mithnah_add_unit_test() lives in cmake/MithnahModules.cmake.
mithnah_add_unit_test(test_version)
mithnah_add_unit_test(test_civil_date)
mithnah_add_unit_test(test_result)
mithnah_add_unit_test(test_clock)

# Font engine probe: the one place that may use Qt private headers (test tool, never shipped). Same policy code as the app.
add_executable(font_engine_probe font_engine_probe.cpp)
target_include_directories(font_engine_probe PRIVATE "${PROJECT_SOURCE_DIR}/app")
target_link_libraries(font_engine_probe PRIVATE Qt5::Widgets Qt5::GuiPrivate)
mithnah_target_defaults(font_engine_probe)
add_test(NAME font_engine_freetype COMMAND font_engine_probe)
# Windows: the real "windows" platform plugin (offscreen would not exercise the FreeType option). Linux: offscreen.
set(_probe_env "ASAN_OPTIONS=detect_leaks=0;UBSAN_OPTIONS=print_stacktrace=1")
if(NOT WIN32)
  list(APPEND _probe_env "QT_QPA_PLATFORM=offscreen")
endif()
set_tests_properties(font_engine_freetype PROPERTIES TIMEOUT 150 ENVIRONMENT "${_probe_env}")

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
