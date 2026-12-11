# mithnah_diagnostics: "save diagnostics to USB" = a plain folder copy of the logs and the config, secrets removed (work order 3D).
mithnah_add_core_module(diagnostics SOURCES export.cpp LIBRARIES mithnah_log)
