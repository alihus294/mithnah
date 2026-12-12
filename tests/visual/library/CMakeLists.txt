# Visual tests of app/library (work order 4-3), pulled in from tests/unit/library_ui/CMakeLists.txt: goldens of the library screen, compared byte for
# byte only where the pixels are reproducible (the dev image, or MITHNAH_GOLDENS=1); MITHNAH_UPDATE_GOLDENS=1 rewrites them.
set(_lsan "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")
mithnah_add_unit_test(test_library_golden TIMEOUT 120 LIBRARIES mithnah_app_library mithnah_app_slideshow mithnah_app_shell)
target_include_directories(test_library_golden PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/app_shell" "${PROJECT_SOURCE_DIR}/tests/unit/content")
target_compile_definitions(test_library_golden PRIVATE "MITHNAH_SOURCE_ROOT=\"${PROJECT_SOURCE_DIR}\"" "MITHNAH_LIBRARY_GOLDEN_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/golden\"")
set_property(TEST test_library_golden APPEND PROPERTY ENVIRONMENT "${_lsan}")
