# Unit tests of core/common modules that have their own directory of tests (Phase 3: the WallText rule).
mithnah_add_unit_test(test_common_wall_text)
mithnah_add_unit_test(test_common_count_text)   # G48: the day count and the minutes of a wait (reads remote/protocol/vectors.json, section dayCount)

# The time zone change probe of ruling 600 (a test tool without a ctest entry; used by the windows job of ci.yml).
add_subdirectory("${PROJECT_SOURCE_DIR}/tests/integration/clock" "${CMAKE_BINARY_DIR}/tests/integration/clock")
