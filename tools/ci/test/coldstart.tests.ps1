# Self-test of tools/ci/coldstart.ps1 (measurement path, JSON, markdown, gate states). Runs anywhere PowerShell runs: the Windows
# platform layer is replaced by coldstart-stub.ps1. CI runs it under pwsh 7 (linux job) and under Windows PowerShell 5.1 (windows job).
#   pwsh -NoProfile -File tools/ci/test/coldstart.tests.ps1
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$cs = Join-Path $here '..\coldstart.ps1'
$stub = Join-Path $here 'coldstart-stub.ps1'
$tmp = Join-Path ([IO.Path]::GetTempPath()) ('coldstart-test-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Force -Path $tmp
# a staged tree: launcher.exe at the root, app\mithnah.exe
$stage = Join-Path $tmp 'stage'
$app = Join-Path $stage 'app'
$null = New-Item -ItemType Directory -Force -Path $app
'x' | Out-File (Join-Path $app 'mithnah.exe')
'x' | Out-File (Join-Path $stage 'launcher.exe')
# the control program: outside the staged tree, as in CI (ci-control\splash_control.exe)
$ctlDir = Join-Path $tmp 'ci-control'
$null = New-Item -ItemType Directory -Force -Path $ctlDir
$ctlExe = Join-Path $ctlDir 'splash_control.exe'
'x' | Out-File $ctlExe
$env:RUNNER_TEMP = $tmp
$env:GITHUB_STEP_SUMMARY = ''
$fails = 0
$script:longLines = @()
function Assert([bool]$ok, [string]$what) {
  if ($ok) { Write-Host "  ok   $what" } else { Write-Host "  FAIL $what"; $script:fails++ }
}
function Measure-Scenario([string]$name, [bool]$RequireSplash = $false, [bool]$RequirePhases = $false, [bool]$NoControl = $false, [hashtable]$More = @{}) {
  $env:COLDSTART_STUB_SCENARIO = $name
  $out = Join-Path $tmp ($name -replace ',', '+')
  if ($RequireSplash) { $out += '-rs' }
  if ($RequirePhases) { $out += '-rp' }
  if ($NoControl) { $out += '-noctl' }
  $extra = @{}
  foreach ($k in $More.Keys) { $extra[$k] = $More[$k]; $out += ('-' + $k + $More[$k]) }
  if ($RequireSplash) { $extra['RequireSplash'] = $true }
  if ($RequirePhases) { $extra['RequireLauncherPhases'] = $true }
  if (-not $NoControl) { $extra['ControlExe'] = $ctlExe }
  $log = & $cs -AppDir $app -OutDir $out -StubScript $stub -SettleMs 0 @extra *>&1 | Out-String
  $mexit = $LASTEXITCODE
  $json = Get-Content (Join-Path $out 'coldstart.json') -Raw | ConvertFrom-Json
  $gl = & $cs -Gate -OutDir $out *>&1 | Out-String
  foreach ($ln in ($gl -split "`r?`n")) { if (($ln.StartsWith('::') -and $ln.Length -gt 118) -or (-not $ln.StartsWith('::') -and $ln.Length -gt 104)) { $script:longLines += ,$ln } }
  $gexit = $LASTEXITCODE
  return [pscustomobject]@{ name = $name; out = $out; log = $log; mexit = $mexit; json = $json; gateLog = $gl; gateExit = $gexit }
}

Write-Host "PowerShell $($PSVersionTable.PSVersion)"

Write-Host "scenario pass (purge proven, cold 3.5 s <= 10 s, warm 0.6 s <= 1 s, 10 pairs +200 ms (alarm above 1000), warm splash 60 ms <= 100, entry to paint cold 90 ms (control 90: difference 0 <= 100) / warm 40 ms <= 100, launcher 460,800 bytes with allowed imports)"
$r = Measure-Scenario 'pass'
Assert ($r.mexit -eq 0) 'measurement exits 0'
Assert ($r.json.gate.state -eq 'pass') 'cold gate.state = pass'
Assert ($r.json.gate_warm.state -eq 'pass') 'warm gate.state = pass'
Assert ($r.json.gate_splash.state -eq 'pass') 'splash (differential) gate.state = pass'
Assert ($r.json.gate_phase.state -eq 'pass') 'phase gate.state = pass'
Assert ($r.json.gate_splash_warm.state -eq 'pass') 'warm splash gate.state = pass'
Assert ($r.json.gate_launcher.state -eq 'pass') 'launcher static gate.state = pass'
Assert (@($r.json.legs.'noexcl-uncapped'.runs).Count -eq 5) '5 cold runs in the leg (the loop that crashed in CI run 48868597018)'
Assert (@($r.json.legs.'noexcl-uncapped'.warm_controls).Count -eq 3) '3 warm controls'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'COLD APP GATE: PASS' -and $r.gateLog -match 'WARM APP GATE: PASS' -and $r.gateLog -match 'SPLASH ALARM: PASS' -and $r.gateLog -match 'WARM SPLASH GATE: PASS' -and $r.gateLog -match 'LAUNCHER STATIC GATE: PASS' -and $r.gateLog -match 'PHASE GATE: PASS') '-Gate exits 0 and prints every PASS line'
Assert (Test-Path (Join-Path $r.out 'coldstart.md')) 'coldstart.md written'
Assert (($r.json.splash.method) -match 'stub') 'splash method recorded'
Assert (@($r.json.splash.pairs).Count -eq 10) '10 splash pairs (ruling 40)'
Assert (@($r.json.splash.pairs | Where-Object { $_.launcher -and $_.control }).Count -eq 10) 'every pair has a cold launcher run and a cold control run'
Assert (@($r.json.splash.pairs | ForEach-Object { $_.control.cache_purge.purge_standby_status } | Where-Object { $_ -eq 0 }).Count -eq 10) 'each control run has its own purge record (purge before each run)'
Assert (@($r.json.splash.control_warm_controls).Count -eq 3) '3 warm control-program references'
Assert ($r.gateLog -match 'reported, not gated' -and $r.gateLog -match 'launcher cold median \d+ / max \d+ ms, control cold median \d+ / max \d+ ms') 'the absolute cold figures are printed, not gated'
Assert ((@([regex]::Matches($r.gateLog, '  pair \d+ \((launcher|control)-first\): launcher \d+ ms, control \d+ ms, difference 200 ms')).Count) -eq 10) 'EVERY one of the 10 pairs is printed with its order and difference'
Assert ($r.json.gate_splash.median_delta_ms -eq 200 -and $r.json.gate_splash.pair_count -eq 10 -and $r.json.gate_splash.limit_ms -eq 1000) 'median +200 over 10 pairs, alarm limit 1000 recorded'
Assert ($r.json.gate_phase.cold_median_diff_ms -eq 0 -and $r.json.gate_phase.cold_pairs_complete -eq 10 -and $r.json.gate_phase.launcher_cold_max_ms -eq 90 -and $r.json.gate_phase.control_cold_max_ms -eq 90 -and $r.json.gate_phase.warm_max_ms -eq 40) 'the phase gate saw 10 complete cold pairs (difference 0, absolute 90 ms each side) and the warm runs (40 ms)'
Assert ($r.gateLog -match 'PHASES \(reported, not gated\)' -and $r.gateLog -match 'cold launcher median 90 / max 90 ms, cold control median 90 / max 90 ms') 'the absolute cold phase numbers are printed'
Assert ($r.json.gate_splash_warm.warm_max_ms -eq 60) 'the warm splash gate saw the slowest warm run (60 ms)'
Assert ($r.json.launcher_static.size_bytes -eq 460800 -and $r.json.gate_launcher.size_limit_bytes -eq 576000) 'launcher.exe 460,800 bytes, cap 576,000 (baseline + 25%)'
Assert ($r.gateLog -match 'LAUNCHER SIZE: launcher.exe is 460800 bytes' -and $r.gateLog -match 'LAUNCHER IMPORTS \(load-time\): advapi32.dll, gdi32.dll, kernel32.dll, msvcrt.dll, user32.dll') 'size and imports printed on every run'
Assert ($r.json.gate_splash.max_delta_ms -eq 200) 'slowest pair delta recorded (+200 ms)'
$md = Get-Content (Join-Path $r.out 'coldstart.md') -Raw
Assert ($md -match 'cold splash pair' -and $md -match 'Launcher phase gate' -and $md -match 'Launcher static gate' -and $md -match 'Warm launcher splash gate') 'markdown has the pair table and the phase gate line'

Write-Host "launch order alternates (launcher first in odd pairs, control first in even pairs)"
$ol = Join-Path $tmp 'order.log'
$env:COLDSTART_STUB_ORDERLOG = $ol
$r = Measure-Scenario 'pass'
$env:COLDSTART_STUB_ORDERLOG = ''
$seq = @(Get-Content $ol | Where-Object { $_ -match 'cold' }) -join ' '
Assert ($seq -eq 'splash-cold1 ctl-cold1 ctl-cold2 splash-cold2 splash-cold3 ctl-cold3 ctl-cold4 splash-cold4 splash-cold5 ctl-cold5 ctl-cold6 splash-cold6 splash-cold7 ctl-cold7 ctl-cold8 splash-cold8 splash-cold9 ctl-cold9 ctl-cold10 splash-cold10') ("cold launches in the order: $seq")
Assert (@($r.json.splash.pairs | ForEach-Object { $_.order }) -join ',' -eq 'launcher-first,control-first,launcher-first,control-first,launcher-first,control-first,launcher-first,control-first,launcher-first,control-first') 'pair orders recorded'

Write-Host "scenario fail (purge proven, cold median 11.5 s > 10 s)"
$r = Measure-Scenario 'fail'
Assert ($r.mexit -eq 0) 'measurement still exits 0 (the gate step decides)'
Assert ($r.json.gate.state -eq 'fail') 'cold gate.state = fail'
Assert ($r.json.gate_warm.state -eq 'pass') 'warm gate still pass (independent)'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'COLD APP GATE: FAIL') '-Gate exits 1'

Write-Host "scenario maxover (median 3.5 s, one cold run 12 s: the max is REPORTED, not gated)"
$r = Measure-Scenario 'maxover'
Assert ($r.json.gate.state -eq 'pass') 'cold gate.state = pass'
Assert ($r.json.gate.uncapped_cold_max_ms -ge 12000) 'the max (>= 12 s) is in the json'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'max \d+ ms reported') '-Gate exits 0 and prints the max'

Write-Host "scenario warmslow (warm first paint 1.5 s > 1 s)"
$r = Measure-Scenario 'warmslow'
Assert ($r.json.gate_warm.state -eq 'fail') 'warm gate.state = fail'
Assert ($r.json.gate.state -eq 'pass') 'cold gate unaffected'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'WARM APP GATE: FAIL') '-Gate exits 1'

Write-Host "scenario splash-slow (launcher 1500 ms slower than the control in every pair: the median alarm, limit 1000)"
$r = Measure-Scenario 'splash-slow'
Assert ($r.json.gate_splash.state -eq 'fail') 'splash alarm state = fail'
Assert ($r.json.gate_splash.median_delta_ms -eq 1500 -and $r.json.gate_splash.max_delta_ms -eq 1500) 'median and slowest pair recorded (+1500 ms)'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'SPLASH ALARM: FAIL' -and $r.gateLog -match 'median difference launcher - control is 1500 ms over 10 pairs') '-Gate exits 1 and names the median'
Assert ($r.json.gate_phase.state -eq 'pass') 'the phase gate is independent'

Write-Host "scenario splash-onepair (one noisy pair +5000 ms among nine at +200: the alarm is on the MEDIAN, so it passes; the pair is still printed)"
$r = Measure-Scenario 'splash-onepair'
Assert ($r.json.gate_splash.state -eq 'pass') 'splash alarm state = pass'
Assert ($r.json.gate_splash.median_delta_ms -eq 200 -and $r.json.gate_splash.max_delta_ms -eq 5000) 'median +200 and slowest +5000 both recorded'
Assert ($r.gateLog -match 'pair 4 \(control-first\): launcher \d+ ms, control \d+ ms, difference 5000 ms') 'the noisy pair is printed, not dropped'
Assert ($r.gateExit -eq 0) '-Gate exits 0'

Write-Host "scenario splash-majority (six of ten pairs +1500: the median is above the limit)"
$r = Measure-Scenario 'splash-majority'
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.json.gate_splash.median_delta_ms -eq 1500) 'fail, the median of the ten differences is 1500 ms'

Write-Host "scenario control-none (the control never paints: the differential cannot be computed, never a pass)"
$r = Measure-Scenario 'control-none'
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.json.gate_splash.pass -eq $false) 'splash gate.state = fail'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'control never painted') '-Gate exits 1 and says why'
Write-Host "no control program at all (-ControlExe not given)"
$r = Measure-Scenario 'pass' $false $false $true
Assert ($r.json.splash.control_measured -eq $false -and $r.json.gate_splash.state -eq 'fail') 'splash gate.state = fail'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'no control program') '-Gate exits 1 and says why'
Assert (@($r.json.splash.pairs).Count -eq 10 -and -not $r.json.splash.pairs[0].control) 'the launcher was still measured, unpaired'
Write-Host "a control exe inside the staged tree is refused"
Copy-Item $ctlExe (Join-Path $stage 'splash_control.exe')
$env:COLDSTART_STUB_SCENARIO = 'pass'
$caught = ''
try { & $cs -AppDir $app -OutDir (Join-Path $tmp 'refuse') -StubScript $stub -SettleMs 0 -ControlExe (Join-Path $stage 'splash_control.exe') *>&1 | Out-Null } catch { $caught = $_.Exception.Message }
Assert ($caught -match 'inside the staged tree') 'refused: it is a measuring tool and must never be staged'
Remove-Item (Join-Path $stage 'splash_control.exe')

Write-Host "scenario method-mismatch (launcher polled, control hook: reported)"
$r = Measure-Scenario 'method-mismatch'
Assert (@($r.json.gate_splash.pairs_with_different_methods).Count -eq 10) 'the pairs that compared different methods are listed'
Assert ($r.gateLog -match 'different measurement methods') 'and the log says so'

Write-Host "scenario phases-none (today's launcher: no main_entry_ms / window_created_ms), without and with -RequireLauncherPhases"
$r = Measure-Scenario 'phases-none'
Assert ($r.json.gate_phase.state -eq 'not_measured') 'phase gate.state = not_measured'
Assert ($r.json.gate_splash.state -eq 'pass') 'the differential gate still works'
Assert ($r.json.gate_splash_warm.state -eq 'pass') 'and so does the warm splash gate'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'PHASE GATE: NOT MEASURED' -and $r.gateLog -notmatch 'PHASE GATE: PASS' -and $r.gateLog -match '::warning title=phase gate') '-Gate exits 0 with a warning, never PASS'
$r = Measure-Scenario 'phases-none' $false $true
Assert ($r.json.gate_phase.state -eq 'fail') 'with -RequireLauncherPhases: fail'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'PHASE GATE: FAIL' -and $r.gateLog -match 'RequireLauncherPhases') '-Gate exits 1 (the requirement is stored in coldstart.json and survives the re-evaluation)'
Assert ($r.json.gate_splash.state -eq 'pass') 'and the differential gate is unaffected'

Write-Host "scenario phases-partial (only some runs wrote phases: inconsistent, fails even without the switch)"
$r = Measure-Scenario 'phases-partial'
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.gateExit -eq 1) 'phase gate.state = fail'

Write-Host "scenario phase-slow (launcher 350 ms entry to paint cold, control 90: median difference 260 > 100)"
$r = Measure-Scenario 'phase-slow'
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.json.gate_phase.cold_median_diff_ms -eq 260) 'phase gate.state = fail by the cold median (260 ms)'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'PHASE GATE: FAIL' -and $r.gateLog -match 'cold median of \(launcher - control\)' -and $r.gateLog -match 'per-phase split for the director \(ruling 41\)') '-Gate exits 1 and prints the split (ruling 41)'
Assert ($r.json.gate_splash.state -eq 'pass') 'the differential splash alarm is independent'

Write-Host "scenario phase-onepair (one launcher pair 350 ms among nine at 90: the median holds, the pair is printed in the json)"
$r = Measure-Scenario 'phase-onepair'
Assert ($r.json.gate_phase.state -eq 'pass' -and $r.json.gate_phase.cold_median_diff_ms -eq 0 -and $r.json.gate_phase.cold_max_diff_ms -eq 260) 'pass: median 0, slowest pair 260'

Write-Host "scenario phase-majority (launcher 250 ms in six of ten pairs: difference 160 at the median)"
$r = Measure-Scenario 'phase-majority'
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.json.gate_phase.cold_median_diff_ms -eq 160) 'fail by the median (160 ms)'

Write-Host "scenario phase-both-slow (launcher AND control 350 ms cold: the absolute cold number is not gated, the 200 ms limit is gone)"
$r = Measure-Scenario 'phase-both-slow'
Assert ($r.json.gate_phase.state -eq 'pass' -and $r.json.gate_phase.launcher_cold_median_ms -eq 350 -and $r.json.gate_phase.cold_median_diff_ms -eq 0) 'pass although the absolute cold phase is 350 ms'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'cold launcher median 350 / max 350 ms, cold control median 350 / max 350 ms') 'printed, not gated'

Write-Host "scenario phase-slow-warm (a WARM launcher run takes 350 ms from entry to paint: the warm limit is absolute, slowest run)"
$r = Measure-Scenario 'phase-slow-warm'
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.json.gate_phase.warm_max_ms -eq 350 -and $r.json.gate_phase.cold_median_diff_ms -eq 0) 'phase gate fail on the warm runs only'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'slowest warm launcher run takes 350 ms') '-Gate exits 1 and names the warm run time'

Write-Host "scenario ctl-phases-none (the control wrote no phase keys), without and with -RequireLauncherPhases"
$r = Measure-Scenario 'ctl-phases-none'
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.json.gate_phase.cold_pairs_complete -eq 0) 'launcher keys but no control keys: no pair is complete, the warm runs alone cannot pass the cold differential: fail'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'control keys missing in pair\(s\) \[1, 2, 3, 4, 5, 6, 7, 8, 9, 10\]') 'the log names the pairs whose control keys are missing'
$r = Measure-Scenario 'ctl-phases-none' $false $true
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.gateExit -eq 1) 'with -RequireLauncherPhases: fail too'

Write-Host "noisy runner (ruling 72): the control takes 1500 ms entry to paint cold; 7 of 10 pairs slower -> inconclusive, 8 -> fail"
$r = Measure-Scenario 'nz1500s7'
Assert ($r.json.gate_phase.noisy_runner -eq $true -and $r.json.gate_phase.cold_median_diff_ms -eq 150 -and $r.json.gate_phase.slower_pairs -eq 7) 'noisy runner, median 150 ms, 7 slower pairs'
Assert ($r.json.gate_phase.state -eq 'inconclusive' -and $r.json.gate_phase.conclusive -eq $false -and $r.json.gate_phase.pass -eq $false) 'state = inconclusive, conclusive = false, not a pass'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'PHASE GATE: INCONCLUSIVE' -and $r.gateLog -match '::warning title=phase gate::inconclusive' -and $r.gateLog -notmatch 'PHASE GATE: (PASS|FAIL)') '-Gate exits 0 with a warning, never PASS'
Assert ((@([regex]::Matches($r.gateLog, '  pair \d+ \((launcher|control)-first\): launcher \d+ ms, control \d+ ms, difference -?\d+ ms')).Count) -eq 20) 'all 10 pairs are printed for the splash alarm AND all 10 for the phase gate'
$r = Measure-Scenario 'nz1500s8'
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.json.gate_phase.slower_pairs -eq 8 -and $r.json.gate_phase.cold_median_diff_ms -eq 150) '8 slower pairs: fail'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'noisy runner: the launcher is slower in 8 of 10 pairs') '-Gate exits 1 and says why'
$r = Measure-Scenario 'nz1500s0'
Assert ($r.json.gate_phase.state -eq 'pass' -and $r.json.gate_phase.conclusive -eq $true -and $r.json.gate_phase.cold_median_diff_ms -eq -50) 'noisy runner, median -50: a conclusive pass (noisy branch with median <= 100)'
Write-Host "the edge at 1000 ms: control exactly 1000 is a QUIET runner (7 slower pairs still fail), 1001 is noisy (inconclusive)"
$r = Measure-Scenario 'nz1000s7'
Assert ($r.json.gate_phase.noisy_runner -eq $false -and $r.json.gate_phase.state -eq 'fail') 'control 1000 ms: quiet, median 150 -> fail with only 7 slower pairs'
$r = Measure-Scenario 'nz1001s7'
Assert ($r.json.gate_phase.noisy_runner -eq $true -and $r.json.gate_phase.state -eq 'inconclusive') 'control 1001 ms: noisy, 7 slower pairs -> inconclusive'
Write-Host "noisy runner and the warm limit: absolute on every runner"
$r = Measure-Scenario 'nz1500s0,phase-slow-warm'
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.gateExit -eq 1) 'a slow warm run fails on a noisy runner too'

Write-Host "ruling 40 alarm on a noisy runner (needs 8 of 10 slower pairs to fail)"
$r = Measure-Scenario 'nz1500s0,sp6'
Assert ($r.json.gate_splash.median_delta_ms -ge 1000 -and $r.json.gate_splash.slower_pairs -eq 6 -and $r.json.gate_splash.state -eq 'inconclusive' -and $r.json.gate_splash.conclusive -eq $false) 'median over 1000 ms, 6 slower pairs: inconclusive'
Assert ($r.gateLog -match 'SPLASH ALARM: INCONCLUSIVE' -and $r.gateLog -match '::warning title=splash alarm::inconclusive' -and $r.gateExit -eq 0) 'warning, exit 0'
$r = Measure-Scenario 'nz1500s0,sp8'
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.json.gate_splash.slower_pairs -eq 8) '8 slower pairs: fail'
$r = Measure-Scenario 'sp8'
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.json.gate_splash.noisy_runner -eq $false) 'quiet runner: the median alone fails (unchanged)'
$r = Measure-Scenario 'sp6'
Assert ($r.json.gate_splash.state -eq 'fail') 'quiet runner, 6 slower pairs: the median alone fails (unchanged)'

Write-Host "scenario warmsplash-slow / warmsplash-onerun (warm launcher splash: the SLOWEST run must be <= 100 ms)"
$r = Measure-Scenario 'warmsplash-slow'
Assert ($r.json.gate_splash_warm.state -eq 'fail' -and $r.json.gate_splash_warm.warm_max_ms -eq 150 -and $r.gateExit -eq 1 -and $r.gateLog -match 'WARM SPLASH GATE: FAIL') 'all warm runs 150 ms: fail'
$r = Measure-Scenario 'warmsplash-onerun'
Assert ($r.json.gate_splash_warm.state -eq 'fail' -and $r.json.gate_splash_warm.warm_median_ms -eq 60 -and $r.json.gate_splash_warm.warm_max_ms -eq 150) 'one slow warm run among three fails although the median is 60 ms (slowest run, not median)'
Assert ($r.json.gate_splash.state -eq 'pass' -and $r.json.gate_phase.state -eq 'pass') 'the other splash gates are independent'

Write-Host "launcher static gate: size cap, import allowlist, delay-loaded imports, unreadable file"
$r = Measure-Scenario 'launcher-shell32'
Assert ($r.json.gate_launcher.state -eq 'fail' -and @($r.json.gate_launcher.imports_beyond_allowlist) -join ',' -eq 'shell32.dll') 'shell32.dll at load time: fail, named'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'LAUNCHER STATIC GATE: FAIL' -and $r.gateLog -match '  - load-time imports beyond the allowlist: shell32.dll') '-Gate exits 1 and says which DLL'
Assert ($r.json.gate_splash.state -eq 'pass' -and $r.json.gate.state -eq 'pass') 'the other gates are independent'
$r = Measure-Scenario 'launcher-delay'
Assert ($r.json.gate_launcher.state -eq 'pass' -and @($r.json.gate_launcher.delay_imports) -join ',' -eq 'shell32.dll') 'the same DLL only delay-loaded: allowed'
$r = Measure-Scenario 'launcher-big'
Assert ($r.json.gate_launcher.state -eq 'fail' -and $r.gateLog -match 'launcher.exe is 600000 bytes, over the cap 576000 \(baseline 460800 \+ 25%\)') 'over baseline + 25%: fail with the numbers'
$r = Measure-Scenario 'pass' $false $false $false @{ LauncherSizeBaselineBytes = 0 }
Assert ($r.json.gate_launcher.state -eq 'not_set' -and $r.json.gate_launcher.pass -eq $false) 'baseline 0: the size cap is NOT SET, not a pass'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'SIZE CAP NOT SET' -and $r.gateLog -match '::warning title=launcher size cap' -and $r.gateLog -notmatch 'LAUNCHER STATIC GATE: PASS' -and $r.gateLog -match 'baseline NOT SET') 'said loudly with a ::warning:: and the measured size'
$r = Measure-Scenario 'launcher-unreadable'
Assert ($r.json.gate_launcher.state -eq 'not_measured' -and $r.gateExit -eq 0 -and $r.gateLog -match '::warning title=launcher static gate') 'unreadable launcher.exe: not_measured, warning'
$r = Measure-Scenario 'launcher-unreadable' $true
Assert ($r.json.gate_launcher.state -eq 'fail' -and $r.gateExit -eq 1) 'unreadable with -RequireSplash: fail'

Write-Host "Get-PeStatic reads a synthetic PE32 (load-time imports vs delay-load imports vs size)"
. (Join-Path $here '..\pe-static.ps1')
function New-SyntheticPe([string]$Path, [string[]]$Imports, [string[]]$Delay) {
  $buf = New-Object byte[] 4096
  function W16([int]$o, [int]$v) { $buf[$o] = $v -band 255; $buf[$o + 1] = ($v -shr 8) -band 255 }
  function W32([int]$o, [long]$v) { for ($k = 0; $k -lt 4; $k++) { $buf[$o + $k] = [byte](($v -shr (8 * $k)) -band 255) } }
  $buf[0] = 0x4D; $buf[1] = 0x5A; W32 0x3C 0x80
  $pe = 0x80
  W32 $pe 0x4550; W16 ($pe + 4) 0x14C; W16 ($pe + 6) 1; W16 ($pe + 20) 224
  $opt = $pe + 24
  W16 $opt 0x10B; W32 ($opt + 92) 16                    # NumberOfRvaAndSizes
  $dir = $opt + 96
  $sec = $opt + 224
  # one section: VA 0x1000 -> file offset 0x400, 0xC00 bytes
  W32 ($sec + 8) 0xC00; W32 ($sec + 12) 0x1000; W32 ($sec + 16) 0xC00; W32 ($sec + 20) 0x400
  $va = 0x1000; $fo = 0x400
  $impOff = 0x400; $delOff = 0x600; $strOff = 0x800
  $cur = $strOff
  $names = @{}
  foreach ($n in (@($Imports) + @($Delay))) { if ($n) { $b = [Text.Encoding]::ASCII.GetBytes($n); [Array]::Copy($b, 0, $buf, $cur, $b.Length); $names[$n] = $cur - $fo + $va; $cur += $b.Length + 1 } }
  $o = $impOff; foreach ($n in @($Imports)) { if ($n) { W32 ($o + 12) $names[$n]; $o += 20 } }
  if (@($Imports | Where-Object { $_ }).Count) { W32 ($dir + 8) ($impOff - $fo + $va); W32 ($dir + 12) 40 }
  $o = $delOff; foreach ($n in @($Delay)) { if ($n) { W32 $o 1; W32 ($o + 4) $names[$n]; $o += 32 } }
  if (@($Delay | Where-Object { $_ }).Count) { W32 ($dir + 13 * 8) ($delOff - $fo + $va); W32 ($dir + 13 * 8 + 4) 64 }
  [IO.File]::WriteAllBytes($Path, $buf)
}
$synth = Join-Path $tmp 'synthetic.exe'
New-SyntheticPe $synth @('KERNEL32.dll', 'msvcrt.dll', 'USER32.dll') @('ADVAPI32.dll', 'bcrypt.dll')
$pe = Get-PeStatic $synth
Assert (-not $pe.error -and $pe.size_bytes -eq 4096) 'the synthetic PE is read (size 4096)'
Assert ((@($pe.imports) -join ',') -eq 'kernel32.dll,msvcrt.dll,user32.dll') 'load-time imports, lower case, sorted'
Assert ((@($pe.delay_imports) -join ',') -eq 'advapi32.dll,bcrypt.dll') 'delay-load imports kept apart'
New-SyntheticPe $synth @() @()
$pe = Get-PeStatic $synth
Assert (-not $pe.error -and @($pe.imports).Count -eq 0 -and @($pe.delay_imports).Count -eq 0) 'a PE without import tables: empty lists, no error'
'not an exe' | Out-File (Join-Path $tmp 'text.exe')
Assert ((Get-PeStatic (Join-Path $tmp 'text.exe')).error -match 'not a PE') 'a text file is refused with a reason'
Assert ((Get-PeStatic (Join-Path $tmp 'missing.exe')).error -match 'cannot read') 'a missing file is an error, not a crash'

Write-Host "scenario splash-none (no splash window), without and with -RequireSplash"
$r = Measure-Scenario 'splash-none'
Assert ($r.json.gate_splash.state -eq 'not_measured' -and $r.json.gate_phase.state -eq 'not_measured' -and $r.json.gate_splash_warm.state -eq 'not_measured') 'the alarm, the warm splash gate and the phase gate are all not_measured'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'SPLASH ALARM: NOT MEASURED' -and $r.gateLog -match 'WARM SPLASH GATE: NOT MEASURED' -and $r.gateLog -notmatch 'SPLASH ALARM: PASS' -and $r.gateLog -match '::warning') '-Gate exits 0 with a warning, never PASS'
$r = Measure-Scenario 'splash-none' $true
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.json.gate_splash_warm.state -eq 'fail') 'with -RequireSplash: both fail'
Assert ($r.gateExit -eq 1) '-Gate exits 1 (the requirement is stored in coldstart.json and survives the re-evaluation)'

Write-Host "no launcher.exe in the staged tree"
Remove-Item (Join-Path $stage 'launcher.exe')
$r = Measure-Scenario 'pass'
Assert ($r.json.gate_splash.state -eq 'not_measured' -and $r.json.gate_launcher.state -eq 'not_measured') 'splash alarm and launcher static gate = not_measured'
$r = Measure-Scenario 'pass' $true
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.json.gate_launcher.state -eq 'fail' -and $r.gateExit -eq 1) 'with -RequireSplash: fail'
'x' | Out-File (Join-Path $stage 'launcher.exe')

Write-Host "splash purge not proven: nothing over a limit -> cold not achieved (not a pass); over a limit -> still a fail"
foreach ($sc in @('purgefailed', 'noshrink', 'nullcounters')) {
  $r = Measure-Scenario $sc
  Assert ($r.json.gate_splash.state -eq 'cold_not_achieved' -and $r.json.gate_splash.pass -eq $false) "$sc : splash gate cold_not_achieved"
  Assert ($r.json.gate_phase.state -eq 'cold_not_achieved') "$sc : phase gate cold_not_achieved"
  Assert ($r.gateLog -match 'SPLASH ALARM: COLD NOT ACHIEVED' -and $r.gateLog -notmatch 'SPLASH ALARM: PASS' -and $r.gateLog -notmatch 'PHASE GATE: PASS') "$sc : says COLD NOT ACHIEVED, never PASS"
  Assert ($r.gateLog -match '::warning title=splash alarm') "$sc : emits a ::warning::"
  Assert ($r.json.gate_splash_warm.state -eq 'pass') "$sc : the warm splash gate needs no purge and still passes"
}
$r = Measure-Scenario 'purgefailed' $false
Assert ($r.gateLog -match 'splash: control ctl-cold1' -and $r.gateLog -match 'splash: launcher splash-cold1') 'the reasons name the launcher AND the control runs'
Assert ($r.json.gate_splash.purge_proven -eq $false) 'purge_proven = false is stored'
$md = Get-Content (Join-Path $r.out 'coldstart.md') -Raw
Assert ($md -match 'purge was NOT proven for the splash runs') 'the markdown summary says the purge was not proven'
$r = Measure-Scenario 'purgefailed,splash-slow'
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.gateExit -eq 1) 'purge not proven AND the median over the alarm limit: fail without any purge proof'
$r = Measure-Scenario 'purgefailed,phase-slow'
Assert ($r.json.gate_phase.state -eq 'fail') 'purge not proven AND the cold phase differential over the limit: fail'

foreach ($case in @(
    @{ n = 'purgefailed'; why = 'purge status' },
    @{ n = 'noshrink'; why = 'did not shrink' },
    @{ n = 'nullcounters'; why = 'not readable' },
    @{ n = 'notslower'; why = 'not measurably slower' },
    @{ n = 'notslower-slow'; why = 'not measurably slower' })) {
  Write-Host ("scenario {0} (purge not proven -> cold not achieved)" -f $case.n)
  $r = Measure-Scenario $case.n
  Assert ($r.json.gate.state -eq 'cold_not_achieved') 'cold gate.state = cold_not_achieved'
  Assert ($r.json.gate.pass -eq $false) 'gate.pass is false (not a pass)'
  Assert ($r.gateLog -match 'COLD NOT ACHIEVED' -and $r.gateLog -notmatch 'COLD APP GATE: PASS') 'says COLD NOT ACHIEVED, never PASS for the cold gate'
  Assert ($r.gateLog -match '::warning') 'emits a ::warning::'
  Assert ($r.gateLog -match [regex]::Escape($case.why)) ("names the reason ('" + $case.why + "')")
  if ($case.n -eq 'notslower-slow') { Assert ($r.json.gate_warm.state -eq 'fail' -and $r.gateExit -eq 1) 'the warm gate (no purge needed) still fails: exit 1' }
  else { Assert ($r.gateExit -eq 0) '-Gate exits 0' }
}

Write-Host "scenario unpainted (one uncapped cold run never paints)"
$r = Measure-Scenario 'unpainted'
Assert ($r.json.gate.state -eq 'fail') 'gate.state = fail regardless of the purge'
Assert ($r.gateExit -eq 1) '-Gate exits 1'

Write-Host "-Gate recomputes from the legs (edited json cannot keep a stale pass)"
$r = Measure-Scenario 'pass'
$j = Get-Content (Join-Path $r.out 'coldstart.json') -Raw | ConvertFrom-Json
foreach ($rn in $j.legs.'noexcl-uncapped'.runs) { $rn.cache_purge.standby_mb_after = $rn.cache_purge.standby_mb_before }
foreach ($rn in $j.legs.'excl-uncapped'.runs) { $rn.cache_purge.standby_mb_after = $null }
$j | ConvertTo-Json -Depth 10 | Out-File -Encoding utf8 (Join-Path $r.out 'coldstart.json')
$gl = & $cs -Gate -OutDir $r.out *>&1 | Out-String
Assert ($LASTEXITCODE -eq 0 -and $gl -match 'COLD NOT ACHIEVED') 'stored state pass, legs now unproven -> cold not achieved'
Assert ($gl -match 'not readable' -and $gl -match 'did not shrink') 'both legs explained (null reading is not "shrank")'

Write-Host "-Gate recomputes the splash gates from the pairs (a stale pass cannot survive an edited control run)"
$r = Measure-Scenario 'pass'
$j = Get-Content (Join-Path $r.out 'coldstart.json') -Raw | ConvertFrom-Json
$j.splash.pairs[2].control.cache_purge.standby_mb_after = $null
$j | ConvertTo-Json -Depth 12 | Out-File -Encoding utf8 (Join-Path $r.out 'coldstart.json')
$gl = & $cs -Gate -OutDir $r.out *>&1 | Out-String
Assert ($LASTEXITCODE -eq 0 -and $gl -match 'SPLASH ALARM: COLD NOT ACHIEVED' -and $gl -match 'control ctl-cold3') 'one unproven control run: splash alarm cold not achieved'
foreach ($pr in $j.splash.pairs) { $pr.launcher.first_paint_ms_outside = [int]$pr.control.first_paint_ms_outside + 1500 }
$j | ConvertTo-Json -Depth 12 | Out-File -Encoding utf8 (Join-Path $r.out 'coldstart.json')
$gl = & $cs -Gate -OutDir $r.out *>&1 | Out-String
Assert ($LASTEXITCODE -eq 1 -and $gl -match 'SPLASH ALARM: FAIL' -and $gl -match 'is 1500 ms over 10 pairs') 'every pair edited to 1500 ms apart: the median alarm fails'
$j.splash.warm_controls[0].first_paint_ms_outside = 400
$j | ConvertTo-Json -Depth 12 | Out-File -Encoding utf8 (Join-Path $r.out 'coldstart.json')
$gl = & $cs -Gate -OutDir $r.out *>&1 | Out-String
Assert ($gl -match 'WARM SPLASH GATE: FAIL' -and $gl -match '400') 'an edited warm run at 400 ms: the warm splash gate fails on re-evaluation'

Write-Host "scenario notslower (cold == warm for the app): the app cold gate is not achieved, the splash pairs do not depend on criterion 3"
$r = Measure-Scenario 'notslower'
Assert ($r.json.gate.state -eq 'cold_not_achieved' -and $r.json.gate_splash.state -eq 'pass') 'app cold_not_achieved, splash pass (the control is the cold reference)'

Write-Host "-Gate without coldstart.json"
$gl = & $cs -Gate -OutDir (Join-Path $tmp 'nothing-here') *>&1 | Out-String
Assert ($LASTEXITCODE -eq 1 -and $gl -match 'FAIL') 'exits 1'

# Windows PowerShell 5.1 hard-wraps captured host output at 120 columns (CI 49039723796): no gate line may come near that, whatever the scenario
Assert ($script:longLines.Count -eq 0) ("no line of any -Gate report is longer than 104 characters (workflow commands 118); too long: " + (@($script:longLines | Sort-Object -Unique) -join " || "))
Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
if ($fails) { Write-Host "$fails assertion(s) FAILED"; exit 1 }
Write-Host 'coldstart self-test: all assertions passed'
exit 0
