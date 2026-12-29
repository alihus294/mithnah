# app/integration (7-INT): what connects the separately built parts into the installed product. See README.md in this folder.
# Not a FEATURE: main.cpp installs it into the runtime itself, because it has to run before (config import) and after (shared time source)
# the features.
mithnah_add_app_module(integration
  SOURCES
    environment.cpp launcher_link.cpp instance_guard.cpp health_monitor.cpp content_check.cpp config_guard.cpp
    time_hub.cpp phone_dashboard.cpp city_table.cpp install_info.cpp phone_remote.cpp read_only_file_ops.cpp strings_ar.cpp integration.cpp
    update_ledger.cpp update_controller.cpp firewall_step.cpp usb_watch.cpp usb_prompt.cpp device_store_adapter.cpp
  LIBRARIES mithnah_remote_server mithnah_app_pairing mithnah_app_shell mithnah_app_wall mithnah_app_library mithnah_app_settings mithnah_app_text mithnah_app_theme mithnah_update
            mithnah_app_place_confirm mithnah_app_onboarding mithnah_app_slideshow)
# launcher/client/heartbeat_client.h and remote/server/*.h are included from the repository root
target_include_directories(mithnah_app_integration PRIVATE "${PROJECT_SOURCE_DIR}")
# Ruling 129: the online feed (latest.json) is decided at configure time like the trusted keys; empty = the app never makes a network request.
set(MITHNAH_UPDATE_FEED_URL "" CACHE STRING "https URL of the signed latest.json; empty = no online update check")
target_compile_definitions(mithnah_app_integration PRIVATE "MITHNAH_UPDATE_FEED_URL=\"${MITHNAH_UPDATE_FEED_URL}\"")
if(WIN32)
  target_link_libraries(mithnah_app_integration PRIVATE shell32 ole32 oleaut32)   # ShellExecuteExW "runas" of netsh.exe for the firewall rule (ruling 130); the rules read through COM (161)
endif()

# Ruling 135: MITHNAH_ACCEPTANCE_BUILD (top-level CMakeLists.txt) adds the four test switches and the loopback feed; off, the exe holds
# none of their names (tests/unit/integration int_acceptance_names, tools/ci/check_acceptance_build.py).
if(MITHNAH_ACCEPTANCE_BUILD)
  target_sources(mithnah_app_integration PRIVATE acceptance_switches.cpp)
  target_compile_definitions(mithnah_app_integration PUBLIC MITHNAH_ACCEPTANCE_BUILD=1)
endif()
