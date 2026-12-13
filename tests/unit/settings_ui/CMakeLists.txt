# Tests of the settings screen (work order 4-4): the config key of every setting, the PIN gate (one test per defect 1-4 of
# spec-renderer-2.md), PIN flows, devices, undo, backup, diagnostics, update panel, time confirmation, string tables and goldens.
# tests/visual/settings (the golden test) is pulled in from here like tests/visual/text is (CONVENTIONS 2b).
mithnah_add_unit_test(test_settings_ui TIMEOUT 180 LIBRARIES mithnah_app_settings mithnah_app_library mithnah_app_wall mithnah_app_shell)
target_include_directories(test_settings_ui PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/app_shell" "${CMAKE_CURRENT_SOURCE_DIR}")
set_property(TEST test_settings_ui APPEND PROPERTY ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")

# tests/visual/settings: screenshot goldens
add_subdirectory("${PROJECT_SOURCE_DIR}/tests/visual/settings" "${CMAKE_CURRENT_BINARY_DIR}/visual_settings")
