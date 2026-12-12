# Tests of the pairing screen and the QR code (work order 4-4). tests/visual/pairing (goldens) is pulled in from here.
mithnah_add_unit_test(test_pairing_ui TIMEOUT 180 LIBRARIES mithnah_app_pairing mithnah_app_settings mithnah_app_shell)
target_include_directories(test_pairing_ui PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/app_shell" "${PROJECT_SOURCE_DIR}/tests/unit/settings_ui")
set_property(TEST test_pairing_ui APPEND PROPERTY ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")

# tests/visual/pairing: screenshot goldens
add_subdirectory("${PROJECT_SOURCE_DIR}/tests/visual/pairing" "${CMAKE_CURRENT_BINARY_DIR}/visual_pairing")
