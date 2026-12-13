# mithnah_security (work order 3B): PBKDF2-HMAC-SHA256 on QtCore, settings PIN, persistent attempt limiter, paired-device tokens,
# and secrets.json (the one file that holds the PIN hash and the device-token hashes), written through core/storage.
mithnah_add_core_module(security
  SOURCES pbkdf2.cpp random_source.cpp pin.cpp rate_limit.cpp device_tokens.cpp secrets_store.cpp pin_worker.cpp
  LIBRARIES mithnah_storage)
