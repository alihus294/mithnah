# mithnah_config: ConfigStore (work order 3A): schema v3, migrations, undo, daily/pre-migration backups, on core/storage.
#
# Region profile (phase 7 rulings 180-181): the fresh-install defaults come from content/profiles/<MITHNAH_REGION_PROFILE>.json, turned
# into generated/region_profile_data.h at configure time. A missing or invalid profile stops the configure step, so no build ships
# without its defaults. Editing the profile, the generator or regions.json re-runs it. regions.json is built in for the method repair of
# ruling 188 (a broken method with a valid point takes region detection's method).
set(MITHNAH_REGION_PROFILE "ahsa" CACHE STRING "Region profile for fresh-install defaults: a file name (without .json) in content/profiles/")
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(_mithnah_profile "${PROJECT_SOURCE_DIR}/content/profiles/${MITHNAH_REGION_PROFILE}.json")
set(_mithnah_profile_gen "${PROJECT_SOURCE_DIR}/tools/content/gen_region_profile.py")
set(_mithnah_regions "${PROJECT_SOURCE_DIR}/content/data/regions.json")
if(NOT EXISTS "${_mithnah_profile}")
  message(FATAL_ERROR "MITHNAH_REGION_PROFILE=${MITHNAH_REGION_PROFILE}: no file ${_mithnah_profile}")
endif()
execute_process(
  COMMAND "${Python3_EXECUTABLE}" "${_mithnah_profile_gen}" --profile "${_mithnah_profile}" --regions "${_mithnah_regions}"
          --out "${CMAKE_CURRENT_BINARY_DIR}/generated/region_profile_data.h"
  RESULT_VARIABLE _mithnah_profile_rc ERROR_VARIABLE _mithnah_profile_err)
if(NOT _mithnah_profile_rc EQUAL 0)
  message(FATAL_ERROR "region profile ${MITHNAH_REGION_PROFILE}: ${_mithnah_profile_err}")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_mithnah_profile}" "${_mithnah_profile_gen}" "${_mithnah_regions}")
message(STATUS "Region profile: ${MITHNAH_REGION_PROFILE}")

mithnah_add_core_module(config
  SOURCES schema.cpp diff.cpp undo.cpp migrations.cpp backups.cpp config_store.cpp region_profile.cpp day.cpp
  LIBRARIES mithnah_storage mithnah_prayer mithnah_hijri mithnah_time)
target_include_directories(mithnah_config PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
