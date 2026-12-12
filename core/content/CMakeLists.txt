# mithnah_content: the operator's custom duas (work order 3C: custom_store, old export import) and the library (work order 4-0): the
# lazy content-pack reader, folded search, the library index (display order, aliases, browse/search/open) and the decks built in memory
# (custom items, Tasbih al-Zahra). QtCore only.
mithnah_add_core_module(content
  SOURCES custom_store.cpp deck.cpp search.cpp pack_reader.cpp deck_builder.cpp library_index.cpp
  LIBRARIES mithnah_storage miniz)
