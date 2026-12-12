# Screenshot goldens of the pairing screens (work order 4-4). Included from tests/unit/pairing_ui/CMakeLists.txt (CONVENTIONS 2b).
# PNGs in golden/ were produced on Linux; see ../settings/golden_compare.h for the tolerance and the Windows note.
mithnah_add_unit_test(test_pairing_golden TIMEOUT 180 LIBRARIES mithnah_app_pairing mithnah_app_settings mithnah_app_shell)
target_include_directories(test_pairing_golden PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/app_shell" "${PROJECT_SOURCE_DIR}/tests/unit/settings_ui" "${PROJECT_SOURCE_DIR}/tests/visual/settings")
target_compile_definitions(test_pairing_golden PRIVATE "MITHNAH_VISUAL_GOLDEN_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/golden\"")
set_property(TEST test_pairing_golden APPEND PROPERTY ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")
