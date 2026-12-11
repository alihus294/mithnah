# mithnah_legacy_import (work order 3C): first-run import of the old Electron app's prayer-config.json (schema 0/1/2).
# config_v3 hands the result to 3A's ConfigStore::replaceAll().
# Stage 1 legacy_config: port of the old coerce(migrate()); stage 2 config_mapping: old view -> new fields + notices.
mithnah_add_core_module(legacy_import
  SOURCES detail/js_value.cpp legacy_config.cpp city_index.cpp config_mapping.cpp first_run.cpp config_v3.cpp
  LIBRARIES mithnah_prayer mithnah_hijri mithnah_storage mithnah_config)
