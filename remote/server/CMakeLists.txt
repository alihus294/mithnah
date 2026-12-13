# remote/server: the phone remote's server (work order 5A; contract: remote/protocol/README.md + remote-protocol.schema.json).
#   mithnah_remote_server   the library the app links in Phase 7 (QtCore + QtNetwork + QtWebSockets only, no widgets)
#   remote-testhost         a headless server with fake wall data and a control port, for tests/integration/remote and tests/e2e.
#                           Never shipped: it is built only with MITHNAH_BUILD_TESTS.
# The root CMakeLists adds this directory because the file exists.
find_package(Qt5 5.15 REQUIRED COMPONENTS Core Network WebSockets)

# --- the phone page (remote/web, work order 5B) and the schema, embedded as fixed resources ----------------------------------------------
# Only browser asset types are taken; README, tests and tools lying next to them never reach the binary. Without an index.html yet, a
# tiny fallback page is embedded so the server (and its tests) work on their own.
set(_remote_web_dir "${PROJECT_SOURCE_DIR}/remote/web")
set(_remote_web_globs "")
foreach(_ext IN ITEMS html css js svg png ico woff2 json webmanifest)
  list(APPEND _remote_web_globs "${_remote_web_dir}/*.${_ext}")
endforeach()
file(GLOB _remote_web_files CONFIGURE_DEPENDS ${_remote_web_globs})
list(SORT _remote_web_files)
if(NOT EXISTS "${_remote_web_dir}/index.html")
  set(_remote_web_files "${CMAKE_CURRENT_SOURCE_DIR}/fallback/index.html")
endif()
set(_remote_qrc "<!DOCTYPE RCC><RCC version=\"1.0\">\n<qresource prefix=\"/mithnah/remote/web\">\n")
foreach(_file IN LISTS _remote_web_files)
  get_filename_component(_name "${_file}" NAME)
  if(NOT _name MATCHES "^[A-Za-z0-9][A-Za-z0-9._-]*$")
    message(FATAL_ERROR "remote/web/${_name}: the server only serves plain ASCII file names")
  endif()
  file(SIZE "${_file}" _size)
  if(_size GREATER 524288)
    message(FATAL_ERROR "remote/web/${_name} is ${_size} bytes: the largest embedded resource is 512 KiB (protocol README 3.3)")
  endif()
  string(APPEND _remote_qrc "<file alias=\"${_name}\">${_file}</file>\n")
endforeach()
string(APPEND _remote_qrc "</qresource>\n<qresource prefix=\"/mithnah/remote/protocol\">\n"
  "<file alias=\"schema.json\">${PROJECT_SOURCE_DIR}/remote/protocol/remote-protocol.schema.json</file>\n</qresource>\n</RCC>\n")
set(_remote_qrc_file "${CMAKE_CURRENT_BINARY_DIR}/mithnah_remote.qrc")
file(WRITE "${_remote_qrc_file}.tmp" "${_remote_qrc}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_remote_qrc_file}.tmp" "${_remote_qrc_file}")
qt5_add_resources(_remote_rcc "${_remote_qrc_file}")

add_library(mithnah_remote_server STATIC
  address_watch.cpp
  city_directory.cpp
  commands.cpp
  connection.cpp
  device_store.h   # Q_OBJECT interface (ruling 143): listed so AUTOMOC runs on it
  http_head.cpp
  limiters.cpp
  pairing.cpp
  protocol.cpp
  remote_server.cpp
  schema_validator.cpp
  strict_json.cpp
  web_assets.cpp
  wire.cpp
  ${_remote_rcc})
# Include spelling: "remote/server/x.h", "remote/protocol/time_sync_reply.h" (the repository root is the include root of remote/).
target_include_directories(mithnah_remote_server PUBLIC "${PROJECT_SOURCE_DIR}")
target_link_libraries(mithnah_remote_server PUBLIC mithnah_core Qt5::Core Qt5::Network Qt5::WebSockets)
mithnah_target_defaults(mithnah_remote_server)

if(MITHNAH_BUILD_TESTS)
  # The testhost plays the app: it owns a real secrets store and hands the server the app's own adapter (ruling 143), compiled in here.
  add_library(mithnah_remote_testkit STATIC testhost/control.cpp testhost/fake_wall.cpp "${PROJECT_SOURCE_DIR}/app/integration/device_store_adapter.cpp"
    "${PROJECT_SOURCE_DIR}/app/integration/device_store_adapter.h")
  target_include_directories(mithnah_remote_testkit PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/testhost" "${PROJECT_SOURCE_DIR}/app")
  target_link_libraries(mithnah_remote_testkit PUBLIC mithnah_remote_server)
  mithnah_target_defaults(mithnah_remote_testkit)
  add_executable(remote-testhost testhost/main.cpp)
  target_link_libraries(remote-testhost PRIVATE mithnah_remote_testkit)
  target_compile_definitions(remote-testhost PRIVATE "MITHNAH_CONTENT_DIR=\"${PROJECT_SOURCE_DIR}/content\"")
  mithnah_target_defaults(remote-testhost)
  # tests/CMakeLists.txt only discovers tests/unit/*; the server's integration tests are added from here.
  add_subdirectory("${PROJECT_SOURCE_DIR}/tests/integration/remote" "${PROJECT_BINARY_DIR}/tests/integration/remote")
endif()
