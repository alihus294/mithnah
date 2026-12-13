**Verdict: ACCEPTED at af3681a.** I found no blocker.

**Checked on a git archive of af3681a (host Python only)**
- tools/ci unit tests: 76 OK.
- tests/acceptance unit tests: 25 OK.
- `hygiene.sh` and its self-test: OK.
- The Unicode license text `tools/content/cldr/LICENSE` hashes to the pinned 743308f9.
- `countries-ar.json` has 256 names, and its source hash equals the pin in `cldr-sources.json`.
- I did not re-download GeoNames or CLDR. I did not run the C++ tests or the Windows steps.

**Launcher precise clock (638a752), `launcher/win/util.cpp:88-110`**
- The code looks up `GetSystemTimePreciseAsFileTime` in kernel32 at run time. Windows 7 does not have it, so the floor stays safe and it falls back to the coarse clock.
- The cast goes through `void*`, so there is no `-Wcast-function-type` warning (warnings are errors).
- The tolerance `1000000ULL` is 100 ms in 100 ns units, which is correct. A lag up to 100 ms returns 0. A larger one returns -1 (the PC clock was set back).
- The result only feeds the splash timing lines (`main.cpp:105`, `splash.cpp:31,72`). No decision depends on it.
- No unit test covers it, because the code is Windows-only. The CI start gate is its test.

**Region profiles and gates**
- `check_region_profile.py` checks the id pattern and that the file exists. It also checks that `CMakeCache` says the profile that was built. `release.yml` runs both checks and uses the same profile id for the notes and the build.
- The `linux-najaf` job reads the generated header's own `kRegionId`, `kRegionCityId` and point, not any city that appears in the places list. The exclusion list is exactly the three goldens that show the Al-Ahsa place, and the comment says why.
- Hygiene rule 6 covers `app/` and `core/`.

**Builders and licences**
- `build-region-places.py` refuses a zip whose SHA-256 differs from the pin. It also checks that `SA.txt` is the file inside that zip, and it fails loudly on two places closer than 500 m that are not marked distinct.
- `build-countries.py` pins the file hash and requires the licence copy to be byte-identical.
- The manifest, `stage-required.txt` and both notices are updated, and `app/licenses/Unicode-License-V3.txt` is staged.

**e2e jobs and acceptance script changes**
- The two e2e jobs are pinned by action SHA and by `package-lock`, and they keep their reports on failure.
- The feed-delta clock of ×1000 is acceptance-only. Its unit test bounds the 48 hours of simulated time to under 600 s.
- Bad-version now runs against the real tree, and a unit test pins that.
- `firewall=ok` is written only in the screens stage.
- Pairing by keys presses Esc three times first. That is harmless on the bare wall (`key_router.cpp:75-79`).

**Non-blocking**
1. The 20 of the 40 own Al-Ahsa village names marked `"proposed": true` are transliterations that no one has confirmed. Ruling 198 leaves their confirmation to the owner. They are not in `OWNER-HANDOVER.md` or `RESIDUAL-RISKS.md`, so they could ship unconfirmed. Add a handover row or a release check.
2. The GeoNames `SA.zip` is not committed and the file behind the URL changes, so the pin only lets you re-verify a copy you already hold. Keep the owner's copy, or record where it is.
3. `countries-ar.json --check` is not run in CI, because the CLDR files are not downloaded there.

**Not checked**
- The product C++ changes (place_confirm, phone location, update_controller log lines), except where noted above.
- The Windows installer steps and the Windows start gate.
- The Playwright specs themselves.
