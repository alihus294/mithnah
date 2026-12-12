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
$env:RUNNER_TEMP = $tmp
$env:GITHUB_STEP_SUMMARY = ''
$fails = 0
function Assert([bool]$ok, [string]$what) {
  if ($ok) { Write-Host "  ok   $what" } else { Write-Host "  FAIL $what"; $script:fails++ }
}
function Measure-Scenario([string]$name, [bool]$RequireSplash = $false) {
  $env:COLDSTART_STUB_SCENARIO = $name
  $out = Join-Path $tmp $name
  $extra = @{}; if ($RequireSplash) { $extra['RequireSplash'] = $true }
  $log = & $cs -AppDir $app -OutDir $out -StubScript $stub -SettleMs 0 @extra *>&1 | Out-String
  $mexit = $LASTEXITCODE
  $json = Get-Content (Join-Path $out 'coldstart.json') -Raw | ConvertFrom-Json
  $gl = & $cs -Gate -OutDir $out *>&1 | Out-String
  $gexit = $LASTEXITCODE
  return [pscustomobject]@{ name = $name; out = $out; log = $log; mexit = $mexit; json = $json; gateLog = $gl; gateExit = $gexit }
}

Write-Host "PowerShell $($PSVersionTable.PSVersion)"

Write-Host "scenario pass (purge proven, cold 3.5 s <= 10 s, warm 0.6 s <= 1 s, splash 0.9 s <= 1.5 s)"
$r = Measure-Scenario 'pass'
Assert ($r.mexit -eq 0) 'measurement exits 0'
Assert ($r.json.gate.state -eq 'pass') 'cold gate.state = pass'
Assert ($r.json.gate_warm.state -eq 'pass') 'warm gate.state = pass'
Assert ($r.json.gate_splash.state -eq 'pass') 'splash gate.state = pass'
Assert (@($r.json.legs.'noexcl-uncapped'.runs).Count -eq 5) '5 cold runs in the leg (the loop that crashed in CI run 48868597018)'
Assert (@($r.json.legs.'noexcl-uncapped'.warm_controls).Count -eq 3) '3 warm controls'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'COLD APP GATE: PASS' -and $r.gateLog -match 'WARM APP GATE: PASS' -and $r.gateLog -match 'SPLASH GATE: PASS') '-Gate exits 0 and prints three PASS lines'
Assert (Test-Path (Join-Path $r.out 'coldstart.md')) 'coldstart.md written'
Assert (($r.json.splash.method) -match 'stub') 'splash method recorded'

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

Write-Host "scenario splash-slow (cold splash 2.4 s > 1.5 s)"
$r = Measure-Scenario 'splash-slow'
Assert ($r.json.gate_splash.state -eq 'fail') 'splash gate.state = fail'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'SPLASH GATE: FAIL') '-Gate exits 1'

Write-Host "scenario splash-none (no splash window), without and with -RequireSplash"
$r = Measure-Scenario 'splash-none'
Assert ($r.json.gate_splash.state -eq 'not_measured') 'splash gate.state = not_measured'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'SPLASH GATE: NOT MEASURED' -and $r.gateLog -notmatch 'SPLASH GATE: PASS' -and $r.gateLog -match '::warning') '-Gate exits 0 with a warning, never PASS'
$r = Measure-Scenario 'splash-none' $true
Assert ($r.json.gate_splash.state -eq 'fail') 'with -RequireSplash: fail'
Assert ($r.gateExit -eq 1) '-Gate exits 1 (the requirement is stored in coldstart.json and survives the re-evaluation)'

Write-Host "scenario splash-notslower (cold == warm: not proven cold)"
$r = Measure-Scenario 'splash-notslower'
Assert ($r.json.gate_splash.state -eq 'cold_not_achieved') 'splash gate.state = cold_not_achieved'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'SPLASH GATE: COLD NOT ACHIEVED' -and $r.gateLog -match '::warning') '-Gate exits 0 with a warning'

Write-Host "scenario splash-slow-notslower (2 s, cold == warm: over the limit fails even though cold is not proven)"
$r = Measure-Scenario 'splash-slow-notslower'
Assert ($r.json.gate_splash.state -eq 'fail') 'splash gate.state = fail'
Assert ($r.json.gate_splash.purge_proven -eq $false) 'and the purge was indeed not proven'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'SPLASH GATE: FAIL') '-Gate exits 1'

Write-Host "no launcher.exe in the staged tree"
Remove-Item (Join-Path $stage 'launcher.exe')
$r = Measure-Scenario 'pass'
Assert ($r.json.gate_splash.state -eq 'not_measured') 'splash gate.state = not_measured'
$r = Measure-Scenario 'pass' $true
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.gateExit -eq 1) 'with -RequireSplash: fail'
'x' | Out-File (Join-Path $stage 'launcher.exe')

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

Write-Host "-Gate without coldstart.json"
$gl = & $cs -Gate -OutDir (Join-Path $tmp 'nothing-here') *>&1 | Out-String
Assert ($LASTEXITCODE -eq 1 -and $gl -match 'FAIL') 'exits 1'

Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
if ($fails) { Write-Host "$fails assertion(s) FAILED"; exit 1 }
Write-Host 'coldstart self-test: all assertions passed'
exit 0
