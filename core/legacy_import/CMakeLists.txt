# mithnah_legacy_import (work order 3C): first-run import of the old Electron app's prayer-config.json (schema 0/1/2).
# Stage 1 legacy_config: port of the old coerce(migrate()); stage 2 config_mapping: old view -> new fields + notices.
mithnah_add_core_module(legacy_import
  SOURCES detail/js_value.cpp legacy_config.cpp city_index.cpp config_mapping.cpp first_run.cpp
  LIBRARIES mithnah_prayer mithnah_hijri mithnah_storage)
