Wave 4 (ruling 115) is committed and nothing is pushed. Commits: 0052c26, 058f734, d5e89bb, ee5b131.

What changed:
- Ruling 124: `tools/ci/ctest-tz.sh` reads `CTEST_UTC_ONLY=<regex>` and leaves those tests out of the non-UTC passes. The linux-asan job sets it for `test_int_config_guard|test_int_remote`. The Release job still runs them in all three zones. Self-test: `tools/ci/test/ctest_tz.tests.sh`, 6 checks pass.
- `tests/acceptance/acceptance.py` has 12 stages:
  - install
  - mup-check (ruling 23)
  - ten-minutes, with the phone paired by code from the pairing file (ruling 116)
  - city-weak (ruling 126), using the new `tools/ci/capped-run.ps1`
  - kill-hang
  - mid-apply, with kills at the build, swap and trial points
  - unarmed
  - bad-version
  - usb-full
  - feed-delta
  - no-firewall (ruling 120)
  - screens
- Switch names live in `tests/acceptance/contract.json`. Stages that need commit 3 end as WAITS FOR COMMIT 3. Stages the machine cannot run end as NOT RUN HERE. Neither is a pass: both show as a warning and a summary row, and `--require-all` makes both fail.
- `tests/acceptance/e2e-app/` is a Playwright spec plus runner for the real app on Linux. It exits 3 and warns until the test switch exists.
- `tests/soak/soak_a.py`, `soak_b.py`, a README and `.github/workflows/soak.yml`. A soak starts by pushing `tests/soak/request-*.txt`, because `workflow_dispatch` only works from the default branch. Soak B writes one CSV line per minute.
- ci.yml:
  - new `acceptance` job with one step per stage
  - new `e2e-app` job
  - an `acceptance-tools` artifact from the windows job
  - `ACCEPTANCE_REQUIRE_ALL` is `'0'` for now: flip it to `'1'` once commit 3 lands.

Checks run:
- unittest: tests/acceptance 9 and tools/ci/test 55, all pass.
- All `tools/ci/**/*.ps1` parse, ci.yml and soak.yml parse as YAML, py_compile passes, and the ctest-tz stub test passes.
- Under Wine with stand-in trees: unarmed, bad-version, mid-apply (all three kill points) and ten-minutes pass, and the hang leg of kill-hang passes. `soak_a.py` and the e2e runner exit 3 as intended.
- The Wine runs showed a killed process reads as exit code 0 (a clean quit), so the kill leg only runs on real Windows.

Not run here:
- Everything Windows-only. That covers install, mup-check on the real staged tree, splash and healthy, the city-weak cap and its UI-thread blockage figure, no-firewall, screenshots and the Windows kill leg.
- Everything that needs commit 3: pairing, the phone checks, USB and feed updates, and the app-side "not staged again" part of bad-version.
- Playwright against the real app, soak A and soak B.

Unrelated to my work: `tests/integration/app/run_installed.py` shows as modified in git, but I did not touch it this session.
