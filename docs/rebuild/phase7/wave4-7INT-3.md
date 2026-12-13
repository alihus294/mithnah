7-INT commit 3 is finished and committed in four pieces, none pushed: 65a5cd6, bae83b6, f65be6d, 136af41.

**What changed**
- **65a5cd6, ruling 117/134:** at the Hijri month edge the phone gets a fixed Arabic reason (`"reason":"hijri_month_edge"`). The protocol schema and README changed in the same commit. This commit builds on its own.
- **bae83b6, update path:**
  - `app/integration/update_controller.*` and `update_ledger.*` cover check, download, stage, arming at most once per night at a quiet moment, then exit 75.
  - `last-result.txt` is deleted only after the counts are saved; `update.auto` is honoured; a base mismatch fetches the full package.
  - Three discards in a row, three interrupted builds, or three packages that fail their manifest stop that version: Failed with `update.needs_attention` (9127). "Check now" clears it.
  - Weekly restart is exit 76 in the same quiet window.
- **bae83b6, other rulings:** USB prompt and PIN reset through `UsbPinReset::run` (76/132); firewall gate and the button that runs the installer's own command (120/130/131); `--test-hooks` (128); and rulings 104, 105, 112 and 125.
- **f65be6d:**
  - The pairing file is now `test-pairing.json {code, host, port}`, as `tests/acceptance/contract.json` names it.
  - The USB watch starts at startup, so the PIN reset also works on a wall that is not healthy.
  - Background work answers safely after shutdown, and no exit 75/76 happens while a USB question or the firewall prompt is open.
  - The phone test has new rows: a staged update with auto off under the launcher, and the USB questions left open. In both, the update folder, the counts and the exits stay unchanged.
- **136af41, ruling 110:** `setRestoreIncomplete` is called when the wall is built and whenever settings close, plus a test that the two copies of the text are equal.

**Red, then green:** I broke each behaviour in a copy, and the matching tests failed, then passed on the real code:
- 104, 105, 117, 120 and 130.
- 116, both with and without the switch.
- The CR-1d three-discards rule.
- No PIN means no question.
- The settings gate closes after the reset.
- An unreadable secrets store asks too.
- A path with `%` gets no command.
- Ruling 110.

The 112 test passed from the start, because U1 had already removed the toggles.

**Checks**
- Full suite on a clean copy of 136af41: 123/123 passed.
- 65a5cd6 builds alone.
- `hygiene.sh`: OK.
- ASan on the integration, remote and process tests at f65be6d: 21/21 passed. I did not re-run ASan after the small 136af41 change.
- MinGW cross-compile: no compile errors (the link fails by design, as before).

**Cost, base vs new**
| Measure | Base | New |
|---|---|---|
| First paint, median | 86 ms | 85 ms |
| Resident memory | about 40.1 MB | about 42.0 MB |
| Idle CPU over 60 s | 100–170 ms | 100–160 ms |

**Open items for you**
1. `contract.json` also names `--test-clock-speed`, `--test-usb-dir`, `--test-update-feed` and `--test-update-pub`. Ruling 128 limits `--test-hooks` to two effects, so I did not add them, and those acceptance steps will show WAITS. The pairing file only appears while pairing is open, so the script has to open the pairing screen first.
2. Any real-exe run whose install record says declined or unconfirmed gets no phone server, even with `--test-hooks`. I added `firewall=ok` to `run_installed.py`; the acceptance and soak runners need the same.
3. Ruling 128's check is a unit test (`test_int_firewall`), not part of `hygiene.sh`.
4. The `AtStartup` arming trigger is never used.

**Not verified until Windows CI:** the UAC prompt and the firewall confirmation step, the real removable-drive list, and WinInet. No test runs `addFirewallRuleNow` for real.
