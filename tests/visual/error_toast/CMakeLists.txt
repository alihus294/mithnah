# Screenshot goldens of the error toast with a support contact typed in three groups (rulings 581, 585), at the three sizes of the order.
# Included from tests/unit/app_shell/CMakeLists.txt (CONVENTIONS 2b). Compared exactly only where the pixels are reproducible (the dev image, or
# MITHNAH_GOLDENS=1); MITHNAH_UPDATE_GOLDENS=1 rewrites them (tools/ci/goldens.sh --update, the ci update_goldens mode: the PNGs come from CI).
mithnah_add_unit_test(test_error_toast_golden TIMEOUT 180 LIBRARIES mithnah_app_shell)
target_include_directories(test_error_toast_golden PRIVATE "${PROJECT_SOURCE_DIR}/tests/visual/settings")
target_compile_definitions(test_error_toast_golden PRIVATE "MITHNAH_VISUAL_GOLDEN_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/golden\"")
set_property(TEST test_error_toast_golden APPEND PROPERTY ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")
