# One test that walks the widgets of every screen and fails when any text widget resolves to a font that is not one of the two bundled
# families (ruling 206). Needs every feature the real app registers, so it links them all (CONVENTIONS 2b).
mithnah_add_unit_test(test_font_walk TIMEOUT 180 LIBRARIES mithnah_app_help mithnah_app_settings mithnah_app_library mithnah_app_slideshow mithnah_app_tracker mithnah_app_pairing mithnah_app_onboarding mithnah_app_place_confirm mithnah_app_shell)
target_include_directories(test_font_walk PRIVATE "${PROJECT_SOURCE_DIR}/tests/visual/help" "${PROJECT_SOURCE_DIR}/tests/unit/app_shell" "${PROJECT_SOURCE_DIR}/tests/unit/settings_ui")
set_property(TEST test_font_walk APPEND PROPERTY ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")
