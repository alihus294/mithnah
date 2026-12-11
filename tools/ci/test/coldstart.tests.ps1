# Self-test of tools/ci/coldstart.ps1 (measurement path, JSON, markdown, gate states). Runs anywhere PowerShell runs: the Windows
# platform layer is replaced by coldstart-stub.ps1. CI runs it under pwsh 7 (linux job) and under Windows PowerShell 5.1 (windows job).
#   pwsh -NoProfile -File tools/ci/test/coldstart.tests.ps1
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$cs = Join-Path $here '..\coldstart.ps1'
$stub = Join-Path $here 'coldstart-stub.ps1'
$tmp = Join-Path ([IO.Path]::GetTempPath()) ('coldstart-test-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Force -Path $tmp
$app = Join-Path $tmp 'app'
$null = New-Item -ItemType Directory -Force -Path $app
'x' | Out-File (Join-Path $app 'mithnah.exe')
$env:RUNNER_TEMP = $tmp
$env:GITHUB_STEP_SUMMARY = ''
$fails = 0
function Assert([bool]$ok, [string]$what) {
  if ($ok) { Write-Host "  ok   $what" } else { Write-Host "  FAIL $what"; $script:fails++ }
}
function Measure-Scenario([string]$name) {
  $env:COLDSTART_STUB_SCENARIO = $name
  $out = Join-Path $tmp $name
  $log = & $cs -AppDir $app -OutDir $out -StubScript $stub -SettleMs 0 *>&1 | Out-String
  $mexit = $LASTEXITCODE
  $json = Get-Content (Join-Path $out 'coldstart.json') -Raw | ConvertFrom-Json
  $gl = & $cs -Gate -OutDir $out *>&1 | Out-String
  $gexit = $LASTEXITCODE
  return [pscustomobject]@{ name = $name; out = $out; log = $log; mexit = $mexit; json = $json; gateLog = $gl; gateExit = $gexit }
}

Write-Host "PowerShell $($PSVersionTable.PSVersion)"

Write-Host "scenario pass (purge proven, cold 3.5-3.6 s <= 5 s)"
$r = Measure-Scenario 'pass'
Assert ($r.mexit -eq 0) 'measurement exits 0'
Assert ($r.json.gate.state -eq 'pass') 'gate.state = pass'
Assert (@($r.json.legs.'noexcl-uncapped'.runs).Count -eq 5) '5 cold runs in the leg (the loop that crashed in CI run 48868597018)'
Assert (@($r.json.legs.'noexcl-uncapped'.warm_controls).Count -eq 3) '3 warm controls'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'COLD START GATE: PASS') '-Gate exits 0 and prints PASS'
Assert (Test-Path (Join-Path $r.out 'coldstart.md')) 'coldstart.md written'

Write-Host "scenario fail (purge proven, cold 7.2 s > 5 s)"
$r = Measure-Scenario 'fail'
Assert ($r.mexit -eq 0) 'measurement still exits 0 (the gate step decides)'
Assert ($r.json.gate.state -eq 'fail') 'gate.state = fail'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'COLD START GATE: FAIL') '-Gate exits 1'

foreach ($case in @(
    @{ n = 'purgefailed'; why = 'purge status' },
    @{ n = 'noshrink'; why = 'did not shrink' },
    @{ n = 'nullcounters'; why = 'not readable' },
    @{ n = 'notslower'; why = 'not measurably slower' },
    @{ n = 'notslower-slow'; why = 'not measurably slower' })) {
  Write-Host ("scenario {0} (purge not proven -> cold not achieved)" -f $case.n)
  $r = Measure-Scenario $case.n
  Assert ($r.json.gate.state -eq 'cold_not_achieved') 'gate.state = cold_not_achieved'
  Assert ($r.json.gate.pass -eq $false) 'gate.pass is false (not a pass)'
  Assert ($r.gateExit -eq 0) '-Gate exits 0'
  Assert ($r.gateLog -match 'COLD NOT ACHIEVED' -and $r.gateLog -notmatch 'GATE: PASS') 'says COLD NOT ACHIEVED, never PASS'
  Assert ($r.gateLog -match '::warning') 'emits a ::warning::'
  Assert ($r.gateLog -match [regex]::Escape($case.why)) ("names the reason ('" + $case.why + "')")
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
