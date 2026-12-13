## Ruling 132: committed as `cd53e48` (not pushed)

**API:**
- `security::UsbPinReset::run(SecretsStore&)` → `common::Status`, in `core/security/usb_pin_reset.h`.
- It calls the private `SecretsStore::resetPinFromUsb()`.
- New in storage: `DurableFiles::removeCopies(path, withMain)`.

**Behaviour:**
- **Usable store:** PIN and attempt log are dropped, phones kept, and last-good is rewritten with that state. A last-good that can't be replaced is removed.
- **Unusable store:** last-good is removed first, then main.
- Either way it ends in `load()`.

**Phone guarantee:** the member is private and a `static_assert` keeps it so. Code holding a `SecretsStore&`, like the phone server, can't call it. A test fails if anything under `remote/` names the reset.

**Checks:**
- Power cuts after every step, in five setups: every disk state reads as the old state or the reset state, and each setup saw both.
- 10 of 10 mutants caught; full suite 120/120; ASan clean on 8 tests.

**Limit:** if last-good can be neither replaced nor removed, it keeps the old PIN. This is logged, and main holds the reset.
