# The slideshow (work order 4-3): the deterministic text paginator, the page geometry shared with the overlay, the overlay with its RTL key map,
# and the feature that wires it to AppState and the session file.
mithnah_add_app_module(slideshow
  SOURCES reading_layout.cpp reading_settings.cpp text_paginator.cpp strings_ar.cpp slideshow_overlay.cpp resumed_deck.cpp slideshow_wiring.cpp slideshow_desk.cpp slideshow_feature.cpp
  LIBRARIES mithnah_app_library mithnah_app_shell mithnah_app_text mithnah_app_theme mithnah_app_fonts mithnah_app_wall
  FEATURE)
