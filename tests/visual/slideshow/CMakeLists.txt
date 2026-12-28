# Visual tests of app/slideshow (work order 4-3), pulled in from tests/unit/slideshow_ui/CMakeLists.txt (CONVENTIONS 2b):
#   test_slideshow_corpus  every visible deck of the REAL pack through the paginator at several window sizes / text sizes / font scales:
#                          stable, text preserved, every page laid out in exactly the lines it holds, nothing outside the stage, no missing glyph
#   test_slideshow_golden  offscreen screenshots of the overlay compared byte for byte with tests/visual/slideshow/golden/*.png.
#                          Compared only where the pixels are reproducible (the dev image, or MITHNAH_GOLDENS=1); MITHNAH_UPDATE_GOLDENS=1 rewrites them.
find_package(Python3 COMPONENTS Interpreter)
if(NOT Python3_Interpreter_FOUND)
  message(FATAL_ERROR "tests/visual/slideshow: Python 3 is required to build the real content pack (or configure with -DMITHNAH_BUILD_TESTS=OFF)")
endif()
file(GLOB _mithnah_vs_deck_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/decks/*.json")
file(GLOB _mithnah_vs_pack_tools CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/tools/content/*.py")
set(MITHNAH_SLIDESHOW_PACK "${CMAKE_CURRENT_BINARY_DIR}/slideshow-content.pack")
add_custom_command(
  OUTPUT "${MITHNAH_SLIDESHOW_PACK}"
  COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/tools/content/pack.py" pack "${PROJECT_SOURCE_DIR}/content/decks"
          -o "${MITHNAH_SLIDESHOW_PACK}" --no-validate
  DEPENDS ${_mithnah_vs_deck_files} ${_mithnah_vs_pack_tools}
  COMMENT "pack.py: content/decks -> slideshow-content.pack (slideshow corpus test input)"
  VERBATIM)
add_custom_target(mithnah_visual_slideshow_pack DEPENDS "${MITHNAH_SLIDESHOW_PACK}")

set(_lsan "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")

mithnah_add_unit_test(test_slideshow_corpus TIMEOUT 1500 LIBRARIES mithnah_app_slideshow mithnah_app_text mithnah_app_shell mithnah_remote_server)   # the phone's copy of a page
add_dependencies(test_slideshow_corpus mithnah_visual_slideshow_pack)
target_compile_definitions(test_slideshow_corpus PRIVATE "MITHNAH_SLIDESHOW_PACK=\"${MITHNAH_SLIDESHOW_PACK}\"")
set_property(TEST test_slideshow_corpus APPEND PROPERTY ENVIRONMENT "${_lsan}")
# QtTest's own 300 s per function: all visible decks at nine sizes take 37 s plain and more than 300 s under ASan (ci 52165099580). Just under the ctest TIMEOUT above.
set_property(TEST test_slideshow_corpus APPEND PROPERTY ENVIRONMENT "QTEST_FUNCTION_TIMEOUT=1400000")

mithnah_add_unit_test(test_slideshow_golden TIMEOUT 120 LIBRARIES mithnah_app_slideshow mithnah_app_text mithnah_app_shell)
target_compile_definitions(test_slideshow_golden PRIVATE "MITHNAH_SLIDESHOW_GOLDEN_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/golden\"")
set_property(TEST test_slideshow_golden APPEND PROPERTY ENVIRONMENT "${_lsan}")
