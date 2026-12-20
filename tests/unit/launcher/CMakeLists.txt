# Unit tests of the launcher core (work order 6A). The core is Qt-free; the tests use QtTest like every other unit test.
mithnah_add_unit_test(test_launcher_formats LIBRARIES mithnah_launcher_core)
mithnah_add_unit_test(test_launcher_supervisor LIBRARIES mithnah_launcher_core)
mithnah_add_unit_test(test_launcher_data_dir LIBRARIES mithnah_launcher_core)
mithnah_add_unit_test(test_launcher_fault_injection LIBRARIES mithnah_launcher_core TIMEOUT 600)

# The Windows-only integration test lives in tests/integration/launcher (not auto-discovered): plug it in from here.
if(EXISTS "${PROJECT_SOURCE_DIR}/tests/integration/launcher/CMakeLists.txt")
  add_subdirectory("${PROJECT_SOURCE_DIR}/tests/integration/launcher" "${CMAKE_BINARY_DIR}/tests/integration/launcher")
endif()
