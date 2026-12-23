# Settings screen (work order 4-4): four tabs over SettingsModel, the PIN gate / PIN flow, the in-app file chooser, the time-confirmation
# panel, and the painted controls (kit) that onboarding, pairing and help reuse. A FEATURE module (feature.cpp).
mithnah_add_app_module(settings FEATURE
  SOURCES
    strings_ar.cpp backends.cpp hub.cpp kit.cpp pin_gate.cpp pin_flow.cpp pin_entry_panel.cpp pin_help_overlay.cpp dialogs.cpp file_chooser.cpp settings_model.cpp
    settings_overlay.cpp time_confirm.cpp time_set_form.cpp time_set_flow.cpp time_set_dialog.cpp restore_marker.cpp typing_hint.cpp feature.cpp
  LIBRARIES mithnah_app_library mithnah_app_shell mithnah_app_wall mithnah_app_text mithnah_app_theme mithnah_app_fonts)
