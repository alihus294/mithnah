# Unit tests of core/content: custom store (work order 3C: limits, persistence, old export import; fixtures tests/fixtures/legacy/custom)
# and the library (work order 4-0: fold, pack reader, library index, deck builders, and the reader against the REAL pack).
mithnah_add_unit_test(test_content_custom_store TIMEOUT 120)
mithnah_add_unit_test(test_content_fold)
mithnah_add_unit_test(test_content_pack_reader)
mithnah_add_unit_test(test_content_deck_builder)

# The real pack is built here, in the build directory, by the project's own tool (never committed): decks are LF files in the
# repository, pack.py --no-validate needs only the standard library. Python 3 is therefore a build-time requirement of the tests.
find_package(Python3 COMPONENTS Interpreter)
if(NOT Python3_Interpreter_FOUND)
  message(FATAL_ERROR "tests/unit/content: Python 3 is required to build the real content pack the reader tests use "
                      "(or configure with -DMITHNAH_BUILD_TESTS=OFF)")
endif()
file(GLOB _mithnah_deck_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/decks/*.json")
file(GLOB _mithnah_pack_tools CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/tools/content/*.py")
set(MITHNAH_REAL_PACK "${CMAKE_CURRENT_BINARY_DIR}/real-content.pack")
add_custom_command(
  OUTPUT "${MITHNAH_REAL_PACK}"
  COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/tools/content/pack.py" pack "${PROJECT_SOURCE_DIR}/content/decks"
          -o "${MITHNAH_REAL_PACK}" --no-validate
  DEPENDS ${_mithnah_deck_files} ${_mithnah_pack_tools}
  COMMENT "pack.py: content/decks -> real-content.pack (test input)"
  VERBATIM)
add_custom_target(mithnah_test_real_pack DEPENDS "${MITHNAH_REAL_PACK}")
foreach(_t test_content_real_pack test_content_library)
  mithnah_add_unit_test(${_t} TIMEOUT 180)
  add_dependencies(${_t} mithnah_test_real_pack)
  target_compile_definitions(${_t} PRIVATE "MITHNAH_REAL_PACK=\"${MITHNAH_REAL_PACK}\"")
endforeach()
