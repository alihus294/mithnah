# Tests of app/slideshow (work order 4-3): geometry, paginator, overlay keys (RTL), back/badge guarantees, chrome, font scale, session record.
# tests/visual/slideshow (real-pack corpus + goldens) is pulled in from here (CONVENTIONS 2b).
mithnah_add_unit_test(test_slideshow_ui TIMEOUT 180 LIBRARIES mithnah_app_slideshow mithnah_app_shell)
target_include_directories(test_slideshow_ui PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/app_shell")
set_property(TEST test_slideshow_ui APPEND PROPERTY ENVIRONMENT
  "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")

add_subdirectory("${PROJECT_SOURCE_DIR}/tests/visual/slideshow" "${CMAKE_CURRENT_BINARY_DIR}/visual_slideshow")
