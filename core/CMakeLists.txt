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

# Every core/<dir> with a CMakeLists.txt is a module and must define the library target mithnah_<dir> (legacy_import ->
# mithnah_legacy_import). Not modules: common (added above), include and src (the version unit), third_party (vendored code, listed
# explicitly below with its own target name). Sorted so the configure output is stable; the order does not matter for linking
# (target links are resolved after all directories are read). CONFIGURE_DEPENDS re-runs the glob when a module directory appears.
set(_mithnah_modules "")
file(GLOB _core_children RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" LIST_DIRECTORIES true CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*")
list(SORT _core_children)
foreach(_dir IN LISTS _core_children)
  if(_dir MATCHES "^(common|include|src|third_party)$" OR NOT IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/${_dir}")
    continue()
  endif()
  if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_dir}/CMakeLists.txt")
    continue()
  endif()
  if(NOT _dir MATCHES "^[a-z][a-z0-9_]*$")
    message(FATAL_ERROR "core/${_dir}: module directory names are lower_snake (they become the target name mithnah_<dir>)")
  endif()
  add_subdirectory(${_dir})
  if(NOT TARGET mithnah_${_dir})
    message(FATAL_ERROR "core/${_dir}/CMakeLists.txt must define the library target 'mithnah_${_dir}' (use mithnah_add_core_module(${_dir} ...))")
  endif()
  list(APPEND _mithnah_modules mithnah_${_dir})
endforeach()

# Vendored code: directory -> target name.
foreach(_entry IN ITEMS third_party/fdlibm:fdlibm third_party/monocypher:monocypher third_party/miniz:miniz)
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
