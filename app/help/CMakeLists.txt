# The help screen (work order 4-4): rows generated from the live key maps (shell KeyRouter global bindings + every open overlay's keyMap()),
# the mosque's current settings and the support contact. Uses the painted controls and the method names of mithnah_app_settings.
mithnah_add_app_module(help FEATURE
  SOURCES strings_ar.cpp help_content.cpp help_overlay.cpp feature.cpp
  LIBRARIES mithnah_app_settings mithnah_app_shell mithnah_app_text mithnah_app_theme)
