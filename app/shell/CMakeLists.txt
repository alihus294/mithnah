# The shell (work order 4-1): window, overlay manager (one keyboard owner, one Esc order), key router, toast host, error presenter,
# idle monitor, quit guard with PIN, process policy, run probe (CI hooks), feature host and the runtime that wires core services.
mithnah_add_app_module(shell
  SOURCES
    strings_ar.cpp place_text.cpp key_map.cpp overlay.cpp overlay_manager.cpp key_router.cpp idle_monitor.cpp toast_host.cpp error_presenter.cpp
    pin_pad.cpp secrets_status.cpp quit_dialog.cpp floating_menu.cpp main_window.cpp placeholder_wall.cpp forwarding_paginator.cpp
    platform.cpp front.cpp wall_clock.cpp run_probe.cpp app_runtime.cpp cli_options.cpp power_events.cpp screens.cpp desk_window.cpp projector.cpp
  LIBRARIES mithnah_app_theme mithnah_app_fonts mithnah_app_text)
