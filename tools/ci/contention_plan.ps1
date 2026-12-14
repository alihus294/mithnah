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
