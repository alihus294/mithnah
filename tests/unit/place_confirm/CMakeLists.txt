# Tests of the shared place confirmation (rulings 193, 200, 201): strings, the card, the Enter-never-applies rule of a phone's proposal.
# tests/visual/place_confirm (goldens) is pulled in from here (CONVENTIONS 2b).
mithnah_add_unit_test(test_place_confirm TIMEOUT 180 LIBRARIES mithnah_app_place_confirm mithnah_app_settings mithnah_app_shell)
target_include_directories(test_place_confirm PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/app_shell")
set_property(TEST test_place_confirm APPEND PROPERTY ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")

add_subdirectory("${PROJECT_SOURCE_DIR}/tests/visual/place_confirm" "${CMAKE_CURRENT_BINARY_DIR}/visual_place_confirm")
