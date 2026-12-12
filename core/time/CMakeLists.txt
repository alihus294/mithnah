# mithnah_time: TZif reader (RFC 8536) + POSIX footer rules, zone conversions, the application time source (work order 2B), its file
# store and the build-time floor (7-INT).
include("${CMAKE_CURRENT_SOURCE_DIR}/build_time.cmake")
mithnah_build_time("${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}" _mithnah_build_time_s _mithnah_build_time_source)
configure_file(build_time_config.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/build_time_config.h" @ONLY)
message(STATUS "mithnah build-time floor: ${_mithnah_build_time_s} (${_mithnah_build_time_source})")
mithnah_add_core_module(time SOURCES posix_tz.cpp tzif_reader.cpp zone.cpp time_source.cpp file_time_store.cpp build_time.cpp
  LIBRARIES mithnah_storage)
target_include_directories(mithnah_time PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
