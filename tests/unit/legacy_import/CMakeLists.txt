# Unit tests of core/legacy_import (work order 3C). Fixtures: tests/fixtures/legacy/ (see gen-inputs.py, oracle.js).
mithnah_add_unit_test(test_legacy_import_js_value)
mithnah_add_unit_test(test_legacy_import_golden TIMEOUT 300)
mithnah_add_unit_test(test_legacy_import_first_run)
mithnah_add_unit_test(test_legacy_import_config_v3)  # the mapped config through 3A's schema (core/config)
