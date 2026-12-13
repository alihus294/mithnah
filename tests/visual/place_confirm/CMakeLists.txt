# Screenshot goldens of the shared place confirmation. Included from tests/unit/place_confirm/CMakeLists.txt (CONVENTIONS 2b).
# place-confirm-yes.png is pixel-identical to the Confirm stage of the location screen (tests/visual/onboarding/golden/onboarding-confirm.png).
mithnah_add_unit_test(test_place_confirm_golden TIMEOUT 180 LIBRARIES mithnah_app_place_confirm mithnah_app_settings mithnah_app_shell)
target_include_directories(test_place_confirm_golden PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/app_shell" "${PROJECT_SOURCE_DIR}/tests/visual/settings")
target_compile_definitions(test_place_confirm_golden PRIVATE "MITHNAH_VISUAL_GOLDEN_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/golden\"")
set_property(TEST test_place_confirm_golden APPEND PROPERTY ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")
