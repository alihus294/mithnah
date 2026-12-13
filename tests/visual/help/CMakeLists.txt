# Screenshot goldens of the help screens (work order 4-4). Included from tests/unit/help_ui/CMakeLists.txt (CONVENTIONS 2b).
# PNGs in golden/ were produced on Linux; see ../settings/golden_compare.h for the tolerance and the Windows note.
mithnah_add_unit_test(test_help_golden TIMEOUT 180 LIBRARIES mithnah_app_help mithnah_app_settings mithnah_app_library mithnah_app_slideshow mithnah_app_tracker mithnah_app_pairing mithnah_app_onboarding mithnah_app_shell)
target_include_directories(test_help_golden PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/tests/unit/app_shell" "${PROJECT_SOURCE_DIR}/tests/unit/settings_ui" "${PROJECT_SOURCE_DIR}/tests/visual/settings")
target_compile_definitions(test_help_golden PRIVATE "MITHNAH_VISUAL_GOLDEN_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/golden\"")
set_property(TEST test_help_golden APPEND PROPERTY ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")
