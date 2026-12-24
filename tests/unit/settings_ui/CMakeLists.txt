# Tests of the settings screen (work order 4-4): the config key of every setting, the PIN gate (one test per defect 1-4 of
# spec-renderer-2.md), PIN flows, devices, undo, backup, diagnostics, update panel, time confirmation, string tables and goldens.
# tests/visual/settings (the golden test) is pulled in from here like tests/visual/text is (CONVENTIONS 2b).
mithnah_add_unit_test(test_settings_ui TIMEOUT 180 LIBRARIES mithnah_app_settings mithnah_app_library mithnah_app_wall mithnah_app_shell)
target_include_directories(test_settings_ui PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/app_shell" "${CMAKE_CURRENT_SOURCE_DIR}")
set_property(TEST test_settings_ui APPEND PROPERTY ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")

# UX-D9 part one: what the text dialog decides from the text alone (no window). Its fit at the nine window and text sizes is in test_settings_fit.
mithnah_add_unit_test(test_typing_hint LIBRARIES mithnah_app_settings)

# The boxes of «ضبط التاريخ والوقت» without the screen (1.0.6, E-1b).
mithnah_add_unit_test(test_click_guard LIBRARIES mithnah_app_settings)   # the one click guard, with the options of every screen that uses it
mithnah_add_unit_test(test_time_set_form LIBRARIES mithnah_app_settings)
mithnah_add_unit_test(test_time_set_flow LIBRARIES mithnah_app_settings)
set_property(TEST test_time_set_flow APPEND PROPERTY ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")

# The heavy cells of the time tab (ruling 691/706 fit at every window and text size, ruling 749 ink of the clock rows with two times and with one, and the measured box) in their own executables:
# one test with all of them passed its 180 s under the sanitizers (ci run 50575674723). Each has its own limit, and each prints TIMING lines per test function.
# test_time_set_ui is the screen of «ضبط التاريخ والوقت» with the same settings.
# Same libraries, include directories and LSAN setting as test_settings_ui (the helpers they share are in time_tab_support.h).
foreach(heavy test_settings_fit test_settings_ink test_settings_inkone test_settings_inkbox test_time_set_ui)
  mithnah_add_unit_test(${heavy} TIMEOUT 180 LIBRARIES mithnah_app_settings mithnah_app_library mithnah_app_wall mithnah_app_shell)
  target_include_directories(${heavy} PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/app_shell" "${CMAKE_CURRENT_SOURCE_DIR}")
  set_property(TEST ${heavy} APPEND PROPERTY ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")
endforeach()

# tests/visual/settings: screenshot goldens
add_subdirectory("${PROJECT_SOURCE_DIR}/tests/visual/settings" "${CMAKE_CURRENT_BINARY_DIR}/visual_settings")
