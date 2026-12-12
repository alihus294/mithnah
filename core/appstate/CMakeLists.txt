# mithnah_appstate (work order 4-0): AppState, the one observed state of the wall and the phone (slideshow, tracker, per-topic
# revisions on one counter). QtCore only.
mithnah_add_core_module(appstate SOURCES app_state.cpp LIBRARIES mithnah_slideshow mithnah_tracker)
