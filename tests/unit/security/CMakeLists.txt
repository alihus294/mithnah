# Unit tests of core/security (work order 3B).
mithnah_add_unit_test(test_security_pbkdf2 TIMEOUT 300)   # RFC 7914 vectors, 120k-iteration timing (slow under ASan)
mithnah_add_unit_test(test_security_pin TIMEOUT 120)
mithnah_add_unit_test(test_security_rate_limit)
mithnah_add_unit_test(test_security_device_tokens)
mithnah_add_unit_test(test_security_secrets_store TIMEOUT 300)
# the same matrix through beginPinCheck / pinMatches / finishPinCheck instead of authorize()
mithnah_add_unit_test(test_security_secrets_store_two_step SOURCES test_security_secrets_store.cpp TIMEOUT 300)
target_compile_definitions(test_security_secrets_store_two_step PRIVATE MITHNAH_TWO_STEP_PIN_CHECK)
mithnah_add_unit_test(test_security_pin_check)
mithnah_add_unit_test(test_security_no_leak TIMEOUT 120)
mithnah_add_unit_test(test_security_pin_worker TIMEOUT 120)   # ruling 108: the app's PIN work on a worker thread
mithnah_add_unit_test(test_security_usb_reset TIMEOUT 300)   # rulings 76 and 132: the forgotten-PIN reset, with power cuts
