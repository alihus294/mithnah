# Step 0 and wave 1 rulings

I read the open-items sections of the three `wave1-*.md` reports, FIX-QUEUE items 3–5, and the launcher's build and splash code. No builds.

## Step 0

1. **W1 fix:** accepted as you did it.
2. **Foreign Qt plugins: the app ignores the environment. Owner: 7-INT commit 1 (`app/main.cpp`).**
   - Before `QApplication`, unset `QT_PLUGIN_PATH`, `QT_QPA_PLATFORM_PLUGIN_PATH`, `QT_QPA_PLATFORM`, `QT_QPA_FONTDIR`, `QT_STYLE_OVERRIDE` and the `QT_*SCALE*` / `QT_FONT_DPI` variables.
   - After it, set the library paths to the app's own `plugins` folder only.
   - Exception: the existing test-hook switch keeps `QT_QPA_PLATFORM` for offscreen runs.
   - No launcher change; the app can also be started directly, so the app is the right place.
   - CI keeps `QT_PLUGIN_PATH` set. The load trace must show every Qt DLL and plugin coming from the staged tree. Cold and warm numbers are re-measured after this lands; the current ones are void.
3. **Splash gate: not loosened; first split the measurement.**
   - The launcher is fully static with the image embedded, so I expect most of the cold time to be Windows re-reading its own DLLs after the full purge. That is unproven until measured.
   - **Control:** a minimal static Win32 exe that shows one window, run in the same purge legs, paired with each launcher run.
   - **Launcher timestamps:** process start, `wWinMain` entry, window created, painted — all in the timing file.
   - **Import audit:** anything beyond kernel32, user32, gdi32 and advapi32 is loaded after the first paint.
   - **New gates:**
     - launcher cold splash ≤ control cold + 300 ms, per pair;
     - `wWinMain` entry to painted ≤ 200 ms cold.
   - The absolute cold figure is reported, not gated.
   - **Why this holds for a weak PC with a hard disk:** the real cold case is logon, when Explorer has already loaded the Windows DLLs. The runner's purge evicts those too, which a real boot does not. Our own cost is the launcher file and its paint, and the two new gates measure exactly that.
   - If the differential fails, it comes back to me.
4. **PBKDF2:** 145 ms passes ruling 12; the iteration count stays. At 1106 ms under the cap, the check must not run on the UI thread. U1 confirms this for the shared PIN pad and moves it to a worker with a "checking" state if it does.
5. **`test_remote_flood`:** does not block wave 2. It blocks wave 3 (server wiring) until CR-1 explains the unanswered phone. A blocking save on the event loop is a defect, not a test problem.

## F7-B

6. **Item 1 confirmed:** restore `app\` first, then continue the apply only with a valid marker. Trials and rollbacks never wait for one.
7. **Item 2, full disk:** changed.
   - Before building, require free space of at least twice the package size; otherwise skip without counting.
   - At most one failure is counted per armed attempt, so "bad after three" means three separate quiet windows.
   - A hash or manifest mismatch marks the package bad at once.
8. **Item 3, firewall:** the installer's elevated step adds a second rule for `app.old\mithnah.exe`. Owner: P.
9. **Item 4, dead battery plus power loss inside the 10-minute window:** accepted, added to the residual-risk page.
10. **Item 5 minors:** all four accepted and documented in `launcher/README.md`. 6B already refuses the odd names; install paths are short.
11. **Item 6:** `test_settings_ui` and the `update.auto` row belong to U2.

## F7-A

12. **Item 1 / FIX-QUEUE 3, PIN write order:** I wait for CR-1. My current position is to keep the ruling; refusing the right PIN until a write succeeds is the correct fail-closed behaviour.
13. **Item 2, permanently unreadable last-good:** bounded, not accepted as is.
    - **Config:** after 60 s of failed retries, restore the daily backup and leave the unreadable file untouched. The wall must not stay without settings.
    - **Secrets:** stays Unavailable; the USB PIN reset recreates the store.
    - **Custom content:** read-only and empty with a friendly message until a restart finds it readable.
    - Owner: F7-A continued.
14. **Item 3:** accepted. Custom saves happen only on an operator's action.
15. **Item 4:** the mock wall follows decision 6. Owner: U1.
16. **Item 5:** old `.tmp` orphans in the old config folder are deleted after a successful import, like the `.corrupt` copies. Owner: F7-A continued.
17. **Item 6:** accepted.
18. **Item 7:** the settings import uses the same parser as the first-run import, so a string `schemaVersion` is accepted in both. Owner: U2.
19. **FIX-QUEUE 4, empty PIN:** U1 fixes the shell call, U2 the two in settings.

## P

20. **Item 1:** the three exemptions are approved. The data-loss test you added stays as a gate.
21. **Item 2, source offer:** put it to the owner, with one addition I recommend. Attach the exact Qt 5.15.2 source archive to every GitHub release next to the installer, and name that location in the text. The written offer then only backs up copies passed on by USB. This is my reading of the LGPL, not legal advice; the owner decides.
    - R-3 checks the tzdata "public domain" line and the 10-component Qt notice list against the primary sources.
22. **Item 3:** the stale comment in `app/library/content_paths.h` goes to U2.
23. **Item 4:** `mup_tool.py check` on the real staged tree becomes a step of the wave 4 acceptance job.
24. **Footprint:** report the installed size from the first run that reaches it. If it exceeds 45 MB, bring me the number; I do not raise the limit in advance.

## Wave 2

25. **Wave 1b first, small, two builders at most:**
    - **F7-A continued:** rulings 13 and 16.
    - **F7-B continued:** ruling 7 and the launcher part of ruling 3 (timestamps, import audit).
    - **P, light, on CI:** control exe and the new splash gates, ruling 8, ruling 23.
26. **Wave 2 split confirmed: 7-INT commit 1 plus U1.**
    - 7-INT commit 1 gains ruling 2.
    - U1 gains rulings 4, 15 and its part of 19.
    - U2 in wave 3 gains rulings 11, 18, 22 and its part of 19.
27. **CR-1 covers wave 1 and 1b together** if 1b lands before it finishes; otherwise CR-2 takes 1b.

Not verified by me: the claim that Explorer keeps those DLLs resident at logon is from general Windows knowledge, and the control measurement is what will confirm or refute it.
