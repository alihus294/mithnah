# Tests of the first-run screen and the location picker (work order 4-4). tests/visual/onboarding (goldens) is pulled in from here.
# TIMEOUT 1200: the ASan run (fast_unwind_on_malloc=0) loads the 36 000-city file in every fixture; on GitHub it took 300 to 530 s by the runner, and once over 600 (run 50608475670)
mithnah_add_unit_test(test_onboarding_ui TIMEOUT 1200 LIBRARIES mithnah_app_onboarding mithnah_app_settings mithnah_app_shell)
target_include_directories(test_onboarding_ui PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/app_shell" "${PROJECT_SOURCE_DIR}/tests/unit/settings_ui")
set_property(TEST test_onboarding_ui APPEND PROPERTY ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")

# tests/visual/onboarding: screenshot goldens
add_subdirectory("${PROJECT_SOURCE_DIR}/tests/visual/onboarding" "${CMAKE_CURRENT_BINARY_DIR}/visual_onboarding")
