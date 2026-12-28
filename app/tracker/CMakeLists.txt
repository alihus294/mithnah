# The tracker screen (work order 4-3): the rakah tracker, Tasbih al-Zahra and the imam picker as a view of AppState.
mithnah_add_app_module(tracker
  SOURCES strings_ar.cpp tracker_overlay.cpp tracker_wiring.cpp tracker_desk.cpp tracker_feature.cpp
  LIBRARIES mithnah_app_library mithnah_app_shell mithnah_app_text mithnah_app_theme mithnah_app_fonts mithnah_app_wall
  FEATURE)
