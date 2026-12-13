# The one confirmation of a place (rulings 193, 200-201): the place card (name, country, coordinates, zone), the «قرب: …» line and today's five prayer
# times, with «نعم» / «لا». The first-run and settings location screens paint the card inside their own Confirm stage (paintCard); a place a phone
# proposes opens ConfirmOverlay (default focus «لا», ruling 166). Links mithnah_app_settings for the painted controls (kit) only.
mithnah_add_app_module(place_confirm
  SOURCES strings_ar.cpp place_card.cpp confirm_overlay.cpp
  LIBRARIES mithnah_app_settings mithnah_app_shell mithnah_app_text mithnah_app_theme mithnah_geo mithnah_legacy_import)
