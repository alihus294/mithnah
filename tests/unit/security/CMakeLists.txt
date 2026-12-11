# Unit tests of core/security (work order 3B).
mithnah_add_unit_test(test_security_pbkdf2 TIMEOUT 300)   # RFC 7914 vectors, 120k-iteration timing (slow under ASan)
mithnah_add_unit_test(test_security_pin TIMEOUT 120)
mithnah_add_unit_test(test_security_rate_limit)
mithnah_add_unit_test(test_security_device_tokens)
mithnah_add_unit_test(test_security_secrets_store TIMEOUT 300)
mithnah_add_unit_test(test_security_no_leak TIMEOUT 120)
