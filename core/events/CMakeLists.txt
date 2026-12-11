# core/events: Hijri events (content/data/events.json), upcoming list, occasion theming and auto-content (content/data/auto-content.json).
mithnah_add_core_module(events SOURCES events.cpp occasion.cpp)
target_link_libraries(mithnah_events PUBLIC mithnah_hijri)
