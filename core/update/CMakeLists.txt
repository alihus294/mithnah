# mithnah_update (work order 6B): .mup update packages (manifest, Ed25519 signature, full + file-level delta), staging for the launcher,
# quiet-time policy, USB scan, signed feed (latest.json) and resumable download behind an HTTP interface (WinINet on Windows).
#
# Trusted public keys (ruling 14): the production Ed25519 key is generated and held by the owner, outside CI and outside this repo.
# Its PUBLIC half is passed at configure time (64 lowercase hex characters each; slot B is the rotation slot):
#   -DMITHNAH_UPDATE_PUBKEY_A=<hex> -DMITHNAH_UPDATE_PUBKEY_B=<hex>
# With neither set, productionTrustedKeys() is empty and every package and feed is rejected (fail closed). The test keys under
# tools/update/test-keys are never compiled into this library; tests inject them.
set(MITHNAH_UPDATE_PUBKEY_A "" CACHE STRING "Ed25519 update public key, slot A (64 hex chars), empty = none")
set(MITHNAH_UPDATE_PUBKEY_B "" CACHE STRING "Ed25519 update public key, slot B / rotation (64 hex chars), empty = none")
foreach(_slot A B)
  set(_k "${MITHNAH_UPDATE_PUBKEY_${_slot}}")
  if(NOT _k STREQUAL "" AND NOT _k MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "MITHNAH_UPDATE_PUBKEY_${_slot} must be 64 lowercase hex characters")
  endif()
  string(LENGTH "${_k}" _len)
  if(NOT _k STREQUAL "" AND NOT _len EQUAL 64)
    message(FATAL_ERROR "MITHNAH_UPDATE_PUBKEY_${_slot} must be 64 lowercase hex characters (got ${_len})")
  endif()
endforeach()
configure_file(trusted_keys_config.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/update_trusted_keys_config.h" @ONLY)

set(_update_sources
  path_rules.cpp crypto.cpp manifest.cpp zip_reader.cpp package.cpp staging.cpp arming.cpp feed.cpp
  quiet_time.cpp usb_scan.cpp usb_verdict.cpp resumable_download.cpp)
if(WIN32)
  list(APPEND _update_sources wininet_http_client.cpp)
endif()
mithnah_add_core_module(update SOURCES ${_update_sources} LIBRARIES mithnah_prayer mithnah_storage monocypher miniz)
target_include_directories(mithnah_update PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
# Version parsing/comparison come from the version unit (core/src/version.cpp, part of mithnah_core). mithnah_core links every module,
# so this is a static-library cycle; CMake supports cycles between STATIC libraries and repeats them on the link line.
target_include_directories(mithnah_update PUBLIC "${PROJECT_SOURCE_DIR}/core/include")
target_link_libraries(mithnah_update PUBLIC mithnah_core)
if(WIN32)
  target_link_libraries(mithnah_update PRIVATE wininet)
endif()
