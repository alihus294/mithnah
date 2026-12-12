# Fix queue after phases 4-6 (collected while the work was running)

1. **Pairing opens in the constructor** (app/pairing/pairing_overlay.cpp, automated security review, medium, confirmed by reading). `PairingOverlay`'s
   constructor calls `applyGate(gate_.probe())`, which calls `backend()->open()` when no PIN is set. If the overlay manager then refuses the overlay,
   or it is destroyed without `aboutToClose()`, pairing stays open until the server's own ten-minute limit with nothing on screen.
   Fix: probe the gate and open pairing in `aboutToOpen()`; the destructor closes the backend if `opened_` is still true. Tests: refused overlay
   leaves the backend closed; destroyed overlay closes it.
2. **Windows test failures of CI run 48999121258 - done, all three were test defects.** test_update_download reused the first transport's files in the
   second transport's run; test_app_runtime compared raw CRLF text; test_remote_server was fixed by 5A in fcbc8a9.
3. **PIN failure is saved after the check, not before** (core/security/secrets_store.cpp `attempt`, automated security review, medium). True as described: someone
   who kills the app between a wrong PIN and its save gets an uncounted guess. It follows the director's ruling "a correct PIN writes nothing; a wrong one saves once".
   **Accepted for now:** the PIN is never reachable over the network, so the attacker sits at the PC, where each guess costs a process kill or a restart, and where
   the same person can delete `secrets.json` or (decision 1) clear the PIN with a USB stick. CR-1 was asked to test this path; the director confirms or reverses it
   with CR-1's result.
4. **Empty PIN used to fetch a message** (app/settings/pin_flow.cpp:27 and app/settings/pin_gate.cpp:43, found while checking item 3). Same defect as the known one in
   app/shell/quit_dialog.cpp:35: `authorize(QString())` in the unavailable mode can be counted as a wrong attempt if the store becomes readable in between. Fix all three
   with a call that never reaches `attempt()` (U1 for the shell, U2 for settings).
