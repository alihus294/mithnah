# Plan and verdict of the footprint contention measurement (rulings 223-224). Windows PowerShell 5.1 compatible. Dot-sourced by footprint.ps1;
# self-test: pwsh -NoProfile -File tools/ci/test/contention_plan.tests.ps1
#
# The gate "the minute rollover is at most 2 s late while a CPU hog shares the capped job" needs a tick on a minute boundary (expected_ms / 1000 % 60 == 0) to
# happen WHILE the hog runs. A fixed 70 s hog saw one in about 90% of the runs (CI run 49179349352: 77 ticks, "rollovers seen: 0", a gate that read as a
# failure of the app). So the hog is planned from the clock: it runs until the first minute boundary the app can tick across, plus a tail, bounded at 150 s.

function Get-ContentionPlan {
  param([long]$NowMs, [int]$MinHogSeconds, [int]$RecoverSeconds, [int]$StartupSlackSeconds = 20, [int]$TailSeconds = 10, [int]$MaxSeconds = 150)
  # first boundary strictly after now; one that comes before the app has started ticking (startup under the cap) is not counted: the next one is
  $toBoundaryMs = 60000 - ($NowMs % 60000)
  if ($toBoundaryMs -lt ($StartupSlackSeconds * 1000)) { $toBoundaryMs += 60000 }
  $rolloverIn = [int][math]::Ceiling($toBoundaryMs / 1000.0)
  $hog = [math]::Max($MinHogSeconds, $rolloverIn + $TailSeconds)
  $ok = (($hog + $RecoverSeconds) -le $MaxSeconds)
  [pscustomobject]@{ Ok = $ok; HogSeconds = [int]$hog; AppSeconds = [int]($hog + $RecoverSeconds); RolloverInSeconds = $rolloverIn; MaxSeconds = $MaxSeconds }
}

function Get-RolloverVerdict {
  param([int]$Count, $MaxLateMs, [double]$LimitMs)
  # zero rollovers is a measurement that did not happen: a FAIL with its own words, never a pass and never a bare empty value
  if ($Count -lt 1 -or $null -eq $MaxLateMs) {
    return [pscustomobject]@{ Pass = $false; Value = 'NO MEASUREMENT: no minute-rollover tick was logged while the hog ran (rollovers seen: 0); the lateness at a rollover was not measured. This is a failed measurement, not a pass' }
  }
  [pscustomobject]@{ Pass = ([double]$MaxLateMs -le $LimitMs); Value = "$MaxLateMs (rollovers seen: $Count)" }
}

function Get-RolloverObservations {
  # What the tick log says about each minute boundary inside [first tick, $UntilMs). The log is NOT one row per second: the probe (app/shell/run_probe.cpp)
  # sets the next expected tick to the next whole second after the one that just fired, so a tick that fires 1 s or more late makes the second after it
  # vanish from the log (CI run 49243716159, windows job 151496241336: expected 09:01:59 fired at 09:02:00.337, the next row is 09:02:01, there is no row
  # "expected 09:02:00", and a gate that looked for that row saw 0 rollovers; about one second in five is missing under the hog). The rollover is therefore
  # the FIRST tick that fired at or after the boundary, and its lateness is that tick's actual time minus the boundary: identical to late_ms for a row
  # that was expected exactly on the boundary, and the honest (never smaller) number when the boundary second has no row.
  param($Rows, [long]$UntilMs)
  $out = @()
  if (-not $Rows -or @($Rows).Count -lt 2) { return $out }
  $act = @($Rows | ForEach-Object { [long]$_.actual_ms })
  $b = ([math]::Floor($act[0] / 60000) + 1) * 60000          # the first boundary after the app's first tick
  while ($b -lt $UntilMs -and $b -le $act[$act.Count - 1]) {
    $i = 0; while ($act[$i] -lt $b) { $i++ }                 # exists: $b <= the last actual
    $out += [pscustomobject]@{ BoundaryMs = [long]$b; TickActualMs = $act[$i]; LateMs = [double]($act[$i] - $b) }
    $b += 60000
  }
  return $out
}
