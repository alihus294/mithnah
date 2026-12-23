# The bundled fonts (two families, three files) as Qt resources + the loader (work order 4-1). README.md records upstream URL, SHA-256 and licence.
mithnah_add_app_module(fonts SOURCES font_set.cpp fonts.qrc LIBRARIES mithnah_app_theme)
set_target_properties(mithnah_app_fonts PROPERTIES AUTORCC ON)
