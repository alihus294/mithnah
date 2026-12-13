## Rulings 108 and 109: committed, hygiene patch ready

**Commits** (on `rebuild`, not pushed):
- **`97dea86`, ruling 108:**
  - New store halves: `SecretsStore::beginSetPin(newPin)`, `beginClearPin()`, `commitPin(job, currentMatched, newHash)` and `commitClearPin(job, currentMatched)`.
  - The worker calls the pure `makePinHash(pin, salt, iterations)`; begin draws the salt.
  - A stale job gets `TryAgain`, as in ruling 67, and checks and changes share the one place. `setPin`/`clearPin` now run the same halves.
  - `security::PinWorker` (`core/security/pin_worker.h`) offers `checkPin`, `changePin`, `removePin` and `cancel`; done always arrives on the UI thread.
- **`feae6a9`, ruling 109:** `isLegacyExport` reads `schemaVersion` as `Number(v) || 0`, like stage 1, so `"1"` and `"2"` pass. Tested on the real `schema-string` fixture. U2's workaround can go.

**Checks:** 16 of 16 mutants caught, the unmodified code passes. Full suite 118/118, ASan clean on 11 PIN and legacy tests. One mutant survived but cannot change behaviour (`PinWorker`'s id guard after `cancel()`).

**Hygiene patch:** `/tmp/claude-1000/s/303728979244/scratchpad/f7a-hygiene-108.patch`. No ref, applies cleanly to `feae6a9`, self-test passes. It flags on today's HEAD:
- `app/settings/pin_flow.cpp`: lines 61, 90, 113
- `app/settings/pin_gate.cpp`: lines 88, 93
- `app/shell/pin_check.cpp`: lines 50, 63, 110
- `app/pairing/pairing_overlay.cpp`: line 84
