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
function Assert([bool]$ok, [string]$what) {
  if ($ok) { Write-Host "  ok   $what" } else { Write-Host "  FAIL $what"; $script:fails++ }
}
function Measure-Scenario([string]$name, [bool]$RequireSplash = $false, [bool]$RequirePhases = $false, [bool]$NoControl = $false) {
  $env:COLDSTART_STUB_SCENARIO = $name
  $out = Join-Path $tmp ($name -replace ',', '+')
  if ($RequireSplash) { $out += '-rs' }
  if ($RequirePhases) { $out += '-rp' }
  if ($NoControl) { $out += '-noctl' }
  $extra = @{}
  if ($RequireSplash) { $extra['RequireSplash'] = $true }
  if ($RequirePhases) { $extra['RequireLauncherPhases'] = $true }
  if (-not $NoControl) { $extra['ControlExe'] = $ctlExe }
  $log = & $cs -AppDir $app -OutDir $out -StubScript $stub -SettleMs 0 @extra *>&1 | Out-String
  $mexit = $LASTEXITCODE
  $json = Get-Content (Join-Path $out 'coldstart.json') -Raw | ConvertFrom-Json
  $gl = & $cs -Gate -OutDir $out *>&1 | Out-String
  $gexit = $LASTEXITCODE
  return [pscustomobject]@{ name = $name; out = $out; log = $log; mexit = $mexit; json = $json; gateLog = $gl; gateExit = $gexit }
}

Write-Host "PowerShell $($PSVersionTable.PSVersion)"

Write-Host "scenario pass (purge proven, cold 3.5 s <= 10 s, warm 0.6 s <= 1 s, every pair +200 ms <= +300 ms, entry to paint 90 ms <= 200 ms)"
$r = Measure-Scenario 'pass'
Assert ($r.mexit -eq 0) 'measurement exits 0'
Assert ($r.json.gate.state -eq 'pass') 'cold gate.state = pass'
Assert ($r.json.gate_warm.state -eq 'pass') 'warm gate.state = pass'
Assert ($r.json.gate_splash.state -eq 'pass') 'splash (differential) gate.state = pass'
Assert ($r.json.gate_phase.state -eq 'pass') 'phase gate.state = pass'
Assert (@($r.json.legs.'noexcl-uncapped'.runs).Count -eq 5) '5 cold runs in the leg (the loop that crashed in CI run 48868597018)'
Assert (@($r.json.legs.'noexcl-uncapped'.warm_controls).Count -eq 3) '3 warm controls'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'COLD APP GATE: PASS' -and $r.gateLog -match 'WARM APP GATE: PASS' -and $r.gateLog -match 'SPLASH GATE: PASS' -and $r.gateLog -match 'PHASE GATE: PASS') '-Gate exits 0 and prints four PASS lines'
Assert (Test-Path (Join-Path $r.out 'coldstart.md')) 'coldstart.md written'
Assert (($r.json.splash.method) -match 'stub') 'splash method recorded'
Assert (@($r.json.splash.pairs).Count -eq 5) '5 splash pairs'
Assert (@($r.json.splash.pairs | Where-Object { $_.launcher -and $_.control }).Count -eq 5) 'every pair has a cold launcher run and a cold control run'
Assert (@($r.json.splash.pairs | ForEach-Object { $_.control.cache_purge.purge_standby_status } | Where-Object { $_ -eq 0 }).Count -eq 5) 'each control run has its own purge record (purge before each run)'
Assert (@($r.json.splash.control_warm_controls).Count -eq 3) '3 warm control-program references'
Assert ($r.gateLog -match 'reported, not gated' -and $r.gateLog -match 'launcher cold median \d+ / max \d+ ms, control cold median \d+ / max \d+ ms') 'the absolute cold figures are printed, not gated'
Assert ($r.json.gate_splash.max_delta_ms -eq 200) 'slowest pair delta recorded (+200 ms)'
$md = Get-Content (Join-Path $r.out 'coldstart.md') -Raw
Assert ($md -match 'cold splash pair' -and $md -match 'Launcher phase gate') 'markdown has the pair table and the phase gate line'

Write-Host "launch order alternates (launcher first in odd pairs, control first in even pairs)"
$ol = Join-Path $tmp 'order.log'
$env:COLDSTART_STUB_ORDERLOG = $ol
$r = Measure-Scenario 'pass'
$env:COLDSTART_STUB_ORDERLOG = ''
$seq = @(Get-Content $ol | Where-Object { $_ -match 'cold' }) -join ' '
Assert ($seq -eq 'splash-cold1 ctl-cold1 ctl-cold2 splash-cold2 splash-cold3 ctl-cold3 ctl-cold4 splash-cold4 splash-cold5 ctl-cold5') ("cold launches in the order: $seq")
Assert (@($r.json.splash.pairs | ForEach-Object { $_.order }) -join ',' -eq 'launcher-first,control-first,launcher-first,control-first,launcher-first') 'pair orders recorded'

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

Write-Host "scenario splash-slow (launcher 450 ms slower than the control in every pair, limit 300)"
$r = Measure-Scenario 'splash-slow'
Assert ($r.json.gate_splash.state -eq 'fail') 'splash gate.state = fail'
Assert (@($r.json.gate_splash.pairs_over_limit).Count -eq 5) 'all five pairs reported over the limit'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'SPLASH GATE: FAIL' -and $r.gateLog -match 'OVER 300') '-Gate exits 1 and marks the pairs'
Assert ($r.json.gate_phase.state -eq 'pass') 'the phase gate is independent'

Write-Host "scenario splash-onepair (one noisy pair +400 ms among four at +200: the ruling says per pair, so it fails; nothing is dropped or re-run)"
$r = Measure-Scenario 'splash-onepair'
Assert ($r.json.gate_splash.state -eq 'fail') 'splash gate.state = fail'
Assert (@($r.json.gate_splash.pairs_over_limit) -join ',' -eq '4') 'exactly pair 4 is named'
Assert ($r.json.gate_splash.median_delta_ms -eq 200 -and $r.json.gate_splash.max_delta_ms -eq 400) 'median +200 and slowest +400 both printed for the reader'
Assert ($r.gateExit -eq 1) '-Gate exits 1'

Write-Host "scenario control-none (the control never paints: the differential cannot be computed, never a pass)"
$r = Measure-Scenario 'control-none'
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.json.gate_splash.pass -eq $false) 'splash gate.state = fail'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'control never painted') '-Gate exits 1 and says why'
Write-Host "no control program at all (-ControlExe not given)"
$r = Measure-Scenario 'pass' $false $false $true
Assert ($r.json.splash.control_measured -eq $false -and $r.json.gate_splash.state -eq 'fail') 'splash gate.state = fail'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'no control program') '-Gate exits 1 and says why'
Assert (@($r.json.splash.pairs).Count -eq 5 -and -not $r.json.splash.pairs[0].control) 'the launcher was still measured, unpaired'
Write-Host "a control exe inside the staged tree is refused"
Copy-Item $ctlExe (Join-Path $stage 'splash_control.exe')
$env:COLDSTART_STUB_SCENARIO = 'pass'
$caught = ''
try { & $cs -AppDir $app -OutDir (Join-Path $tmp 'refuse') -StubScript $stub -SettleMs 0 -ControlExe (Join-Path $stage 'splash_control.exe') *>&1 | Out-Null } catch { $caught = $_.Exception.Message }
Assert ($caught -match 'inside the staged tree') 'refused: it is a measuring tool and must never be staged'
Remove-Item (Join-Path $stage 'splash_control.exe')

Write-Host "scenario method-mismatch (launcher polled, control hook: reported)"
$r = Measure-Scenario 'method-mismatch'
Assert (@($r.json.gate_splash.pairs_with_different_methods).Count -eq 5) 'the pairs that compared different methods are listed'
Assert ($r.gateLog -match 'different measurement methods') 'and the log says so'

Write-Host "scenario phases-none (today's launcher: no main_entry_ms / window_created_ms), without and with -RequireLauncherPhases"
$r = Measure-Scenario 'phases-none'
Assert ($r.json.gate_phase.state -eq 'not_measured') 'phase gate.state = not_measured'
Assert ($r.json.gate_splash.state -eq 'pass') 'the differential gate still works'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'PHASE GATE: NOT MEASURED' -and $r.gateLog -notmatch 'PHASE GATE: PASS' -and $r.gateLog -match '::warning title=phase gate') '-Gate exits 0 with a warning, never PASS'
$r = Measure-Scenario 'phases-none' $false $true
Assert ($r.json.gate_phase.state -eq 'fail') 'with -RequireLauncherPhases: fail'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'PHASE GATE: FAIL' -and $r.gateLog -match 'RequireLauncherPhases') '-Gate exits 1 (the requirement is stored in coldstart.json and survives the re-evaluation)'
Assert ($r.json.gate_splash.state -eq 'pass') 'and the differential gate is unaffected'

Write-Host "scenario phases-partial (only some runs wrote phases: inconsistent, fails even without the switch)"
$r = Measure-Scenario 'phases-partial'
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.gateExit -eq 1) 'phase gate.state = fail'

Write-Host "scenario phase-slow (entry to first paint 350 ms > 200 ms)"
$r = Measure-Scenario 'phase-slow'
Assert ($r.json.gate_phase.state -eq 'fail') 'phase gate.state = fail'
Assert ($r.json.gate_phase.phase_cold_max_ms -eq 350) 'the 350 ms is in the json'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'PHASE GATE: FAIL') '-Gate exits 1'
Assert ($r.json.gate_splash.state -eq 'pass') 'the differential gate is independent'

Write-Host "scenario splash-none (no splash window), without and with -RequireSplash"
$r = Measure-Scenario 'splash-none'
Assert ($r.json.gate_splash.state -eq 'not_measured' -and $r.json.gate_phase.state -eq 'not_measured') 'both splash gates not_measured'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'SPLASH GATE: NOT MEASURED' -and $r.gateLog -notmatch 'SPLASH GATE: PASS' -and $r.gateLog -match '::warning') '-Gate exits 0 with a warning, never PASS'
$r = Measure-Scenario 'splash-none' $true
Assert ($r.json.gate_splash.state -eq 'fail') 'with -RequireSplash: fail'
Assert ($r.gateExit -eq 1) '-Gate exits 1 (the requirement is stored in coldstart.json and survives the re-evaluation)'

Write-Host "no launcher.exe in the staged tree"
Remove-Item (Join-Path $stage 'launcher.exe')
$r = Measure-Scenario 'pass'
Assert ($r.json.gate_splash.state -eq 'not_measured') 'splash gate.state = not_measured'
$r = Measure-Scenario 'pass' $true
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.gateExit -eq 1) 'with -RequireSplash: fail'
'x' | Out-File (Join-Path $stage 'launcher.exe')

Write-Host "splash purge not proven: nothing over a limit -> cold not achieved (not a pass); over a limit -> still a fail"
foreach ($sc in @('purgefailed', 'noshrink', 'nullcounters')) {
  $r = Measure-Scenario $sc
  Assert ($r.json.gate_splash.state -eq 'cold_not_achieved' -and $r.json.gate_splash.pass -eq $false) "$sc : splash gate cold_not_achieved"
  Assert ($r.json.gate_phase.state -eq 'cold_not_achieved') "$sc : phase gate cold_not_achieved"
  Assert ($r.gateLog -match 'SPLASH GATE: COLD NOT ACHIEVED' -and $r.gateLog -notmatch 'SPLASH GATE: PASS' -and $r.gateLog -notmatch 'PHASE GATE: PASS') "$sc : says COLD NOT ACHIEVED, never PASS"
  Assert ($r.gateLog -match '::warning title=splash gate') "$sc : emits a ::warning::"
}
$r = Measure-Scenario 'purgefailed' $false
Assert ($r.gateLog -match 'splash: control ctl-cold1' -and $r.gateLog -match 'splash: launcher splash-cold1') 'the reasons name the launcher AND the control runs'
Assert ($r.json.gate_splash.purge_proven -eq $false) 'purge_proven = false is stored'
$md = Get-Content (Join-Path $r.out 'coldstart.md') -Raw
Assert ($md -match 'purge was NOT proven for the splash runs') 'the markdown summary says the purge was not proven'
$r = Measure-Scenario 'purgefailed,splash-slow'
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.gateExit -eq 1) 'purge not proven AND a pair over the limit: fail without any purge proof'
$r = Measure-Scenario 'purgefailed,phase-slow'
Assert ($r.json.gate_phase.state -eq 'fail') 'purge not proven AND a phase over the limit: fail'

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
Assert ($LASTEXITCODE -eq 0 -and $gl -match 'SPLASH GATE: COLD NOT ACHIEVED' -and $gl -match 'control ctl-cold3') 'one unproven control run: splash gate cold not achieved'
$j.splash.pairs[2].control.first_paint_ms_outside = 100
$j.splash.pairs[2].launcher.first_paint_ms_outside = 900
$j | ConvertTo-Json -Depth 12 | Out-File -Encoding utf8 (Join-Path $r.out 'coldstart.json')
$gl = & $cs -Gate -OutDir $r.out *>&1 | Out-String
Assert ($LASTEXITCODE -eq 1 -and $gl -match 'SPLASH GATE: FAIL' -and $gl -match 'OVER 300') 'an edited pair that is now 800 ms apart: fail'

Write-Host "scenario notslower (cold == warm for the app): the app cold gate is not achieved, the splash pairs do not depend on criterion 3"
$r = Measure-Scenario 'notslower'
Assert ($r.json.gate.state -eq 'cold_not_achieved' -and $r.json.gate_splash.state -eq 'pass') 'app cold_not_achieved, splash pass (the control is the cold reference)'

Write-Host "-Gate without coldstart.json"
$gl = & $cs -Gate -OutDir (Join-Path $tmp 'nothing-here') *>&1 | Out-String
Assert ($LASTEXITCODE -eq 1 -and $gl -match 'FAIL') 'exits 1'

Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
if ($fails) { Write-Host "$fails assertion(s) FAILED"; exit 1 }
Write-Host 'coldstart self-test: all assertions passed'
exit 0
