# app/integration (7-INT): what connects the separately built parts into the installed product. See README.md in this folder.
# Not a FEATURE: main.cpp installs it into the runtime itself, because it has to run before (config import) and after (shared time source)
# the features.
mithnah_add_app_module(integration
  SOURCES
    environment.cpp launcher_link.cpp instance_guard.cpp health_monitor.cpp content_check.cpp legacy_migration.cpp config_guard.cpp
    time_hub.cpp phone_dashboard.cpp city_table.cpp install_info.cpp phone_remote.cpp read_only_file_ops.cpp strings_ar.cpp integration.cpp
  LIBRARIES mithnah_remote_server mithnah_app_pairing mithnah_app_shell mithnah_app_wall mithnah_app_library mithnah_app_settings mithnah_app_text mithnah_app_theme)
# launcher/client/heartbeat_client.h and remote/server/*.h are included from the repository root
target_include_directories(mithnah_app_integration PRIVATE "${PROJECT_SOURCE_DIR}")
