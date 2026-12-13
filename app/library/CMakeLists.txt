# The library (work order 4-3): the library service (pack, custom items, favourites and recents, today's dua), the library screen with its editor
# and delete confirmation, and the feature that registers them.
mithnah_add_app_module(library
  SOURCES atomic_write.cpp content_paths.cpp ui_prefs.cpp today_dua.cpp library_service.cpp strings_ar.cpp library_dialogs.cpp library_overlay.cpp library_wiring.cpp
          library_feature.cpp
  LIBRARIES mithnah_app_shell mithnah_app_text mithnah_app_theme mithnah_app_fonts
  FEATURE)
