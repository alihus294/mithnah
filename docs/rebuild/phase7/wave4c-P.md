Rulings 135-137 are done in three local commits (596db9b, 43bcd3d, 5064a92). Nothing is pushed. Nothing Windows-only has run.

(a) New tools/ci/check_acceptance_build.py has four subcommands.
- `compare`: the two staged trees have identical file lists and only app/mithnah.exe differs.
- `scan --absent`: none of the four switch names and none of the 7 test keys, in raw, hex and UTF-16 forms.
- `scan --present`: all four switch names are in the acceptance exe.
- `cache`: MITHNAH_ACCEPTANCE_BUILD is not ON in a CMakeCache.txt.
ci.yml windows job builds build-acc with -DMITHNAH_ACCEPTANCE_BUILD=ON, stages it, runs the checks, and uploads the exe as artifact `acceptance-exe`. I raised that job's timeout from 80 to 95 minutes for the second build.

(b) and (c) release.yml fails if the option is ON in the cache and scans stage/app/mithnah.exe with `scan --absent` before packaging.

(d) contract.json has a `builds` map and a per-switch `build` field. acceptance.py takes `--acceptance-exe`. The USB, feed, bad-version, mid-apply and unarmed stages run on a copy of the installed tree with only mithnah.exe swapped. Without the exe those stages skip, and `--require-all` fails them. soak.yml builds soak A with the option on.

(e) One line added to the Done table in PHASE7-ORDERS.md.

Ruling 136: install_info.py writes firewall=ok in the stages that need the server and in soak B. The no-firewall stage uses firewall=skipped, the shipped exe and no test switch, and asserts no listener plus no dialog.

Pairing: the stages open the pairing screen first (menu button, then the "إقران الجوال" row, using 1024x576 and a coordinate fallback) and then read test-pairing.json. Linux soak A and e2e-app use xdotool under Xvfb.

Checks:
- tests/acceptance: 16 tests OK.
- tools/ci/test: 64 tests OK, including 9 new ones.
- PowerShell parse: 0 failures.
- YAML for ci, release and soak: ok.
- Wine logic runs of unarmed, mid-apply, bad-version and kill-hang, with and without --acceptance-exe: pass (bad-version still waits on 7-INT).
- Mutation scans fail as expected.

Not run: the real menu click sequence and window geometry, the acceptance CMake build, and both Linux xdotool runs.

7-INT must declare MITHNAH_ACCEPTANCE_BUILD; I did not touch CMake.
