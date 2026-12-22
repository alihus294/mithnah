# Soak runs

Two long runs from the "Done" table of `docs/rebuild/PHASE7-ORDERS.md`. Neither is part of `ci.yml`.

| | what | how long | passes when |
|---|---|---|---|
| A | the real app (Xvfb) on the ACCEPTANCE build, on an accelerated clock (`soak_a.py`) | 2 simulated years (about 21 minutes at the default speed) | the app lives through the span, its own clock moved by the span, resident memory grew by at most 10 MB |
| B | the **installed, shipped** product on Windows (`soak_b.py`), a scripted phone sends commands and drives a slideshow | 5 real hours | after the first 30 minutes the working set grew by at most 5 MB, GDI and USER handle counts by at most 5, `launcher.log` shows one start, 0 kills, 0 restarts, every phone command answered |

`soak_b.py` writes one line per minute to `soak-b.csv` as it runs, so a run that is cut off still leaves its curve.

## What they need from the app (7-INT commit 3)

Both use the app's test switches, whose names are in one place, `tests/acceptance/contract.json`:

* soak A: `--test-hooks` and `--test-clock-speed <n>`;
* soak B: `--test-hooks` (the app writes its pairing code and port to `test-pairing.json` in its data folder; the phone pairs by that code).

The scripts look into the exe for those names. Without them: soak A prints `WAITS FOR COMMIT 3` and exits 3 (the workflow step fails: nothing was proven);
soak B measures the installed product alone (memory, handles, restarts) and prints `WAITS ... the scripted phone commands`, and its summary says so.
That is not a pass of the Done row.

## Which build, and the firewall record (rulings 135, 136)

Soak A needs `--test-clock-speed`, which exists only in the **acceptance build** (the same SHA, CMake option `MITHNAH_ACCEPTANCE_BUILD=ON`); the
workflow builds that. Soak B runs on the **shipped** installer. Both write `firewall=ok` into the install record (soak B into `install-info.ini`
beside `launcher.exe`; on Linux a missing record counts as the rule under `--test-hooks`) and open the pairing screen first, because 7-INT writes
`test-pairing.json` only while it is open (soak A with `xdotool` under Xvfb, soak B with mouse clicks on the real desktop).

## Starting one

`workflow_dispatch` only works for workflows on the default branch, so on `rebuild` a soak is started by pushing a request file:

```
tests/soak/request-<anything>.txt
which=both        # a, b or both
hours=5           # soak B length, 0.1 to 5.5 (one job is limited to 345 minutes)
run=              # ci run id whose mithnah-installer artifact soak B installs; it must be a ci run of THIS commit (ruling 165), green or still running (ruling 877), empty = the one for this commit
```

Delete the file afterwards (a later push that changes it starts another run). Evidence: artifacts `soak-a` and `soak-b` (CSV, JSON, logs).

## Locally

```
xvfb-run -a python3 tests/soak/soak_a.py --app build/app/mithnah --out out-soak --years 0.01 --speed 5000   # quick shape check
python tests/soak/soak_b.py --installer Mithnah-setup.exe --out out-soak --hours 0.2 --baseline-minutes 3                     # Windows only
```
