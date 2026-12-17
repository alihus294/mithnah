# Screenshot goldens of the USB question (rulings 373, 374: the «نعم» / «لا» buttons with the keys beside them, and the line that says it
# closes by itself). Included from tests/unit/integration/CMakeLists.txt (CONVENTIONS 2b). Compared exactly only where the pixels are
# reproducible (the dev image, or MITHNAH_GOLDENS=1); MITHNAH_UPDATE_GOLDENS=1 rewrites them.
mithnah_add_unit_test(test_usb_prompt_golden TIMEOUT 180 LIBRARIES mithnah_app_integration mithnah_app_shell)
target_include_directories(test_usb_prompt_golden PRIVATE "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/tests/unit/app_shell" "${PROJECT_SOURCE_DIR}/tests/visual/settings")
target_compile_definitions(test_usb_prompt_golden PRIVATE "MITHNAH_VISUAL_GOLDEN_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/golden\"")
set_property(TEST test_usb_prompt_golden APPEND PROPERTY ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")
