# Tests of app/tracker (work order 4-3): the screen as a view of AppState, RTL keys, display-only, presets (Friday only), imam picker, chrome, tasbih data,
# glyph coverage. tests/visual/tracker (goldens) is pulled in from here.
mithnah_add_unit_test(test_tracker_ui TIMEOUT 180 LIBRARIES mithnah_app_tracker mithnah_app_library mithnah_app_slideshow mithnah_app_shell)
target_include_directories(test_tracker_ui PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/app_shell")
target_compile_definitions(test_tracker_ui PRIVATE "MITHNAH_SOURCE_ROOT=\"${PROJECT_SOURCE_DIR}\"")
set_property(TEST test_tracker_ui APPEND PROPERTY ENVIRONMENT
  "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")

add_subdirectory("${PROJECT_SOURCE_DIR}/tests/visual/tracker" "${CMAKE_CURRENT_BINARY_DIR}/visual_tracker")
