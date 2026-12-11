# core: QtCore only, never QtGui/QtWidgets. Static library linked by app/ and by the tests.
find_package(Git QUIET)
set(MITHNAH_GIT_REV "unknown")
if(GIT_FOUND)
  execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${PROJECT_SOURCE_DIR}" rev-parse --short=12 HEAD
                  OUTPUT_VARIABLE _rev RESULT_VARIABLE _rc OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(_rc EQUAL 0 AND _rev)
    set(MITHNAH_GIT_REV "${_rev}")
  endif()
endif()
configure_file(src/version_config.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/version_config.h" @ONLY)

add_library(mithnah_core STATIC src/version.cpp)
target_include_directories(mithnah_core
  PUBLIC include
  PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(mithnah_core PUBLIC Qt5::Core)
mithnah_target_defaults(mithnah_core)
