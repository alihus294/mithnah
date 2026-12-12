# Visual tests of app/tracker (work order 4-3), pulled in from tests/unit/tracker_ui/CMakeLists.txt: goldens of the tracker screens, compared byte for byte
# only where the pixels are reproducible (the dev image, or MITHNAH_GOLDENS=1); MITHNAH_UPDATE_GOLDENS=1 rewrites them.
set(_lsan "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")
mithnah_add_unit_test(test_tracker_golden TIMEOUT 120 LIBRARIES mithnah_app_tracker mithnah_app_library mithnah_app_shell)
target_include_directories(test_tracker_golden PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/app_shell")
target_compile_definitions(test_tracker_golden PRIVATE "MITHNAH_SOURCE_ROOT=\"${PROJECT_SOURCE_DIR}\"" "MITHNAH_TRACKER_GOLDEN_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/golden\"")
set_property(TEST test_tracker_golden APPEND PROPERTY ENVIRONMENT "${_lsan}")
