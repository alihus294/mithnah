# The help screen (work order 4-4): the task lines, the support contact and the live keys of every open overlay (its keyMap()).
# Uses the painted controls of mithnah_app_settings.
mithnah_add_app_module(help FEATURE
  SOURCES strings_ar.cpp help_content.cpp help_overlay.cpp feature.cpp
  LIBRARIES mithnah_app_settings mithnah_app_shell mithnah_app_text mithnah_app_theme)
