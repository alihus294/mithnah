# mithnah_geo (phase 7 rulings 192-193, 195.1): the nearest named place to a point (bundled cities + the region profile's places) and the
# parser of pasted coordinate text (plain numbers, geo: links, map links, full plus codes). QtCore only; no file or network access.
mithnah_add_core_module(geo
  SOURCES nearest_place.cpp coordinate_text.cpp
  LIBRARIES mithnah_config mithnah_legacy_import)
