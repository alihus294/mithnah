# Self-test of the parser in tools/ci/pbkdf2_timing.ps1:  pwsh -NoProfile -File tools/ci/test/pbkdf2_timing.tests.ps1
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\pbkdf2_timing.ps1')
$fails = 0
function Assert([bool]$ok, [string]$what) { if ($ok) { Write-Host "  ok   $what" } else { Write-Host "  FAIL $what"; $script:fails++ } }
$t = Read-Pbkdf2Timing "********* Start testing *********`nQINFO : TestSecurityPbkdf2::timing120k() event=pbkdf2.timing iterations=120000 runs=3 mean_ms=187.3`nPASS   : x"
Assert ($t -and $t.iterations -eq 120000 -and $t.runs -eq 3 -and $t.mean_ms -eq 187.3) 'reads the QtTest info line'
$t = Read-Pbkdf2Timing "event=pbkdf2.timing iterations=1 runs=3 mean_ms=1.0`nevent=pbkdf2.timing iterations=120000 runs=3 mean_ms=612"
Assert ($t.iterations -eq 120000 -and $t.mean_ms -eq 612) 'last line wins, integer ms accepted'
Assert ($null -eq (Read-Pbkdf2Timing 'PASS : nothing here')) 'no line -> null (the caller fails the step)'
Assert (Test-Pbkdf2Limit 145 500) 'ruling 170: 145 ms is inside the 500 ms limit'
Assert (Test-Pbkdf2Limit 500 500) 'exactly the limit passes'
Assert (-not (Test-Pbkdf2Limit 500.5 500)) 'ruling 170: above the limit the gate fails (red control)'
if ($fails) { Write-Host "$fails assertion(s) FAILED"; exit 1 }
Write-Host 'pbkdf2_timing self-test: all assertions passed'
exit 0
