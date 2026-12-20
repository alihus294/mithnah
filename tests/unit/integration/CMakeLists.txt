# Tests of app/integration (7-INT). The core parts behind it (restore notice in session.json, time.json, the build-time floor) are
# tested here too: they exist for it. tests/integration/app (the real exe as a process) is pulled in at the end, because
# tests/CMakeLists.txt, a shared file, only discovers tests/unit/*.
mithnah_add_unit_test(test_int_session_notice)
mithnah_add_unit_test(test_int_time_store)
mithnah_add_unit_test(test_int_launcher_link LIBRARIES mithnah_app_integration)
target_include_directories(test_int_launcher_link PRIVATE "${PROJECT_SOURCE_DIR}")
mithnah_add_unit_test(test_int_instance_guard LIBRARIES mithnah_app_integration)
mithnah_add_unit_test(test_int_legacy_migration TIMEOUT 240 LIBRARIES mithnah_app_integration)
mithnah_add_unit_test(test_int_config_guard LIBRARIES mithnah_app_integration)
mithnah_add_unit_test(test_int_update LIBRARIES mithnah_app_integration)
target_include_directories(test_int_update PRIVATE "${PROJECT_SOURCE_DIR}")   # launcher/client/exit_codes.h
target_sources(test_int_update PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/update/update_test_support.cpp")   # signed test packages (test key A)
mithnah_add_unit_test(test_int_content_check LIBRARIES mithnah_app_integration)   # ruling 440: the health gate's list = stage-required.txt
mithnah_add_unit_test(test_int_firewall LIBRARIES mithnah_app_integration)
target_include_directories(test_int_firewall PRIVATE "${PROJECT_SOURCE_DIR}")
mithnah_add_unit_test(test_int_city_table TIMEOUT 240 LIBRARIES mithnah_app_integration)   # plan 3 of 1.0.2; ASan/LSan in CI: quitting mid-read
target_include_directories(test_int_city_table PRIVATE "${PROJECT_SOURCE_DIR}")

# Under ASan with full stacks (LSAN_OPTIONS below) the power-cut sweep and the composed app run about five times slower.
if(MITHNAH_SANITIZE)
  set_tests_properties(test_int_config_guard PROPERTIES TIMEOUT 1200)
  set_property(TEST test_int_config_guard APPEND PROPERTY ENVIRONMENT "QTEST_FUNCTION_TIMEOUT=1100000")   # QtTest's own 300 s per row
endif()

add_test(NAME int_build_time COMMAND ${CMAKE_COMMAND} -DSRC=${PROJECT_SOURCE_DIR}/core/time -DWORK=${CMAKE_CURRENT_BINARY_DIR}/build_time
  -P ${CMAKE_CURRENT_SOURCE_DIR}/build_time_test.cmake)

# A complete content folder as the installer lays it out: content/data, content/tz (copied by the tests) and the real pack, built here by the
# project's own tool (as tests/unit/content does).
find_package(Python3 COMPONENTS Interpreter)
if(NOT Python3_Interpreter_FOUND)
  message(FATAL_ERROR "tests/unit/integration: Python 3 is required to build the real content pack (or configure with -DMITHNAH_BUILD_TESTS=OFF)")
endif()
file(GLOB _int_deck_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/decks/*.json")
file(GLOB _int_pack_tools CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/tools/content/*.py")
set(MITHNAH_INT_PACK "${CMAKE_CURRENT_BINARY_DIR}/int-content.pack")
add_custom_command(
  OUTPUT "${MITHNAH_INT_PACK}"
  COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/tools/content/pack.py" pack "${PROJECT_SOURCE_DIR}/content/decks" -o "${MITHNAH_INT_PACK}" --no-validate
  DEPENDS ${_int_deck_files} ${_int_pack_tools}
  COMMENT "pack.py: content/decks -> int-content.pack (integration test input)"
  VERBATIM)
add_custom_target(mithnah_int_pack DEPENDS "${MITHNAH_INT_PACK}")

# The features the composed test uses are named in the test itself; every app library is linked, as into the exe.
set(_int_app_tests test_int_app test_int_remote test_int_usb)
if(MITHNAH_ACCEPTANCE_BUILD)
  list(APPEND _int_app_tests test_int_acceptance)   # ruling 135: the four switches exist only in this build
endif()
foreach(_t ${_int_app_tests})
  mithnah_add_unit_test(${_t} TIMEOUT 240 LIBRARIES mithnah_app_integration mithnah_app_onboarding mithnah_app_pairing mithnah_app_slideshow
    mithnah_app_settings mithnah_app_tracker)
  target_sources(${_t} PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/update/update_test_support.cpp")   # signed test packages (test key A)
  add_dependencies(${_t} mithnah_int_pack)
  set_tests_properties(${_t} PROPERTIES RESOURCE_LOCK mithnah_phone_ports)   # test_int_remote binds 3100-3109; run_installed's wall listens there
  target_include_directories(${_t} PRIVATE "${PROJECT_SOURCE_DIR}")
  target_compile_definitions(${_t} PRIVATE "MITHNAH_INT_PACK=\"${MITHNAH_INT_PACK}\"")
  if(MITHNAH_SANITIZE)
    set_tests_properties(${_t} PROPERTIES TIMEOUT 1200)
  endif()
endforeach()

foreach(_t test_int_legacy_migration test_int_config_guard test_int_app test_int_remote test_int_usb)
  set_property(TEST ${_t} APPEND PROPERTY ENVIRONMENT
    "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")
endforeach()

# Ruling 135, both configurations: the exe holds the four switch names exactly when it is the acceptance build.
if(TARGET mithnah)
  if(MITHNAH_ACCEPTANCE_BUILD)
    set(_want ON)
  else()
    set(_want OFF)
  endif()
  add_test(NAME int_acceptance_names COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:mithnah> -DWANT=${_want} -P ${CMAKE_CURRENT_SOURCE_DIR}/acceptance_names.cmake)
endif()

add_subdirectory("${PROJECT_SOURCE_DIR}/tests/integration/app" "${CMAKE_CURRENT_BINARY_DIR}/process")

# The USB question's screenshot goldens (rulings 373, 374), CONVENTIONS 2b.
add_subdirectory("${PROJECT_SOURCE_DIR}/tests/visual/usb_prompt" "${CMAKE_CURRENT_BINARY_DIR}/visual_usb_prompt")
# The message about a refused package (UX-D7).
add_subdirectory("${PROJECT_SOURCE_DIR}/tests/visual/usb_message" "${CMAKE_CURRENT_BINARY_DIR}/visual_usb_message")
