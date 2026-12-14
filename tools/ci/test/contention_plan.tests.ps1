# Self-test of tools/ci/contention_plan.ps1:  pwsh -NoProfile -File tools/ci/test/contention_plan.tests.ps1
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\contention_plan.ps1')
$fails = 0
function Assert([bool]$ok, [string]$what) { if ($ok) { Write-Host "  ok   $what" } else { Write-Host "  FAIL $what"; $script:fails++ } }

# every second of a minute: the run always contains a minute boundary that the app (ticking from 20 s after the start) is under the hog for, and fits 150 s
$bad = 0; $maxApp = 0
foreach ($s in 0..59) {
  foreach ($ms in 0, 500, 999) {
    $now = 1700000000000 - (1700000000000 % 60000) + $s * 1000 + $ms        # a unix ms that is s.ms seconds into a minute
    $p = Get-ContentionPlan -NowMs $now -MinHogSeconds 70 -RecoverSeconds 25
    $boundaryAfterStartS = 60 - $s - ($ms / 1000.0); if ($boundaryAfterStartS -lt 20) { $boundaryAfterStartS += 60 }
    $coversBoundary = ($p.HogSeconds -ge $boundaryAfterStartS + 10) -and ($p.RolloverInSeconds -ge $boundaryAfterStartS)
    if (-not $p.Ok -or -not $coversBoundary -or $p.AppSeconds -gt 150 -or $p.HogSeconds -lt 70) { $bad++; Write-Host "    bad plan at second $s.$ms : $($p | ConvertTo-Json -Compress)" }
    if ($p.AppSeconds -gt $maxApp) { $maxApp = $p.AppSeconds }
  }
}
Assert ($bad -eq 0) 'for every start second: the hog covers a minute boundary plus a 10 s tail, the whole run is within 150 s, the old 70 s minimum is kept'
Assert ($maxApp -le 150) "the longest run over all start seconds is $maxApp s (bound 150 s)"
$p = Get-ContentionPlan -NowMs (1700000000000 - (1700000000000 % 60000) + 30000) -MinHogSeconds 70 -RecoverSeconds 25
Assert ($p.HogSeconds -eq 70 -and $p.AppSeconds -eq 95 -and $p.RolloverInSeconds -eq 30) 'boundary 30 s away: the old 70 s hog + 25 s recovery is enough'
$p = Get-ContentionPlan -NowMs (1700000000000 - (1700000000000 % 60000) + 41000) -MinHogSeconds 70 -RecoverSeconds 25
Assert ($p.RolloverInSeconds -eq 79 -and $p.HogSeconds -eq 89) 'boundary 19 s away (before the app ticks): the NEXT boundary, 79 s away, is the one planned for'
$p = Get-ContentionPlan -NowMs 1700000000000 -MinHogSeconds 70 -RecoverSeconds 100
Assert (-not $p.Ok) 'a recovery that cannot fit the 150 s bound is reported, not silently cut'

# the verdict
$v = Get-RolloverVerdict -Count 0 -MaxLateMs $null -LimitMs 2000
Assert ((-not $v.Pass) -and $v.Value -match 'NO MEASUREMENT' -and $v.Value -match 'rollovers seen: 0') 'zero rollovers: FAIL with a message that says the measurement did not happen'
$v = Get-RolloverVerdict -Count 0 -MaxLateMs 5 -LimitMs 2000
Assert (-not $v.Pass) 'zero rollovers fail even with a late value present'
$v = Get-RolloverVerdict -Count 1 -MaxLateMs 120 -LimitMs 2000
Assert ($v.Pass -and $v.Value -eq '120 (rollovers seen: 1)') 'one rollover 120 ms late: pass'
$v = Get-RolloverVerdict -Count 2 -MaxLateMs 2000 -LimitMs 2000
Assert ($v.Pass) 'exactly the limit passes'
$v = Get-RolloverVerdict -Count 2 -MaxLateMs 2001 -LimitMs 2000
Assert (-not $v.Pass) 'above the limit fails (red control)'
if ($fails) { Write-Host "$fails assertion(s) FAILED"; exit 1 }
Write-Host 'contention_plan self-test: all assertions passed'
exit 0
