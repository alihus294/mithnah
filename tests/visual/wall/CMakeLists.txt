# Screenshot goldens of the wall (work order 4-2). Included from tests/unit/wall/CMakeLists.txt, because tests/CMakeLists.txt, a shared file,
# only discovers tests/unit/* (CONVENTIONS 2b). Offscreen platform, bundled fonts, fixed instants.
mithnah_add_unit_test(test_wall_golden SOURCES test_wall_golden.cpp wall_scenes.cpp TIMEOUT 300 LIBRARIES mithnah_app_wall)
target_include_directories(test_wall_golden PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
set_property(TEST test_wall_golden APPEND PROPERTY ENVIRONMENT
  "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")

# The overflow matrix: every scene at every size and text size, with and without banner and logo; ink must stay inside its box.
mithnah_add_unit_test(test_wall_overflow SOURCES test_wall_overflow.cpp wall_scenes.cpp TIMEOUT 300 LIBRARIES mithnah_app_wall)
target_include_directories(test_wall_overflow PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
set_property(TEST test_wall_overflow APPEND PROPERTY ENVIRONMENT
  "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")

# The compare sheets (M-G2 section 5): skipped unless MITHNAH_WALL_COMPARE=1 (ci's wall_compare input); written to the temp folder, never committed.
mithnah_add_unit_test(test_wall_compare SOURCES test_wall_compare.cpp wall_scenes.cpp TIMEOUT 300 LIBRARIES mithnah_app_wall)
target_include_directories(test_wall_compare PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
set_property(TEST test_wall_compare APPEND PROPERTY ENVIRONMENT
  "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")
