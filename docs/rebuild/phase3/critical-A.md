## Critical review A: F2-core, 3-0 storage, 3A ConfigStore (HEAD 53b0d75, read-only)

**Verdict:** I found nothing that blocks a merge. One storage issue (B1) should go to the director to decide whether it blocks. Linux suites are green under Release and ASan+UBSan in all three time zones. **Windows is fully unverified:** the branch is `ahead 17` of origin, and the latest Windows CI run on `rebuild` (48868597018, 2026-12-11) predates every commit reviewed here.

### Status per check
| Check | Result |
|---|---|
| Release build plus ctest, TZ=UTC, Asia/Baghdad, America/New_York (clean `git archive HEAD`) | PASS: "100% tests passed, 0 tests failed out of 42" in each zone |
| ASan+UBSan Debug plus the same three zones | PASS: "100% tests passed, 0 tests failed out of 42" in each zone |
| Prayer golden, re-counted | PASS. Independent Node count of the 15 fixtures: 74 cities x 156 dates, 2,770,560 cells = 184,704 per method. The test logs `compared=184704 mismatches=0` for all 15 methods; layer 2 `compared=132118 mismatches=0` |
| No unavailable day at or below 65° | PASS: `fixture-date places=62 dense places=21 dense days=1096 computed=980640 unavailable=0`. The fixture has 73 cities at or below 65°, 11 of them at 45–65°. 62 + 11 + 10 extra places = 21 dense places; the arithmetic checks out |
| Tromso still flagged | PASS: `polar_latitude=2184 out_of_order=8 invalid_result=51 computed=97` (2184 = 14 x 156; 8 + 51 + 97 = 156) |
| nm check (Linux ELF) | PASS: "core/prayer imports 81 symbols, none from libm; fdlibm exports 18, all mithnah_fdlibm_*". prayer's only outside imports are integer civil-date functions. MinGW COFF not checked |
| Suppression per README 4.3 | PASS (read `time_source.cpp:107-160` and the tests `declineSuppressesEveryLargeProposalForTenMinutes` and `unansweredProposalTimesOutIntoTheQuietWindow`). Any time is suppressed, from any device (there is no device argument at all); a timeout counts from receipt + 60 s; both window edges are tested; acknowledge ends the window |
| Wall text | PASS: `files=181 accepted=16 refused=56 other-invalid=11`; the C++ test sweeps 0..0x10FFFF. I ran 38 probes of my own against the schema pattern (Node 24), with results below |
| 3-0 power cut | PASS (Linux model): every scenario `violations=0`; all 3 negative controls fire |
| 3A power cut | PASS: update, new-day, first-run, undo and migrate all `violations=0` |
| Catalogue and hygiene | PASS: 8 `config.*` and 7 `storage.*` codes in `messages_ar.cpp`; "hygiene OK" |
| Red-then-green mutations | NOT RE-RUN by me, including the two 3A breakages its author did not re-run |
| Windows (compile, `test_storage_platform`, nm on COFF, `jsMathMatchesIeee`) | NOT RUN, no CI exists yet |

### Claims
- **F2:** golden counts, the ≤65° test, Tromso flags, the Linux nm result, suppression and the C++ test reading the example files: **CONFIRMED**. MinGW nm and the msvcrt oracle: **UNCERTAIN**. Ruling 4 partial (fdlibm's own `e_fmod.c` not vendored): **CONFIRMED** as the worker reported it.
- **3-0:**
  - Linux durability ordering (temp, then fsync, close, rename, then directory fsync; last-good refreshed before main; corrupt main copied aside before it is replaced): **CONFIRMED** by reading `atomic_file.cpp` and the test runs.
  - "Windows: MOVEFILE_WRITE_THROUGH makes the rename durable on return": **UNCERTAIN**. Microsoft documents that flag's guarantee for the copy-and-delete move. `win_file_ops.cpp:112` makes `syncDir` a no-op on that assumption. `MemoryFileOps` tests the algorithm, not `MoveFileExW`. Atomicity (old or new) still holds through the NTFS log; at risk is only "a save reported as successful survives a power cut".
- **3A:**
  - **CONFIRMED:**
    - bounds (`schema.cpp:76-80`, 30-41, 377-416);
    - (0,0) rejected, including -0.0;
    - unknown keys dropped;
    - a newer schema gives KeepUntouched and the read-only state, with no backup or migration;
    - undo excludes onboarding and kioskLock, coalesces within 2 s, drops entries that return to their start, is recorded only after the save, and is sealed after undo;
    - 7 content-chosen daily backups plus a pre-migration backup written before the migrated file;
    - the signal fires only after a successful non-empty save;
    - no PIN hash or token in the schema; `settingsPinHash` is dropped and a test pins that (`test_config_schema.cpp:164-168`).

### Defects
**B1 (important; storage design gap, director to decide whether it blocks).** A non-transient read error on main falls back to stale last-good, and the next save then loses the newer main's changes.
- `file_ops.cpp:23` sends every unlisted Win32 code to `kErrIo`. That includes resource errors a weak PC can hit: 8 NOT_ENOUGH_MEMORY, 1450 NO_SYSTEM_RESOURCES, 4 TOO_MANY_OPEN_FILES, 170 BUSY, 21 NOT_READY.
- `atomic_file.cpp:126-139` then returns last-good as a success.
- `config_store.cpp:123` makes the state RestoredFromLastGood, which accepts changes.
- On the next save, `atomic_file.cpp:176-180` sees the newer main readable again and copies it into last-good. Then line 198 replaces main with a config built from the stale copy.
- The newer settings (for example a corrected location) now survive only in last-good, and the save after that overwrites them.
- `unreadableMainUsesLastGood` (`test_storage_durable.cpp:240`) pins the fallback as intended. This contradicts the spirit of the director's verdict that a transient read error is never treated as corruption.
- Fix options: classify resource codes as transient; or make RestoredFromLastGood-after-I/O-error read-only until a reload reads main.

**B2 (non-blocking).** `file_ops.cpp:15` classifies ERROR_ACCESS_DENIED as transient.
- A config.json with the read-only attribute (for example copied from a CD or USB backup) or a foreign ACL fails every save forever, reported as "transient".
- If the read itself is denied, load is Unavailable forever and last-good is never tried.

**N1.** `check_no_libm.cmake:41` strips only leading underscores, so dllimport references (`__imp__fmod`) would pass unseen on MinGW. This is unmeasured, but a one-line fix.

**N2.** Unavailable (`config_store.cpp:57,87`) keeps `defaultConfig()` (Najaf) in memory after a lock that lasts past the ~750 ms of retries at boot, and nothing in `core/config` calls `load()` again. The app layer must not show prayer times from it.

**N3.** `backups.cpp:94-98` treats a transient read of a daily slot as an empty slot, so the slot can be overwritten. That write would usually fail on the same lock, so the risk is low.

**N4.** Daily backups are taken after the day's first change (`config_store.cpp:198-201`). A 24/7 kiosk that never restarts backs up only on commits, so a backup never holds the state before a bad change.

**N5.** `replaceAll` with no difference still clears the undo stack (`config_store.cpp:187` together with line 214).

**N6.** When the file's location is broken, `parseConfig` silently loads Najaf coordinates and keeps `onboardingCompleted=true` (`schema.cpp:198-202`). The only trace is in `issues`, so the UI needs to surface it.

**N7.** `readAll` reads the whole file before the 1 MB check, in a 32-bit process.

**N8 (POSIX only).** If the directory fsync fails after the rename, the save is reported as failed while main already holds the new bytes, so memory and disk diverge.

**N9 (wall text vs ruling 13, from my probes).**
- Accepted:
  - every Zs space (U+3000, U+2000, U+1680), although the ruling says "plain spaces";
  - invisible marks (U+FE0F, U+17B4);
  - a name made only of tatweel;
  - 50 stacked combining marks;
  - Unicode 14–17 code points (U+0897) that Qt 5.15 (Unicode 13) and Windows 7 fonts cannot render.
- Refused as intended: U+061C, U+06DD, U+0600, soft hyphen, BOM, ZWSP, LRM/RLO, tab, U+2028, U+3164, U+2800, U+2062, U+FFF9, U+206A, U+180E, PUA, noncharacters, lone surrogates, and an emoji alone (no letter).

**N10.** The 3-0 memory model makes each directory either fully durable or fully volatile. It never models Windows, where `syncDir` is a no-op and renames pile up unsynced.

### Files written
None in the repo. Scratch files: `/tmp/claude-1000/s/303728979244/scratchpad/revA/build.log`, `/tmp/claude-1000/s/303728979244/scratchpad/revA/probe.mjs`, `/tmp/claude-1000/s/303728979244/scratchpad/revA/rel/` (Release build), `/tmp/claude-1000/s/303728979244/scratchpad/revA/src/` (HEAD export).

### What I did not check
- Anything on Windows or MinGW.
- Win7 semantics of `MoveFileExW` and of `FlushFileBuffers` on directories.
- The mutation red-then-green runs.
- A dense latitude sweep at 60–65° beyond the listed places.
- The Fairbanks isha-before-maghrib case and the Tórshavn non-reproduction.
- Hijri 1300–1700 AH and the "upcoming past 2077" claim (ruling 8).
- Reconciling the 181 example files against the 16 + 56 + 11 = 83 counted.
- The C++ result on my 38 probe strings (I ran them only through the JS regex; the C++ sweep covers single code points).
- 3B, 3C and 3D code.
- validate.mjs under Node 18.