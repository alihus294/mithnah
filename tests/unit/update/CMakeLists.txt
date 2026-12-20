# Unit tests of core/update (work order 6B).
# Test support (test keys from tools/update/test-keys, Monocypher signing, hostile zips via miniz's writer) is compiled into each test.
set(_support update_test_support.cpp)
mithnah_add_unit_test(test_update_package SOURCES test_update_package.cpp ${_support})
# Ruling 317: the test reads the same generated update_trusted_keys_config.h as core/update/crypto.cpp (PRIVATE to mithnah_update).
get_target_property(_update_bin mithnah_update BINARY_DIR)
target_include_directories(test_update_package PRIVATE "${_update_bin}/generated")
mithnah_add_unit_test(test_update_feed SOURCES test_update_feed.cpp ${_support})
mithnah_add_unit_test(test_update_quiet)
mithnah_add_unit_test(test_update_usb_verdict)
# The package rules (ruling 447): the shared vectors through core/update, with the launcher's rule beside it.
mithnah_add_unit_test(test_update_rules LIBRARIES mithnah_launcher_core)

# mithnah_update links on its own: a plain executable that links ONLY mithnah_update (mithnah_add_unit_test would add mithnah_core, whose
# repeated link line used to hide undeclared dependencies of the module, when core and update were a cycle). QtCore comes with the module.
add_executable(test_update_links_alone test_update_links_alone.cpp)
target_link_libraries(test_update_links_alone PRIVATE mithnah_update)
mithnah_target_defaults(test_update_links_alone)
add_test(NAME test_update_links_alone COMMAND test_update_links_alone)
set_tests_properties(test_update_links_alone PROPERTIES TIMEOUT 60
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen;ASAN_OPTIONS=detect_leaks=1:abort_on_error=0;UBSAN_OPTIONS=print_stacktrace=1")

# Resume tests need sockets: QtNetwork is linked into this test only (core/update stays QtCore-only).
find_package(Qt5 5.15 REQUIRED COMPONENTS Network)
mithnah_add_unit_test(test_update_download SOURCES test_update_download.cpp local_http_server.cpp LIBRARIES Qt5::Network TIMEOUT 120)

# Python tools: self-test, and the cross-language round trip (Python builds/signs, C++ verifies/stages). Skipped without Python 3.
find_package(Python3 COMPONENTS Interpreter QUIET)
set(_py "")
if(Python3_Interpreter_FOUND)
  set(_py "${Python3_EXECUTABLE}")
  add_test(NAME test_update_tools COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/test_update_tools.py" "${PROJECT_SOURCE_DIR}")
  set_tests_properties(test_update_tools PROPERTIES TIMEOUT 300)
else()
  message(STATUS "test_update_tools: no Python 3 interpreter, skipped")
endif()
file(TO_CMAKE_PATH "${_py}" _py)
# The end-to-end test applies the staged update with the launcher's real UpdateApplier (launcher/core, work order 6A) over 6A's
# in-memory FakeFileSystem (tests/unit/launcher/fake_file_system.h, read-only use).
mithnah_add_unit_test(test_update_roundtrip SOURCES test_update_roundtrip.cpp ${_support} LIBRARIES mithnah_launcher_core TIMEOUT 300)
target_compile_definitions(test_update_roundtrip PRIVATE "MITHNAH_PYTHON3=\"${_py}\"")
target_include_directories(test_update_roundtrip PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit/launcher")
# Qt 5 on Linux encodes file names with the locale codec; the build image runs in the C locale, which would turn the Arabic file names
# of this test into '?'. Windows uses UTF-16 file APIs and is unaffected.
set_property(TEST test_update_roundtrip APPEND PROPERTY ENVIRONMENT "LC_ALL=C.UTF-8")
