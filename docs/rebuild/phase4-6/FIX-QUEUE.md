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
   Second review of the same code (on push) adds a variant: with a disk that refuses writes (for example full), a wrong guess cannot be saved, and a restart
   forgets it; the correct PIN is still granted. Same attacker position, same cost of one restart per guess. Two independent flags: put the choice to the director
   explicitly - keep the ruling, or write the failure before the check (one extra save on a correct PIN; measure it on the Windows runner first).
4. **Empty PIN used to fetch a message** (app/settings/pin_flow.cpp:27 and app/settings/pin_gate.cpp:43, found while checking item 3). Same defect as the known one in
   app/shell/quit_dialog.cpp:35: `authorize(QString())` in the unavailable mode can be counted as a wrong attempt if the store becomes readable in between. Fix all three
   with a call that never reaches `attempt()` (U1 for the shell, U2 for settings).
5. **`test_remote_flood` on Windows: possible regression, not diagnosed** (CI 49018283652, d8e2ef8; green in 49010324678, 72d6f98).
   Before: 2/2 runs, 6.9 s, 3965 connections accepted in total. Now: run 1 of 2 failed, 88.8 s, 63255 accepted. In the failed run 36 auth and 32 garbage clients never
   got in, and the **already connected phone got no answer within its 10 s socket timeout** after 7 answers. The other tests of that run were only about 1.1-1.5x slower.
   What changed in the server's path in between: 144f13d (storage retries, PIN gate) and 3046cc3 (accept-error resume, eviction, no expiry). No cause is proven. Two things to
   separate: (a) the test's own cliff - the clock stops advancing after 10 steps, so on a slow start the IP back-offs never expire and clients knock up to 400 times; (b) a server
   that is really slow or blocked (blocking saves on the event loop, the 0 ms accept-resume path on Windows). The unanswered phone must be explained before this is called a test defect.
   Update: failed again in CI 49023283391 (daf1780), same signature, again in run 1: 93619 accepted, phone unanswered, 103 s. Windows history: pass 72d6f98, then fail d8e2ef8, pass
   e3f2088, fail daf1780. The accepted count is higher than the clients can have tried (at most 400 knocks each), which points at the accept path of 3046cc3. Treated as a product
   defect until disproved; it also blocks every later Windows step, because ctest runs first.
   **Settled by CR-1 (docs/rebuild/phase7/CR-1.md, B1):** not a wave 1 regression and no phantom connections; my reading of the count was wrong. A server defect older than wave 1:
   the accept loop never returns while clients keep connecting, so the whole event loop stops. Plus a cliff in the test (400 tries at a fixed 20 ms). Both get fixed in wave 1b.
