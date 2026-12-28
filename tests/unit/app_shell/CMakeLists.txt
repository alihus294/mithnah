# Unit tests of app/theme, app/fonts, app/text and app/shell (work order 4-1). They link the app libraries, not the exe; the Qt platform is
# offscreen (mithnah_add_unit_test). tests/visual/text (the corpus test) is pulled in from here because tests/CMakeLists.txt, a shared file,
# only discovers tests/unit/* (see CONVENTIONS 2b); tests/visual/<dir> may be added the same way by their owners.
mithnah_add_unit_test(test_app_theme LIBRARIES mithnah_app_theme)
mithnah_add_unit_test(test_app_fonts LIBRARIES mithnah_app_fonts mithnah_app_text)
mithnah_add_unit_test(test_app_text TIMEOUT 120 LIBRARIES mithnah_app_text)
target_compile_definitions(test_app_text PRIVATE "MITHNAH_LINE_BOX_POLICY=\"${PROJECT_SOURCE_DIR}/tests/fixtures/arabic/line-box-policy.json\"")
mithnah_add_unit_test(test_app_overlays TIMEOUT 120 LIBRARIES mithnah_app_shell)
mithnah_add_unit_test(test_app_desk TIMEOUT 120 LIBRARIES mithnah_app_shell)   # ruling 902: the operator's window on a second screen
mithnah_add_unit_test(test_app_runtime TIMEOUT 150 LIBRARIES mithnah_app_shell)
mithnah_add_unit_test(test_app_error_toast LIBRARIES mithnah_app_shell)   # D2: an error toast stays long enough to read, or until tapped
mithnah_add_unit_test(test_app_contact_order LIBRARIES mithnah_app_shell)   # rulings 581, 585: the support contact reads in the typed order (visual order, read from Qt's layout)
mithnah_add_unit_test(test_app_menu_pill LIBRARIES mithnah_app_shell)   # M-G2 1C: the pill's one rectangle (B15) and its faded look (D20)
mithnah_add_unit_test(test_app_platform LIBRARIES mithnah_app_shell)
mithnah_add_unit_test(test_power_events LIBRARIES mithnah_app_shell)   # M-J plan Phase 2: sleep and wake to the time source; a Resume after a cancelled sleep
mithnah_add_unit_test(test_app_place_text LIBRARIES mithnah_app_shell)
mithnah_add_unit_test(test_app_pin_check TIMEOUT 300 LIBRARIES mithnah_app_shell)
mithnah_add_unit_test(test_app_pin_worker TIMEOUT 120 LIBRARIES mithnah_app_shell)

# The order in which a restarted wall takes the front. Plain C++, no Qt, no QtTest.
add_executable(test_app_front test_app_front.cpp "${PROJECT_SOURCE_DIR}/app/shell/front.cpp")
target_include_directories(test_app_front PRIVATE "${PROJECT_SOURCE_DIR}/app")
set_target_properties(test_app_front PROPERTIES AUTOMOC OFF)
mithnah_target_defaults(test_app_front)
add_test(NAME test_app_front COMMAND test_app_front)
set_tests_properties(test_app_front PROPERTIES TIMEOUT 60
  ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:abort_on_error=0;UBSAN_OPTIONS=print_stacktrace=1")

# Which screen the worshippers see, and the wait after a change. Plain C++, no Qt, no QtTest.
add_executable(test_app_screens test_app_screens.cpp "${PROJECT_SOURCE_DIR}/app/shell/screens.cpp")
target_include_directories(test_app_screens PRIVATE "${PROJECT_SOURCE_DIR}/app")
set_target_properties(test_app_screens PROPERTIES AUTOMOC OFF)
mithnah_target_defaults(test_app_screens)
add_test(NAME test_app_screens COMMAND test_app_screens)
set_tests_properties(test_app_screens PROPERTIES TIMEOUT 60
  ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:abort_on_error=0;UBSAN_OPTIONS=print_stacktrace=1")

# tests/visual/text: the corpus test (own pack build, see its CMakeLists.txt)
add_subdirectory("${PROJECT_SOURCE_DIR}/tests/visual/text" "${CMAKE_CURRENT_BINARY_DIR}/visual_text")

# tests/visual/error_toast: screenshot goldens of the error toast with a support contact (rulings 581, 585)
add_subdirectory("${PROJECT_SOURCE_DIR}/tests/visual/error_toast" "${CMAKE_CURRENT_BINARY_DIR}/visual_error_toast")

# LeakSanitizer: the offscreen plugin's own screen leak is suppressed for these widget tests (lsan.supp says why); ours are not.
foreach(_t test_app_theme test_app_fonts test_app_text test_app_overlays test_app_desk test_app_error_toast test_app_contact_order test_app_menu_pill test_app_runtime test_app_pin_check test_app_pin_worker)
  set_property(TEST ${_t} APPEND PROPERTY ENVIRONMENT "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")
endforeach()
