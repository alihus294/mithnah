# mithnah_common: shared value types (CivilDate, UtcMs), Result<T> and the injectable Clock. Every other core module links it.
add_library(mithnah_common STATIC civil_date.cpp clock.cpp)
# core/ is the include root of all core modules: #include "common/civil_date.h", #include "prayer/...".
target_include_directories(mithnah_common PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(mithnah_common PUBLIC Qt5::Core)
mithnah_target_defaults(mithnah_common)
