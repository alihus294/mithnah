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

# the rollover observations (CI run 49243716159: the row "expected 09:02:00" does not exist because the tick before it fired 1.3 s late)
function Row([string]$exp, [string]$act) {
  $e = [DateTimeOffset]::Parse("2026-12-14T$exp+00:00").ToUnixTimeMilliseconds(); $a = [DateTimeOffset]::Parse("2026-12-14T$act+00:00").ToUnixTimeMilliseconds()
  [pscustomobject]@{ expected_ms = $e; actual_ms = $a; late_ms = $a - $e }
}
$until = [DateTimeOffset]::Parse('2026-12-14T09:02:30+00:00').ToUnixTimeMilliseconds()
$real = @((Row '09:01:56' '09:01:56.775'), (Row '09:01:57' '09:01:58.555'), (Row '09:01:59' '09:02:00.337'), (Row '09:02:01' '09:02:01.524'), (Row '09:02:02' '09:02:02.712'))
$o = @(Get-RolloverObservations -Rows $real -UntilMs $until)
Assert ($o.Count -eq 1 -and $o[0].LateMs -eq 337) 'the real failing log: no row expected 09:02:00, the boundary is seen at the tick that fired at 09:02:00.337, 337 ms late'
$exact = @((Row '09:01:58' '09:01:58.100'), (Row '09:01:59' '09:01:59.050'), (Row '09:02:00' '09:02:00.321'), (Row '09:02:01' '09:02:01.010'))
$o = @(Get-RolloverObservations -Rows $exact -UntilMs $until)
Assert ($o.Count -eq 1 -and $o[0].LateMs -eq 321) 'a row expected exactly on the boundary: lateness equals its late_ms'
$gap = @((Row '09:01:58' '09:01:58.100'), (Row '09:01:59' '09:01:59.900'), (Row '09:02:03' '09:02:03.100'))
$o = @(Get-RolloverObservations -Rows $gap -UntilMs $until)
Assert ($o.Count -eq 1 -and $o[0].LateMs -eq 3100) 'a 3 s hole in the log over the boundary counts as 3.1 s late (not hidden, fails the 2 s gate)'
Assert ($o.Count -eq 1 -and -not (Get-RolloverVerdict -Count $o.Count -MaxLateMs $o[0].LateMs -LimitMs 2000).Pass) 'and the verdict for it is a FAIL'
$none = @((Row '09:01:30' '09:01:30.010'), (Row '09:01:31' '09:01:31.010'))
Assert (@(Get-RolloverObservations -Rows $none -UntilMs $until).Count -eq 0) 'a log that ends before the boundary has no observation (the verdict then fails as NO MEASUREMENT)'
Assert (@(Get-RolloverObservations -Rows $real -UntilMs ([DateTimeOffset]::Parse('2026-12-14T09:02:00+00:00').ToUnixTimeMilliseconds())).Count -eq 0) 'a boundary at or after the end of the hog window is not counted'
Assert (@(Get-RolloverObservations -Rows @() -UntilMs $until).Count -eq 0) 'no rows: no observation'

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
