# mithnah_time: TZif reader (RFC 8536) + POSIX footer rules, zone conversions, and the application time source (work order 2B).
mithnah_add_core_module(time SOURCES posix_tz.cpp tzif_reader.cpp zone.cpp time_source.cpp)
