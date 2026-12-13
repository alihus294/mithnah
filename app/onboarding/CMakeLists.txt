# First-run screen and the location picker (work order 4-4): offline city search over content/data/cities.json, typed coordinates, one
# config write. Links mithnah_app_settings for the painted controls (kit) only.
mithnah_add_app_module(onboarding FEATURE
  SOURCES strings_ar.cpp city_search.cpp location_logic.cpp hub.cpp location_overlay.cpp feature.cpp
  LIBRARIES mithnah_app_place_confirm mithnah_app_settings mithnah_app_shell mithnah_app_text mithnah_app_theme mithnah_geo mithnah_legacy_import)
