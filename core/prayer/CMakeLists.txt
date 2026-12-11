# core/prayer: line-faithful port of adhan-js 4.4.3 (astronomical, solar_time, adhan_port, qibla) + the old app's calculator
# semantics (methods, regions, prayer_service). Trigonometry goes through the vendored fdlibm (core/third_party/fdlibm), never <cmath>.
mithnah_add_core_module(prayer
  SOURCES astronomical.cpp solar_time.cpp adhan_port.cpp methods.cpp regions.cpp qibla.cpp prayer_service.cpp
  LIBRARIES fdlibm)
