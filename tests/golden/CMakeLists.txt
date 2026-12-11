# Tests that read the committed golden fixtures (tests/golden/). Each work order appends its own delimited block; do not edit
# another order's block.

# >>> 2B core/time (tz-offsets.json, 76 zones)
mithnah_add_unit_test(test_time_tz_golden SOURCES tz_test.cpp TIMEOUT 300)
# <<< 2B core/time

# >>> 2C core/hijri (hijri-umalqura.json, hijri-civil.json: every day of 1356..1500 AH)
mithnah_add_unit_test(test_hijri_golden SOURCES hijri_test.cpp TIMEOUT 600)
# <<< 2C core/hijri

# >>> 2A core/prayer (prayer-<Method>.json.gz both roundings + legacy-*.json, zero tolerance; gzip_reader.cpp = test-only inflate,
#     the build images have no zlib; ASan+UBSan Debug run measured ~53 s on 4 cores)
mithnah_add_unit_test(test_prayer_golden SOURCES prayer_test.cpp gzip_reader.cpp TIMEOUT 600)
# <<< 2A core/prayer
