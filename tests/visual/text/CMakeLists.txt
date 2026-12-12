# Corpus test of the text renderer (work order 4-1): every slide of every visible deck of the REAL pack through text::layoutText,
# offscreen, FreeType, bundled fonts only. Included from tests/unit/app_shell/CMakeLists.txt (see CONVENTIONS 2b: tests/CMakeLists.txt
# discovers tests/unit/* only).
#
# The pack is built here, in the build directory, by the project's own tool (tools/content/pack.py --no-validate, standard library only),
# exactly as tests/unit/content does; this test has its own copy of the command (MITHNAH_REAL_PACK is scoped to that directory).
find_package(Python3 COMPONENTS Interpreter)
if(NOT Python3_Interpreter_FOUND)
  message(FATAL_ERROR "tests/visual/text: Python 3 is required to build the real content pack (or configure with -DMITHNAH_BUILD_TESTS=OFF)")
endif()
file(GLOB _mithnah_vt_deck_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/decks/*.json")
file(GLOB _mithnah_vt_pack_tools CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/tools/content/*.py")
set(MITHNAH_VISUAL_PACK "${CMAKE_CURRENT_BINARY_DIR}/visual-content.pack")
add_custom_command(
  OUTPUT "${MITHNAH_VISUAL_PACK}"
  COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/tools/content/pack.py" pack "${PROJECT_SOURCE_DIR}/content/decks"
          -o "${MITHNAH_VISUAL_PACK}" --no-validate
  DEPENDS ${_mithnah_vt_deck_files} ${_mithnah_vt_pack_tools}
  COMMENT "pack.py: content/decks -> visual-content.pack (text corpus test input)"
  VERBATIM)
add_custom_target(mithnah_visual_text_pack DEPENDS "${MITHNAH_VISUAL_PACK}")

mithnah_add_unit_test(test_text_corpus TIMEOUT 900 LIBRARIES mithnah_app_text mithnah_app_shell)
add_dependencies(test_text_corpus mithnah_visual_text_pack)
target_compile_definitions(test_text_corpus PRIVATE "MITHNAH_VISUAL_PACK=\"${MITHNAH_VISUAL_PACK}\"")
# the offscreen plugin's own screen leak (LeakSanitizer), same suppression as the other app tests
set_property(TEST test_text_corpus APPEND PROPERTY ENVIRONMENT
  "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")
