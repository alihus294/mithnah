# mithnah_content (work order 3C): the operator's custom duas/ziyarat/taqibat in custom-content.json (durable, through core/storage),
# with the old renderer's export formats (mithnah.custom-content v2, mithnah.custom-duas v1) importable.
mithnah_add_core_module(content SOURCES custom_store.cpp LIBRARIES mithnah_storage)
