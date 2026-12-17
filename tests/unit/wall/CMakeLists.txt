# Unit tests of app/wall (work order 4-2). They link the wall library, not the exe; the Qt platform is offscreen (mithnah_add_unit_test).
# Every test takes its clock as input (FakeClock / explicit instants) and its zone from the bundled TZif data, so all of them are green under any TZ.
mithnah_add_unit_test(test_wall_format LIBRARIES mithnah_app_wall)
mithnah_add_unit_test(test_wall_layout LIBRARIES mithnah_app_wall)
mithnah_add_unit_test(test_wall_model LIBRARIES mithnah_app_wall)
mithnah_add_unit_test(test_wall_controller LIBRARIES mithnah_app_wall TIMEOUT 300)
mithnah_add_unit_test(test_wall_widget LIBRARIES mithnah_app_wall TIMEOUT 300)
mithnah_add_unit_test(test_wall_strings LIBRARIES mithnah_app_wall)
mithnah_add_unit_test(test_wall_readable LIBRARIES mithnah_app_wall)
mithnah_add_unit_test(test_wall_logo_refresh LIBRARIES mithnah_app_wall)
target_include_directories(test_wall_logo_refresh PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/app_shell")
mithnah_add_unit_test(test_wall_feature LIBRARIES mithnah_app_wall)
target_include_directories(test_wall_feature PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/app_shell")

# Widget tests build a QApplication with real widgets and offscreen painting: LeakSanitizer reports Qt's own one-time allocations, silenced by the
# shell tests' suppression file (as every widget test of app_shell does).
foreach(t test_wall_widget test_wall_strings test_wall_readable test_wall_logo_refresh test_wall_feature)
  set_property(TEST ${t} APPEND PROPERTY ENVIRONMENT
    "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")
endforeach()

# tests/visual/wall: the screenshot goldens (own directory, pulled in from here)
add_subdirectory("${PROJECT_SOURCE_DIR}/tests/visual/wall" "${CMAKE_CURRENT_BINARY_DIR}/visual_wall")
mithnah_add_unit_test(test_wall_prayer_order LIBRARIES mithnah_app_wall)
set_property(TEST test_wall_prayer_order APPEND PROPERTY ENVIRONMENT
  "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")

# ruling 125: the prayer instants app/integration reads are the wall's own (prayer_instants.h)
mithnah_add_unit_test(test_wall_prayer_instants LIBRARIES mithnah_app_wall)

# D2: an error toast stays long enough to be read, or until tapped (app/shell/error_presenter)
mithnah_add_unit_test(test_wall_error_toast LIBRARIES mithnah_app_wall)
set_property(TEST test_wall_error_toast APPEND PROPERTY ENVIRONMENT
  "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")
