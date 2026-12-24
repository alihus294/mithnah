# The wall dashboard (work order 4-2): clock, Hijri + Gregorian dates, masthead, next prayer + countdown, five-cell row (at every width),
# one bottom line (event, announcement, salawat), four looks on painted plates, logo, burn-in drift, default-location and time warnings.
# Layout is a pure function of (size, state); timers go to the next boundary, never polling. FEATURE: registers the wall factory.
mithnah_add_app_module(wall
  SOURCES
    wall_looks.cpp wall_plates.cpp wall_plates.qrc wall_strings.cpp wall_format.cpp wall_data.cpp prayer_instants.cpp wall_state.cpp wall_model.cpp wall_layout.cpp wall_painter.cpp
    announcement.cpp corner_clock.cpp wall_controller.cpp wall_widget.cpp wall_feature.cpp
  LIBRARIES mithnah_app_shell mithnah_app_text mithnah_app_theme mithnah_app_fonts
  FEATURE)
set_target_properties(mithnah_app_wall PROPERTIES AUTORCC ON)
