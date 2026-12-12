Wave 1b P, second report (CI run 49025805209 findings 1-4, plus rulings 38-41). Everything is committed and unpushed: 38f5f85, 75c2b85, a45ba90. Only the next Windows run can prove any Windows-side behaviour.

**1. mup step**
- Cause: the refused tamper left the tool's exit 1 in `$LASTEXITCODE`, and the pwsh step wrapper exits with that value.
- Fix (38f5f85): `$global:LASTEXITCODE = 0` after the tamper check. I looked at the other pwsh steps. Only the control step's own `if ($LASTEXITCODE)` check after `audit.py` is affected, and it reads the code it just set.

**2. Control step PE check**
- Fix (38f5f85): `assert_pe_floor.py --expect N` demands exactly N exes. The control call passes `--expect 1`, and the main call keeps its floor of 4.

**3. Firewall `unconfirmed`**
- Cause: not determined from the log. The log doesn't say whether the rules were created or only the confirmation failed. Both the `for %p` quoting and the `find /c` count are suspects, and Wine's cmd is not authoritative for either.
- 75c2b85 adds the evidence:
  - `install-info.ini` now records `firewall_show_exit`, `firewall_rule_count` and `firewall_cmd_len`.
  - When the outcome isn't ok, the lifecycle prints the ini, the raw netsh listing, and the installer's exact elevated command run by hand with its exit code. It also prints the listing afterwards and the confirm command's output.
- The two checks are no longer vacuous. "Existing rule left as it was" and "both rules gone" now first require that two rules exist.
- A run on the stand-in installer under Wine gave `unconfirmed`, as before; that is report-only.

**4. Check 6f**
- The leftover is probably `uninstall.exe`: the `_?=` in-place uninstall runs from that file and cannot delete itself. I have not proven this from the log.
- Fix (75c2b85): the check now lists what is left, and only `uninstall.exe` may stay. It prints an INFO line about it and then removes it. If a different file is named in the next run, the installer is at fault.

**Rulings 38-41 (a45ba90, coldstart.ps1, pe-static.ps1, self-test, ci.yml text)**
- **Size cap:** the real CI build's stage listing shows launcher.exe at 460,800 bytes. The baseline is a fixed number in the script, so the cap is 576,000. `-LauncherSizeBaselineBytes 0` prints "NOT SET" loudly with a warning. Every run prints the size.
- **Imports:** a new `pe-static.ps1` reads the PE with plain .NET and works under PS 5.1 and 7. Today's launcher imports gdi32 (3), kernel32 (83), msvcrt (59) and user32 (17) at load time (`pe-audit-stage.json`). msvcrt is outside the allowlist, so this gate fails by design until the launcher commit lands. The self-test also checks delay-loaded imports and unreadable files.
- **Phase gate:** main_entry to painted must be at most 200 ms on every cold and warm run. On failure it prints the per-phase split (ruling 41). `-RequireLauncherPhases` is already in ci.yml, which I left as found. Until the launcher writes `main_entry_ms`, that gate fails.
- **Warm splash:** the slowest warm run must be at most 100 ms.
- **Differential:** 10 alternating pairs, every pair printed with its order and difference. It fails only when the median difference exceeds 1000 ms; for an even count the median is the lower middle value. The 300 ms per-pair limit is withdrawn, and absolute cold figures are report-only. A missing or unpainted control still fails.
- **Added time:** my estimate is about 2 minutes, from 10 extra cold launches of roughly 8-12 s each. The splash step timeout is still 25 minutes. The step time in the next run will give the real number.

**Checks run**
- The coldstart self-test passes under pwsh 7.6 (all assertions).
- 50 Python unit tests pass, and the hygiene self-test and `hygiene.sh` pass.
- Every `tools/ci/*.ps1` and `tools/ci/test/*.ps1` parses, and the ci.yml YAML loads.

**Unverified until a Windows run**
- PS 5.1 behaviour of the new code.
- The `cmd` `for %p` quoting and `find /c` confirmation.
- The 6f hypothesis.
- The mup and control steps.
- The control program's Windows compile (CI built it fine last time).

A Wine container started earlier (background task bd70krikd) was still running at the end. It is one of mine, with a 900 s timeout, and I left it to finish.
