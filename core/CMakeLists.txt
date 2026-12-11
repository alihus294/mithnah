# core: QtCore only, never QtGui/QtWidgets. One static library `mithnah_core` = version unit + every module found below.
# Modules plug in by existing: a directory with its own CMakeLists.txt is picked up, nothing here is edited (CONVENTIONS section 2b).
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

add_subdirectory(common)  # mithnah_common: CivilDate, UtcMs, Result, Clock

# target name <- directory; the order is irrelevant (target links are resolved after all directories are read).
set(_mithnah_modules "")
foreach(_entry IN ITEMS prayer:mithnah_prayer time:mithnah_time hijri:mithnah_hijri events:mithnah_events third_party/fdlibm:fdlibm)
  string(REPLACE ":" ";" _pair "${_entry}")
  list(GET _pair 0 _dir)
  list(GET _pair 1 _target)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_dir}/CMakeLists.txt")
    add_subdirectory(${_dir})
    if(NOT TARGET ${_target})
      message(FATAL_ERROR "core/${_dir}/CMakeLists.txt must define the library target '${_target}'")
    endif()
    list(APPEND _mithnah_modules ${_target})
  endif()
endforeach()
message(STATUS "mithnah core modules: common ${_mithnah_modules}")

add_library(mithnah_core STATIC src/version.cpp)
target_include_directories(mithnah_core
  PUBLIC include
  PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(mithnah_core PUBLIC Qt5::Core mithnah_common ${_mithnah_modules})
mithnah_target_defaults(mithnah_core)
