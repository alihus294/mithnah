# mithnah_config: ConfigStore (work order 3A): schema v3, migrations, undo, daily/pre-migration backups, on core/storage.
mithnah_add_core_module(config
  SOURCES schema.cpp diff.cpp undo.cpp migrations.cpp backups.cpp config_store.cpp
  LIBRARIES mithnah_storage mithnah_prayer mithnah_hijri mithnah_time)
