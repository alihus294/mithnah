# Tests of app/library (work order 4-3): prefs file, debounced folded search, favourites, recents, custom items with the editor and the
# inline delete confirmation, export/import round trip, today's dua, keys (RTL), glyph coverage. tests/visual/library (goldens) is pulled in from here.
# The real pack, built by the project's own tool (as tests/unit/content does): the test checks today's-dua references and listing against real data.
find_package(Python3 COMPONENTS Interpreter)
if(NOT Python3_Interpreter_FOUND)
  message(FATAL_ERROR "tests/unit/library_ui: Python 3 is required to build the real content pack (or configure with -DMITHNAH_BUILD_TESTS=OFF)")
endif()
file(GLOB _mithnah_lib_deck_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/decks/*.json")
file(GLOB _mithnah_lib_pack_tools CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/tools/content/*.py")
set(MITHNAH_LIBRARY_PACK "${CMAKE_CURRENT_BINARY_DIR}/library-content.pack")
add_custom_command(
  OUTPUT "${MITHNAH_LIBRARY_PACK}"
  COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/tools/content/pack.py" pack "${PROJECT_SOURCE_DIR}/content/decks" -o "${MITHNAH_LIBRARY_PACK}" --no-validate
  DEPENDS ${_mithnah_lib_deck_files} ${_mithnah_lib_pack_tools}
  COMMENT "pack.py: content/decks -> library-content.pack (library test input)"
  VERBATIM)
add_custom_target(mithnah_library_ui_pack DEPENDS "${MITHNAH_LIBRARY_PACK}")

mithnah_add_unit_test(test_library_ui TIMEOUT 240 LIBRARIES mithnah_app_library mithnah_app_slideshow mithnah_app_shell)
target_include_directories(test_library_ui PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/app_shell" "${PROJECT_SOURCE_DIR}/tests/unit/content")
add_dependencies(test_library_ui mithnah_library_ui_pack)
target_compile_definitions(test_library_ui PRIVATE "MITHNAH_SOURCE_ROOT=\"${PROJECT_SOURCE_DIR}\"" "MITHNAH_LIBRARY_PACK=\"${MITHNAH_LIBRARY_PACK}\"")
set_property(TEST test_library_ui APPEND PROPERTY ENVIRONMENT
  "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")

add_subdirectory("${PROJECT_SOURCE_DIR}/tests/visual/library" "${CMAKE_CURRENT_BINARY_DIR}/visual_library")
