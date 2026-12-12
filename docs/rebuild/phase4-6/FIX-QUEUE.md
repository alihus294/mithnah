# Fix queue after phases 4-6 (collected while the work was running)

1. **Pairing opens in the constructor** (app/pairing/pairing_overlay.cpp, automated security review, medium, confirmed by reading). `PairingOverlay`'s
   constructor calls `applyGate(gate_.probe())`, which calls `backend()->open()` when no PIN is set. If the overlay manager then refuses the overlay,
   or it is destroyed without `aboutToClose()`, pairing stays open until the server's own ten-minute limit with nothing on screen.
   Fix: probe the gate and open pairing in `aboutToOpen()`; the destructor closes the backend if `opened_` is still true. Tests: refused overlay
   leaves the backend closed; destroyed overlay closes it.
2. **Windows: test_update_download fails** (CI run 48995473151). Reason not visible in that run; per-test log files were added to the CI for the next one.
