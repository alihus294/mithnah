# Tests that read the committed golden fixtures (tests/golden/). Each work order appends its own delimited block; do not edit
# another order's block.

# >>> 2B core/time (tz-offsets.json, 76 zones)
mithnah_add_unit_test(test_time_tz_golden SOURCES tz_test.cpp TIMEOUT 300)
# <<< 2B core/time

# >>> 2C core/hijri (hijri-umalqura.json, hijri-civil.json: every day of 1356..1500 AH)
mithnah_add_unit_test(test_hijri_golden SOURCES hijri_test.cpp TIMEOUT 600)
# <<< 2C core/hijri
