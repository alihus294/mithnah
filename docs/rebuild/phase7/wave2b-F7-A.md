**All five parts are DONE in core, in two local commits (not pushed). One new conflict with 292ebc2 needs your decision (open item 1).**

| Part | Status | Behaviour |
|---|---|---|
| 1, ruling 45 | DONE | After 60 s of retries the defaults become writable and health is Defaults. Unreadable backups stay byte-identical for that run. |
| 2, ruling 60 | DONE | Saves succeed with a stuck last-good, health stays Normal, and `lastGoodIssue()` reports it. Tested over three starts. |
| 3, ruling 61 | DONE | Main and last-good both missing restores the newest usable backup. If all backups are damaged: defaults, not a first run. |
| 4, ruling 62 | DONE (comment only) | Polling is not made safe: core has only a wall clock. |
| 5, ruling 67 | DONE | Split PIN check. |

**What protects the user while last-good is stuck**
- **Settings:** today's backup is rewritten after every save. If that write also fails, it is only logged.
- **Custom content:** same save fix, but it has no backups, so main is the only current copy.
- **Secrets:** deliberately still refuse to save (fail closed). They have no backups; both files missing means "never used". The reason is in the header.

**Commits**
- `73492b9`: part 5 (core/security, core/errors, their tests).
- `3513571`: parts 1-4 (core/config, core/storage, `custom_store.*`, a comment in `secrets_store.h`, their tests).

**App side** (`/home/ali/work/mithnah/core/security/secrets_store.h`, `pin.h`)
```cpp
struct PinCheckJob { PinHash hash; std::shared_ptr<const int> ticket; };
struct PinCheckStart { std::optional<PinResult> immediate; std::optional<PinCheckJob> job; }; // exactly one set
PinCheckStart SecretsStore::beginPinCheck();
bool pinMatches(const QString& pin, const PinHash& stored);   // pure, worker thread
PinResult SecretsStore::finishPinCheck(const PinCheckJob& job, bool matched);
std::string SecretsStore::unavailableCode() const;            // "" when usable
QString ConfigStore::lastGoodIssue() const;   // also on CustomStore
```
1. Main thread: `beginPinCheck()`. If `immediate` is set, use it.
2. Worker: `pinMatches(pin, copy of job->hash)`.
3. Main thread, by queued signal: `finishPinCheck(*job, ok)`.

New outcomes: `TryAgain` (7014, stale) and `Busy` (7015). Dropping every copy of the job frees the place; a job kept for 60 s is taken over.

**Evidence**
- **Full Release suite, 292ebc2 plus my files:** `100% tests passed, 0 tests failed out of 113`. Only docs and `tools/ci` changed between that base and my commit.
- **Earlier full run, on 73492b9:** 112/113. `int_build_time` failed because my copy came from `git archive`; 292ebc2 fixed that test.
- **ASan, 17 touched tests, on 73492b9:** `100% tests passed, 0 tests failed out of 17`, no sanitizer reports. I then strengthened one secrets test; it passes in Release and ASan.
- **Red evidence:** I removed each behaviour in turn (27 distinct mutants) and a test failed every time. Three needed a second run: two did not compile at first, and "secrets would skip" was missed until I strengthened its test.

**Not run:** Windows/MinGW CI, the three time zones, real antivirus or ACL locks (faults are injected in memory).

**Open items for the director**
1. **Conflict with 292ebc2.** It treats `RestoredFromBackup` and `ResetToDefaults` as not healthy for the whole run.
   - After a restore whose write succeeds, the next start is normal (tested).
   - After the ruling 45 give-up, nothing is written until someone changes a setting. From the code, every restart therefore repeats the 60 s wait and is never healthy, and an update on trial rolls back.
   - Decide: write the defaults at give-up, or let health accept this state. I did not run it under the launcher.
2. **Silent stale restore.** If last-good is readable but not replaceable and main is damaged later, the next start restores the old last-good with health Normal, although today's backup is newer. Recording the stale copy's hash in the backup would close it.
3. **Secrets with a permanently stuck last-good.** After one wrong guess, every PIN is refused until a save works or the app restarts. PIN change and revoke fail. The USB reset must be able to replace or delete last-good, and must end in `load()`.
4. **Other stores still refuse to save with a stuck last-good:** `core/session/session_store.cpp`, `core/time/file_time_store.cpp`, `app/library/ui_prefs.cpp`. Not my files.
5. **Onboarding** is offered only at start, so nothing opens after the 60 s give-up.
6. **App wiring:** show both `lastGoodIssue()` values in diagnostics; `app/shell/secrets_status.cpp` can use `unavailableCode()`.
7. **Beyond the literal ruling 60:** settings also save when main is damaged mid-run while last-good is stuck, because memory holds the newest copy. Please confirm.

**Process slip:** I once started two containers together. I stopped the second, which was mine, after about 10 s.
