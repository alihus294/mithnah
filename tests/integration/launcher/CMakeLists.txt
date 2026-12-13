# Launcher integration test (work order 6A): the real launcher.exe supervising a fake app in a temporary install folder
# (run_scenarios.py). Windows only (ctest on the Windows CI runner); on Linux the same scenarios run under Wine via run_wine.sh.
# Added from tests/unit/launcher/CMakeLists.txt (tests/CMakeLists.txt only discovers tests/unit/*).
if(NOT WIN32)
  return()
endif()
if(NOT TARGET mithnah-launcher)
  message(FATAL_ERROR "launcher_integration: target mithnah-launcher must be defined before the tests (root CMakeLists.txt order)")
endif()

add_executable(launcher_fake_app WIN32 fake_app.cpp)
target_include_directories(launcher_fake_app PRIVATE "${PROJECT_SOURCE_DIR}")
set_target_properties(launcher_fake_app PROPERTIES AUTOMOC OFF)
target_compile_options(launcher_fake_app PRIVATE -municode)
# static: the fake app is copied alone into a temporary app\ folder
target_link_options(launcher_fake_app PRIVATE -municode -static -static-libgcc -static-libstdc++)
mithnah_target_defaults(launcher_fake_app)

add_executable(launcher_stop_helper stop_launcher.cpp)
set_target_properties(launcher_stop_helper PROPERTIES AUTOMOC OFF)
target_link_options(launcher_stop_helper PRIVATE -static -static-libgcc -static-libstdc++)
mithnah_target_defaults(launcher_stop_helper)

find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
  add_test(NAME launcher_integration
    COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/run_scenarios.py"
            --launcher $<TARGET_FILE:mithnah-launcher> --fake-app $<TARGET_FILE:launcher_fake_app>
            --stopper $<TARGET_FILE:launcher_stop_helper> --work "${CMAKE_CURRENT_BINARY_DIR}/work")
  set_tests_properties(launcher_integration PROPERTIES TIMEOUT 600)
else()
  message(WARNING "launcher_integration: no Python 3 interpreter found, test not registered")
endif()
