# Tests of app/library (work order 4-3): prefs file, debounced folded search, favourites, recents, custom items with the editor and the
# inline delete confirmation, export/import round trip, today's dua, keys (RTL), glyph coverage. tests/visual/library (goldens) is pulled in from here.
mithnah_add_unit_test(test_library_ui TIMEOUT 240 LIBRARIES mithnah_app_library mithnah_app_slideshow mithnah_app_shell)
target_include_directories(test_library_ui PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/app_shell" "${PROJECT_SOURCE_DIR}/tests/unit/content")
target_compile_definitions(test_library_ui PRIVATE "MITHNAH_SOURCE_ROOT=\"${PROJECT_SOURCE_DIR}\"")
set_property(TEST test_library_ui APPEND PROPERTY ENVIRONMENT
  "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")

add_subdirectory("${PROJECT_SOURCE_DIR}/tests/visual/library" "${CMAKE_CURRENT_BINARY_DIR}/visual_library")
