<#
 Cold / warm start measurement and the ruling-1 / ruling-3 gates (Phase 2 ruling 8, work order F-A; PHASE4-6-ORDERS ruling 1 + 15, work order 6C;
 PHASE7-RULINGS-1 ruling 3, wave 1b).
 Windows PowerShell 5.1 compatible (CI: shell: powershell, as admin).
 Usage: powershell -File coldstart.ps1 -AppDir stage\app -OutDir out-ci\coldstart -ControlExe ci-control\splash_control.exe [-Runs 5] [-RequireSplash]
                                        [-RequireLauncherPhases]
        powershell -File coldstart.ps1 -Gate -OutDir out-ci\coldstart          (re-evaluate an existing coldstart.json)
 Measures process creation -> first paint (outside the app, like footprint.ps1) of the staged mithnah.exe in four legs, -Runs cold runs each
 (+ -WarmRuns deliberately warm runs per leg as a control):
     defender exclusion OFF | ON   x   uncapped | capped (Job Object: 1 core, 10% of one core, 512 MB, as the wall PC is simulated)
 and, when the staged tree has a launcher.exe next to app\ (-StageDir, default: the parent of -AppDir), the launcher's SPLASH, measured in
 PAIRS with a CONTROL program (see below).
 "Cold" means: a fresh copy of the tree in a NEW directory (no path-keyed scan result or cache) AND the OS standby (file cache) list purged
 right before the launch (NtSetSystemInformation SystemMemoryListInformation, documented behaviour used by RAMMap/EmptyStandbyList; no download).
 Qt's own font database reads C:\Windows\Fonts on the first text draw; that folder is NOT copied and NOT excluded, so it is cold only through the purge.
 Defender legs: real-time protection state and the exclusion list are recorded; if real-time protection is off, the legs are reported as
 "not distinguishable" instead of claiming a difference. Exclusion = the directory holding the app copies (what an operator could set).

 TIMING-FILE CONTRACT (launcher.exe and the control program implement the same file; the launcher side is wave 1b's launcher commit):
   Started as   <exe> --launcher-splash-only "--launcher-splash-timing=<file>"      (env MITHNAH_SPLASH_TIMING=<file> does the same)
   the program paints its splash/window, appends to <file>, and exits 0 right after the first paint (2 when it never painted).
   The file has ONE `key=value` per line (CRLF or LF), every value a whole number of milliseconds FROM THE CREATION OF THE PROCESS
   (GetProcessTimes, so loader time counts):
     main_entry_ms=         the first statement of wWinMain
     window_created_ms=     CreateWindowExW returned
     splash_painted_ms=     the first paint finished and GDI flushed          (exists in the launcher today; the other two do not yet)
   A key may be missing (phase not reached or not implemented yet); never write a placeholder such as 0. When a key appears twice, the LAST
   one wins. Unknown keys are ignored. The measurement reads exactly these three names (tools/ci/coldstart-win.ps1, Invoke-SplashLaunch).

 THE CONTROL (ruling 3): tools/ci/control/splash_control.c, a minimal static Win32 exe (one window, solid fill, no Qt, no C++ runtime), built in CI with
 the same MinGW 8.1 and static flags as launcher.exe (tools/ci/build_control.ps1) and NEVER staged or shipped (a -ControlExe inside the staged tree is
 refused). It writes the same three keys. Each splash leg run is a PAIR: one cold launcher run and one cold control run, each from a fresh copy in a new
 directory with its own purge right before the launch; which of the two goes first alternates (pair 1 launcher first, pair 2 control first, ...), so the
 order cannot favour one side. Warm runs of both are measured as references only.

 GATES. Four independent gates, each with its own state in coldstart.json:
   gate         COLD app first paint: the MEDIAN of the runs of every proven uncapped leg must be <= -GateMs (10 s). The cold max is REPORTED, not gated.
   gate_warm    WARM app first paint: the median of the warm controls of every uncapped leg must be <= -WarmGateMs (1 s). Needs no purge.
   gate_splash  (ruling 3 a) PER PAIR: cold launcher splash <= cold control splash + -SplashDeltaMs (300 ms). Every pair is judged, none is dropped,
                re-run or averaged: the ruling says per pair and this implements it as written. The slowest pair and the median delta are printed,
                with each pair's order, so a systematic order effect or one noisy pair is visible in the log. The ABSOLUTE cold splash figures
                (launcher and control) are REPORTED, not gated (this gate replaces the old 1500 ms absolute limit).
   gate_phase   (ruling 3 b) wWinMain entry -> first paint (splash_painted_ms - main_entry_ms) of the cold launcher runs: the SLOWEST run must be
                <= -PhaseGateMs (200 ms). Needs main_entry_ms from the launcher; until the launcher writes it the state is not_measured (a warning,
                not a pass, not a crash), and -RequireLauncherPhases turns not_measured into a FAIL (ci.yml leaves it off until wave 1b's launcher
                commit lands, then turns it on). window_created_ms is reported (entry -> window, window -> paint) but not gated.
 Splash states: pass | fail | cold_not_achieved | not_measured.
   not_measured   no splash window was seen at all (a warning; -RequireSplash turns it into a fail), or for gate_phase the launcher wrote no phases.
   fail           a launcher or control run never painted; the control is missing (-ControlExe absent: without it the differential cannot be computed
                  and a launcher that is slow could pass unnoticed, so this is never a pass); a pair is over the delta; a phase is over its limit.
                  Over-limit fails WITHOUT purge proof (a launch that was not cold cannot be slower than a true cold one).
   cold_not_achieved   nothing is over a limit but the purge was not proven for the runs involved: numbers reported, neither pass nor fail.
 The purge of the SPLASH runs is proven when, for EVERY cold run of launcher and control: purge_standby_status == 0 and the standby size before AND
 after both read and after < before. (The app gates additionally require cold to be measurably slower than warm, criterion 3 below; the splash pairs do
 not: a ~1 MB exe may never be that much slower cold, and the control is the cold reference. The cold/warm figures are printed for information.)
 When the purge is not proven the output says so in words (COLD NOT ACHIEVED + the reason per run + a ::warning::); a pass is never printed then.
 A leg's purge for the APP gates is proven when ALL hold:
   (1) every cold run: purge_standby_status == 0 (NTSTATUS success),
   (2) every cold run: standby size before AND after both read (not null) and after < before (the standby list really shrank),
   (3) cold is measurably slower than the warm control: cold median >= warm median x MinColdOverWarmRatio AND cold median - warm median >= MinColdOverWarmMs.
 States of the app gates: pass | fail | cold_not_achieved (cold gate only: no leg has a proven purge: numbers reported, neither pass nor fail).
 A cold leg in which some run never painted is a fail (the app is broken; independent of the purge).
 Measuring always exits 0 after writing coldstart.json; -Gate exits 1 only when some gate state is fail, prints every state, and emits ::warning::
 for cold_not_achieved and not_measured (never the word PASS for them). The CI step runs LAST in the windows job, so none of the other evidence is skipped.
 Platform access (memory lists, Defender, process launch) lives in coldstart-win.ps1; -StubScript replaces it for tools/ci/test/coldstart.tests.ps1.
#>
param(
  [string]$AppDir = 'stage\app',
  [string]$OutDir = 'out-ci\coldstart',
  [int]$Runs = 5,
  [int]$WarmRuns = 3,
  [int]$GateMs = 10000,
  [int]$WarmGateMs = 1000,
  [int]$SplashDeltaMs = 300,
  [int]$PhaseGateMs = 200,
  [int]$SplashRuns = 5,
  [string]$StageDir = '',
  [string]$ControlExe = '',
  [switch]$RequireSplash,
  [switch]$RequireLauncherPhases,
  [double]$MinColdOverWarmRatio = 1.25,
  [int]$MinColdOverWarmMs = 150,
  [int]$SettleMs = 300,
  [string]$StubScript = '',
  [switch]$Gate
)
$ErrorActionPreference = 'Stop'
$UncappedLegs = @('noexcl-uncapped', 'excl-uncapped')

function Get-Median($Values) {
  $v = @($Values | Where-Object { $_ -ne $null } | Sort-Object)
  if ($v.Count -eq 0) { return $null }
  return $v[[math]::Floor(($v.Count - 1) / 2)]
}

# One cold run's purge proof (criteria 1 and 2). $null standby readings are NOT numbers ($null -lt 5 is true in PowerShell).
function Test-RunPurge($Run) {
  $c = $Run.cache_purge
  if ($null -eq $c) { return 'no cache_purge record' }
  if ($null -eq $c.purge_standby_status) { return 'purge status missing' }
  if ([int64]$c.purge_standby_status -ne 0) { return ('purge status 0x{0:X} (not success)' -f [int64]$c.purge_standby_status) }
  if ($null -eq $c.standby_mb_before -or $null -eq $c.standby_mb_after) { return 'standby size not readable (performance counters)' }
  if (-not ([double]$c.standby_mb_after -lt [double]$c.standby_mb_before)) { return ('standby did not shrink ({0} -> {1} MB)' -f $c.standby_mb_before, $c.standby_mb_after) }
  return $null
}

# One leg's proof that its cold runs were really cold (criteria 1-3). $Leg: an ordered hashtable of the measurement or the PSCustomObject read back
# from coldstart.json. $Leg.runs[].cache_purge, $Leg.cold_ms_outside_sorted, $Leg.warm_ms_outside_sorted, $Leg.all_runs_painted.
function Get-LegEval($Leg, [double]$Ratio, [int]$MinDiff) {
  $why = @()
  $cold = @($Leg.runs | Where-Object { $_ -ne $null })
  foreach ($r in $cold) {
    $p = Test-RunPurge $r
    if ($p) { $why += ('{0}: {1}' -f $r.tag, $p) }
  }
  $coldMs = @($Leg.cold_ms_outside_sorted | Where-Object { $_ -ne $null })
  $warmMs = @($Leg.warm_ms_outside_sorted | Where-Object { $_ -ne $null })
  $coldMedian = Get-Median $coldMs
  $warmMedian = Get-Median $warmMs
  if ($null -eq $coldMedian -or $null -eq $warmMedian) { $why += 'no cold or no warm first-paint reading to compare' }
  elseif (-not ($coldMedian -ge ($warmMedian * $Ratio) -and ($coldMedian - $warmMedian) -ge $MinDiff)) {
    $why += ('cold not measurably slower than warm (cold median {0} ms, warm median {1} ms; needs >= x{2} and >= +{3} ms)' -f $coldMedian, $warmMedian, $Ratio, $MinDiff)
  }
  $max = $null
  if ($coldMs.Count) { $max = ($coldMs | Measure-Object -Maximum).Maximum }
  return [ordered]@{ purge_proven = ($why.Count -eq 0); not_proven_because = $why; all_runs_painted = [bool]$Leg.all_runs_painted
    cold_median_ms = $coldMedian; cold_max_ms = $max; warm_median_ms = $warmMedian }
}

# COLD app first paint (ruling 1): median over the runs of every proven uncapped leg <= Limit; the max is reported only.
function Get-ColdGate($Legs, [int]$Limit, [double]$Ratio, [int]$MinDiff) {
  $eval = [ordered]@{}
  $unpainted = @(); $gated = @(); $medians = @(); $maxes = @()
  foreach ($name in $UncappedLegs) {
    $e = Get-LegEval $Legs.$name $Ratio $MinDiff
    if (-not $e.all_runs_painted) { $unpainted += $name }
    $eval[$name] = $e
    if ($e.purge_proven) { $gated += $name; if ($null -ne $e.cold_median_ms) { $medians += $e.cold_median_ms }; if ($null -ne $e.cold_max_ms) { $maxes += $e.cold_max_ms } }
  }
  $worstMedian = $null; if ($medians.Count) { $worstMedian = ($medians | Measure-Object -Maximum).Maximum }
  $maxAll = $null; if ($maxes.Count) { $maxAll = ($maxes | Measure-Object -Maximum).Maximum }
  if ($unpainted.Count) { $state = 'fail' }
  elseif ($gated.Count -eq 0) { $state = 'cold_not_achieved' }
  elseif ($null -ne $worstMedian -and $worstMedian -le $Limit) { $state = 'pass' }
  else { $state = 'fail' }
  return [ordered]@{ state = $state; pass = ($state -eq 'pass'); limit_ms = $Limit
    metric = 'uncapped cold first paint, process creation to first paint: MEDIAN of the runs, worst over the uncapped legs whose purge is proven (the max is reported, not gated)'
    gated_legs = $gated; unpainted_legs = $unpainted; uncapped_cold_median_ms = $worstMedian; uncapped_cold_max_ms = $maxAll; legs = $eval
    criteria = [ordered]@{ min_cold_over_warm_ratio = $Ratio; min_cold_over_warm_ms = $MinDiff } }
}

# WARM app first paint (ruling 1): the warm controls of every uncapped leg, median per leg, worst leg <= Limit. No purge involved.
function Get-WarmGate($Legs, [int]$Limit) {
  $perLeg = [ordered]@{}
  $worst = $null; $missing = @()
  foreach ($name in $UncappedLegs) {
    $m = Get-Median @($Legs.$name.warm_ms_outside_sorted)
    $perLeg[$name] = $m
    if ($null -eq $m) { $missing += $name } elseif ($null -eq $worst -or $m -gt $worst) { $worst = $m }
  }
  $state = 'pass'
  if ($missing.Count -or $null -eq $worst) { $state = 'fail' } elseif ($worst -gt $Limit) { $state = 'fail' }
  return [ordered]@{ state = $state; pass = ($state -eq 'pass'); limit_ms = $Limit
    metric = 'uncapped WARM first paint, median of the warm controls per leg, worst leg'
    warm_median_ms_per_leg = $perLeg; worst_warm_median_ms = $worst; legs_without_a_reading = $missing }
}

# ---- launcher splash gates (ruling 3) ------------------------------------------------------------------------------
# The splash data (coldstart.json "splash"): measured, control_measured, pairs[] = { index, order, launcher = run, control = run or $null },
# warm_controls (launcher), control_warm_controls. A run = { tag, kind, first_paint_ms_outside (the number the gates use), method, main_entry_ms,
# window_created_ms, splash_painted_ms (the timing-file keys, $null when missing), cache_purge }.

# Purge proof of the splash runs: criteria 1 and 2 of Test-RunPurge on every cold run given. Returns the list of problems (empty = proven).
function Get-PurgeProblems($Runs, [string]$Who) {
  $why = @()
  foreach ($r in @($Runs | Where-Object { $_ -ne $null })) {
    $p = Test-RunPurge $r
    if ($p) { $why += ('{0} {1}: {2}' -f $Who, $r.tag, $p) }
  }
  return $why
}

function Test-NoSplashSeen($Splash) {
  if ($null -eq $Splash -or -not $Splash.measured) { return $true }
  $seen = @(@($Splash.pairs) | Where-Object { $_ -and $_.launcher -and $null -ne $_.launcher.first_paint_ms_outside })
  return ($seen.Count -eq 0)
}

# Ruling 3 (a): per pair, cold launcher splash <= cold control splash + Limit. The absolute cold figures are reported, never gated.
function Get-SplashGate($Splash, [int]$Limit, [bool]$Require) {
  $metric = ('per pair: cold launcher splash (process creation to first paint) <= cold control splash + {0} ms; the absolute figures are reported, not gated' -f $Limit)
  if (Test-NoSplashSeen $Splash) {
    $state = if ($Require) { 'fail' } else { 'not_measured' }
    return [ordered]@{ state = $state; pass = $false; limit_ms = $Limit; require = $Require; metric = $metric
      reason = 'no splash window was seen (no launcher.exe in the staged tree, or the launcher shows no window yet)' }
  }
  $pairs = @($Splash.pairs | Where-Object { $_ -ne $null })
  $detail = @(); $over = @(); $ctlUnpainted = @(); $launcherUnpainted = @(); $deltas = @(); $lms = @(); $cms = @(); $ctlRuns = @(); $launcherRuns = @(); $mismatch = @()
  foreach ($pr in $pairs) {
    $l = $pr.launcher; $c = $pr.control
    $lm = if ($l) { $l.first_paint_ms_outside } else { $null }
    $cm = if ($c) { $c.first_paint_ms_outside } else { $null }
    if ($l) { $launcherRuns += $l }
    if ($c) { $ctlRuns += $c }
    $delta = $null
    if ($null -ne $lm) { $lms += $lm } else { $launcherUnpainted += $pr.index }
    if ($null -ne $cm) { $cms += $cm } else { $ctlUnpainted += $pr.index }
    if ($null -ne $lm -and $null -ne $cm) {
      $delta = [int]$lm - [int]$cm
      $deltas += $delta
      if ($delta -gt $Limit) { $over += $pr.index }
      if ($l.method -ne $c.method) { $mismatch += $pr.index }
    }
    $detail += [ordered]@{ index = $pr.index; order = $pr.order; launcher_ms = $lm; control_ms = $cm; delta_ms = $delta
      over_limit = ($null -ne $delta -and $delta -gt $Limit) }
  }
  $why = @()
  $why += @(Get-PurgeProblems $launcherRuns 'launcher')
  $why += @(Get-PurgeProblems $ctlRuns 'control')
  $why = @($why | Where-Object { $_ })
  $controlMeasured = [bool]$Splash.control_measured
  $reason = $null
  if (-not $controlMeasured) {
    $state = 'fail'
    $reason = 'there is no control program (-ControlExe missing or not found): the launcher cannot be compared with anything, so this is not a pass'
  }
  elseif ($ctlUnpainted.Count) { $state = 'fail'; $reason = ('the control never painted in pair(s) {0}: the differential cannot be computed, so this is not a pass' -f ($ctlUnpainted -join ', ')) }
  elseif ($launcherUnpainted.Count) { $state = 'fail'; $reason = ('the launcher splash never painted in pair(s) {0}' -f ($launcherUnpainted -join ', ')) }
  elseif ($over.Count) { $state = 'fail'; $reason = ('pair(s) {0} over the limit: launcher slower than the control by more than {1} ms' -f ($over -join ', '), $Limit) }
  elseif ($why.Count) { $state = 'cold_not_achieved' }
  else { $state = 'pass' }
  $maxDelta = $null; if ($deltas.Count) { $maxDelta = ($deltas | Measure-Object -Maximum).Maximum }
  $medDelta = Get-Median $deltas
  $lmax = $null; if ($lms.Count) { $lmax = ($lms | Measure-Object -Maximum).Maximum }
  $cmax = $null; if ($cms.Count) { $cmax = ($cms | Measure-Object -Maximum).Maximum }
  return [ordered]@{ state = $state; pass = ($state -eq 'pass'); limit_ms = $Limit; require = $Require; metric = $metric; reason = $reason
    control_measured = $controlMeasured; pairs = $detail; max_delta_ms = $maxDelta; median_delta_ms = $medDelta; pairs_over_limit = $over
    launcher_cold_median_ms = (Get-Median $lms); launcher_cold_max_ms = $lmax; control_cold_median_ms = (Get-Median $cms); control_cold_max_ms = $cmax
    launcher_warm_median_ms = (Get-Median @(@($Splash.warm_controls) | ForEach-Object { if ($_) { $_.first_paint_ms_outside } }))
    control_warm_median_ms = (Get-Median @(@($Splash.control_warm_controls) | ForEach-Object { if ($_) { $_.first_paint_ms_outside } }))
    pairs_with_different_methods = $mismatch
    purge_proven = ($why.Count -eq 0); not_proven_because = $why }
}

# Ruling 3 (b): wWinMain entry -> first paint of the cold launcher runs (splash_painted_ms - main_entry_ms), slowest run <= Limit.
function Get-PhaseGate($Splash, [int]$Limit, [bool]$Require, [bool]$RequirePhases) {
  $metric = ('cold launcher: main_entry_ms to splash_painted_ms (timing file), slowest cold run <= {0} ms' -f $Limit)
  if (Test-NoSplashSeen $Splash) {
    $state = if ($Require -or $RequirePhases) { 'fail' } else { 'not_measured' }
    return [ordered]@{ state = $state; pass = $false; limit_ms = $Limit; require = $RequirePhases; metric = $metric
      reason = 'no splash window was seen, so there are no launcher phases' }
  }
  $runs = @(@($Splash.pairs) | Where-Object { $_ -and $_.launcher } | ForEach-Object { $_.launcher })
  $phase = @(); $missing = @(); $toWindow = @(); $toPaint = @()
  foreach ($r in $runs) {
    if ($null -ne $r.main_entry_ms -and $null -ne $r.splash_painted_ms) {
      $phase += ([int]$r.splash_painted_ms - [int]$r.main_entry_ms)
      if ($null -ne $r.window_created_ms) { $toWindow += ([int]$r.window_created_ms - [int]$r.main_entry_ms); $toPaint += ([int]$r.splash_painted_ms - [int]$r.window_created_ms) }
    } else { $missing += $r.tag }
  }
  if ($phase.Count -eq 0) {
    $state = if ($RequirePhases) { 'fail' } else { 'not_measured' }
    return [ordered]@{ state = $state; pass = $false; limit_ms = $Limit; require = $RequirePhases; metric = $metric
      reason = 'the launcher wrote no main_entry_ms / splash_painted_ms pair to its timing file (the launcher side of the timing-file contract is not implemented yet)' }
  }
  $why = @(Get-PurgeProblems $runs 'launcher')
  $max = ($phase | Measure-Object -Maximum).Maximum
  $reason = $null
  if ($missing.Count) { $state = 'fail'; $reason = ('some cold runs wrote no phases ({0}) while others did: the launcher writes them on every run' -f ($missing -join ', ')) }
  elseif ($max -gt $Limit) { $state = 'fail'; $reason = ('slowest cold run needs {0} ms from wWinMain to the first paint (limit {1} ms)' -f $max, $Limit) }
  elseif ($why.Count) { $state = 'cold_not_achieved' }
  else { $state = 'pass' }
  return [ordered]@{ state = $state; pass = ($state -eq 'pass'); limit_ms = $Limit; require = $RequirePhases; metric = $metric; reason = $reason
    phase_cold_max_ms = $max; phase_cold_median_ms = (Get-Median $phase); entry_to_window_median_ms = (Get-Median $toWindow); window_to_paint_median_ms = (Get-Median $toPaint)
    runs_without_phases = $missing; purge_proven = ($why.Count -eq 0); not_proven_because = $why }
}

function Write-GateResult($g, $gw, $gs, $gp) {
  switch ($g.state) {
    'pass' { Write-Host ("COLD APP GATE: PASS - uncapped cold first paint median = {0} ms (limit {1} ms; max {2} ms reported), purge proven on: {3}" -f $g.uncapped_cold_median_ms, $g.limit_ms, $g.uncapped_cold_max_ms, ($g.gated_legs -join ', ')) }
    'fail' {
      if (@($g.unpainted_legs).Count) { Write-Host ("COLD APP GATE: FAIL - the app never painted in some cold runs of: {0}" -f (@($g.unpainted_legs) -join ', ')) }
      else { Write-Host ("COLD APP GATE: FAIL - uncapped cold first paint median = {0} ms (limit {1} ms; max {2} ms reported), purge proven on: {3}" -f $g.uncapped_cold_median_ms, $g.limit_ms, $g.uncapped_cold_max_ms, (@($g.gated_legs) -join ', ')) }
    }
    default {
      Write-Host "COLD APP GATE: COLD NOT ACHIEVED - the file-cache purge could not be proven, so this is not a pass and not a fail."
      foreach ($k in $UncappedLegs) { $l = $g.legs.$k; foreach ($w in @($l.not_proven_because)) { Write-Host ("  {0}: {1}" -f $k, $w) } }
      Write-Host "::warning title=cold start gate::cold not achieved - the cold first paint was NOT verified on this runner (see coldstart.json, gate.legs)"
    }
  }
  if ($gw.state -eq 'pass') { Write-Host ("WARM APP GATE: PASS - warm first paint median = {0} ms (limit {1} ms)" -f $gw.worst_warm_median_ms, $gw.limit_ms) }
  else { Write-Host ("WARM APP GATE: FAIL - warm first paint median = {0} ms (limit {1} ms; legs without a reading: {2})" -f $gw.worst_warm_median_ms, $gw.limit_ms, (@($gw.legs_without_a_reading) -join ', ')) }

  # absolute cold figures: reported, never gated
  if ($gs.Contains('launcher_cold_max_ms')) {
    Write-Host ("SPLASH (reported, not gated): launcher cold median {0} / max {1} ms, control cold median {2} / max {3} ms; warm medians launcher {4} / control {5} ms" -f $gs.launcher_cold_median_ms, $gs.launcher_cold_max_ms, $gs.control_cold_median_ms, $gs.control_cold_max_ms, $gs.launcher_warm_median_ms, $gs.control_warm_median_ms)
    foreach ($d in @($gs.pairs)) { Write-Host ("  pair {0} ({1}): launcher {2} ms, control {3} ms, delta {4} ms{5}" -f $d.index, $d.order, $d.launcher_ms, $d.control_ms, $d.delta_ms, $(if ($d.over_limit) { "  <-- OVER $($gs.limit_ms)" } else { '' })) }
    if (@($gs.pairs_with_different_methods).Count) { Write-Host ("  note: pair(s) {0} compared two different measurement methods (hook vs polled window)" -f (@($gs.pairs_with_different_methods) -join ', ')) }
  }
  switch ($gs.state) {
    'pass' { Write-Host ("SPLASH GATE: PASS - every pair: launcher <= control + {0} ms (slowest pair +{1} ms, median +{2} ms); purge proven for all {3} cold runs" -f $gs.limit_ms, $gs.max_delta_ms, $gs.median_delta_ms, (2 * @($gs.pairs).Count)) }
    'fail' {
      if ($gs.reason -and $gs.Contains('control_measured')) { Write-Host ("SPLASH GATE: FAIL - {0}" -f $gs.reason) }
      else { Write-Host ("SPLASH GATE: FAIL - {0} (-RequireSplash is set)" -f $gs.reason) }
    }
    'cold_not_achieved' {
      Write-Host ("SPLASH GATE: COLD NOT ACHIEVED - no pair is over {0} ms, but the file-cache purge was NOT proven for the splash runs (not a pass, not a fail)" -f $gs.limit_ms)
      foreach ($w in @($gs.not_proven_because)) { Write-Host ("  splash: {0}" -f $w) }
      Write-Host "::warning title=splash gate::cold not achieved - the cold launcher splash was NOT verified on this runner (the purge was not proven)"
    }
    default {
      Write-Host ("SPLASH GATE: NOT MEASURED - {0}" -f $gs.reason)
      Write-Host "::warning title=splash gate::the launcher splash was not measured (no splash window); -RequireSplash makes this a failure"
    }
  }
  switch ($gp.state) {
    'pass' { Write-Host ("PHASE GATE: PASS - cold wWinMain entry to first paint: slowest run {0} ms (limit {1} ms), median {2} ms (entry to window {3} ms, window to paint {4} ms); purge proven" -f $gp.phase_cold_max_ms, $gp.limit_ms, $gp.phase_cold_median_ms, $gp.entry_to_window_median_ms, $gp.window_to_paint_median_ms) }
    'fail' { Write-Host ("PHASE GATE: FAIL - {0}{1}" -f $gp.reason, $(if ($gp.require -and $gp.reason -match 'no main_entry') { ' (-RequireLauncherPhases is set)' } else { '' })) }
    'cold_not_achieved' {
      Write-Host ("PHASE GATE: COLD NOT ACHIEVED - slowest cold run {0} ms (limit {1} ms), but the purge was NOT proven (not a pass, not a fail)" -f $gp.phase_cold_max_ms, $gp.limit_ms)
      foreach ($w in @($gp.not_proven_because)) { Write-Host ("  phase: {0}" -f $w) }
      Write-Host "::warning title=phase gate::cold not achieved - the launcher's wWinMain-to-paint time was NOT verified cold on this runner"
    }
    default {
      Write-Host ("PHASE GATE: NOT MEASURED - {0}" -f $gp.reason)
      Write-Host "::warning title=phase gate::the launcher phases (main_entry_ms) were not measured; the gate arms with -RequireLauncherPhases once the launcher writes them"
    }
  }
}

function Get-AllGates($J, [int]$Limit, [int]$WarmLimit, [int]$DeltaLimit, [int]$PhaseLimit, [double]$Ratio, [int]$MinDiff, [bool]$Require, [bool]$RequirePhases) {
  return [ordered]@{
    gate = (Get-ColdGate $J.legs $Limit $Ratio $MinDiff)
    gate_warm = (Get-WarmGate $J.legs $WarmLimit)
    gate_splash = (Get-SplashGate $J.splash $DeltaLimit $Require)
    gate_phase = (Get-PhaseGate $J.splash $PhaseLimit $Require $RequirePhases) }
}

if ($Gate) {
  $path = Join-Path $OutDir 'coldstart.json'
  if (-not (Test-Path $path)) { Write-Host "START GATES: FAIL - no coldstart.json (the measurement step did not finish)"; exit 1 }
  $j = Get-Content $path -Raw | ConvertFrom-Json
  $ratio = $MinColdOverWarmRatio; $diff = $MinColdOverWarmMs; $limit = $GateMs; $wlimit = $WarmGateMs; $dlimit = $SplashDeltaMs; $plimit = $PhaseGateMs
  $req = [bool]$RequireSplash; $reqp = [bool]$RequireLauncherPhases
  # the limits recorded at measurement time win over the defaults, so a re-evaluation judges what was measured by the rules it was measured under
  if ($j.gate -and $j.gate.criteria) { $ratio = [double]$j.gate.criteria.min_cold_over_warm_ratio; $diff = [int]$j.gate.criteria.min_cold_over_warm_ms }
  if ($j.gate -and $j.gate.limit_ms) { $limit = [int]$j.gate.limit_ms }
  if ($j.gate_warm -and $j.gate_warm.limit_ms) { $wlimit = [int]$j.gate_warm.limit_ms }
  if ($j.gate_splash -and $j.gate_splash.limit_ms) { $dlimit = [int]$j.gate_splash.limit_ms }
  if ($j.gate_splash -and $null -ne $j.gate_splash.require) { $req = ([bool]$j.gate_splash.require -or $req) }
  if ($j.gate_phase -and $j.gate_phase.limit_ms) { $plimit = [int]$j.gate_phase.limit_ms }
  if ($j.gate_phase -and $null -ne $j.gate_phase.require) { $reqp = ([bool]$j.gate_phase.require -or $reqp) }
  $all = Get-AllGates $j $limit $wlimit $dlimit $plimit $ratio $diff $req $reqp
  Write-GateResult $all.gate $all.gate_warm $all.gate_splash $all.gate_phase
  if ($all.gate.state -eq 'fail' -or $all.gate_warm.state -eq 'fail' -or $all.gate_splash.state -eq 'fail' -or $all.gate_phase.state -eq 'fail') { exit 1 }
  exit 0
}

# ---- measurement -------------------------------------------------------------------------------------------------
if ($StubScript) { . $StubScript } else { . (Join-Path $PSScriptRoot 'coldstart-win.ps1') }
$AppDir = (Resolve-Path $AppDir).Path
$null = New-Item -ItemType Directory -Force -Path $OutDir
$OutDir = (Resolve-Path $OutDir).Path
$tempBase = if ($env:RUNNER_TEMP) { $env:RUNNER_TEMP } else { [IO.Path]::GetTempPath() }
$Work = Join-Path $tempBase 'mithnah-coldstart'
if (Test-Path $Work) { Remove-Item -Recurse -Force $Work }
$null = New-Item -ItemType Directory -Force -Path $Work

function Clear-FileCache {
  $rec = [ordered]@{ standby_mb_before = (Get-StandbyMb) }
  $rec.empty_working_sets_status = (Invoke-MemList 2)
  $rec.flush_modified_status = (Invoke-MemList 3)
  $rec.purge_standby_status = (Invoke-MemList 4)
  if ($SettleMs -gt 0) { Start-Sleep -Milliseconds $SettleMs }
  $rec.standby_mb_after = (Get-StandbyMb)
  return $rec
}

$def = Get-DefenderInfo
Write-Host ("Defender: " + ($def | ConvertTo-Json -Compress))
$distinguishable = [bool]($def.available -and $def.realtime_protection)

$osInfo = Get-OsInfo
$ncpu = [int]$osInfo.logical_processors
$rate = [uint32][math]::Max(1, [math]::Round(1000 / $ncpu))

function Measure-Launch([string]$Dir, [string]$Tag, [bool]$Capped) {
  $exe = Join-Path $Dir 'mithnah.exe'
  $log = Join-Path $OutDir "$Tag.csv"
  $launchArgs = "--size 1920x1080 --exit-after-first-paint 0.5 --tick-log `"$log`""
  $l = Invoke-AppLaunch $exe $launchArgs $Dir $Capped $rate "$log.startup" 120000
  $kv = $l.startup
  return [ordered]@{
    tag = $Tag; capped = $Capped; first_paint_ms_outside = $l.first_paint_ms_outside
    first_paint_ms_inside = $(if ($kv) { $kv.first_paint_ms } else { $null }); shown_ms_inside = $(if ($kv) { $kv.shown_ms } else { $null })
    paint_clock_ms = $(if ($kv) { $kv.paint_clock_ms } else { $null }); paint_slide_ms = $(if ($kv) { $kv.paint_slide_ms } else { $null })
    exited_by_itself = $l.exited
  }
}

# NB: PowerShell variable names are case-insensitive. A local called $runs would shadow the parameter $Runs (the failure of CI run 48868597018:
# 'Could not compare "1" to ""'), so the locals here are $coldRuns / $warmRunsList and the parameters are read through $RunCount / $WarmCount.
$RunCount = $Runs
$WarmCount = $WarmRuns
function Measure-Leg([string]$LegName, [bool]$Capped) {
  $coldRuns = @()
  for ($i = 1; $i -le $RunCount; $i++) {
    $dir = Join-Path $Work "$LegName-$i\app"
    $null = New-Item -ItemType Directory -Force -Path $dir
    Copy-Item -Path (Join-Path $AppDir '*') -Destination $dir -Recurse -Force
    $cache = Clear-FileCache
    $m = Measure-Launch $dir "$LegName-cold$i" $Capped
    $m.cache_purge = $cache
    $m.kind = 'cold'
    Write-Host ("{0,-28} first paint {1,6} ms outside, {2,6} ms inside (standby {3} -> {4} MB, purge status {5})" -f $m.tag, $m.first_paint_ms_outside, $m.first_paint_ms_inside, $cache.standby_mb_before, $cache.standby_mb_after, $cache.purge_standby_status)
    $coldRuns += $m
  }
  # control: the same tree launched again at once, file cache warm. If the cold runs look like this, the purge did not work.
  $warmDir = Join-Path $Work "$LegName-$RunCount\app"
  $warmList = @()
  for ($w = 1; $w -le $WarmCount; $w++) {
    $wm = Measure-Launch $warmDir "$LegName-warm$w" $Capped
    $wm.kind = 'warm_control'
    Write-Host ("{0,-28} first paint {1,6} ms outside, {2,6} ms inside" -f $wm.tag, $wm.first_paint_ms_outside, $wm.first_paint_ms_inside)
    $warmList += $wm
  }
  $cold = @($coldRuns | ForEach-Object { $_.first_paint_ms_outside } | Where-Object { $_ -ne $null } | Sort-Object)
  $warmMs = @($warmList | ForEach-Object { $_.first_paint_ms_outside } | Where-Object { $_ -ne $null } | Sort-Object)
  return [ordered]@{
    runs = $coldRuns; warm_controls = $warmList; warm_control = $warmList[0]
    cold_ms_outside_sorted = $cold; warm_ms_outside_sorted = $warmMs
    cold_min_ms = $(if ($cold.Count) { $cold[0] } else { $null })
    cold_median_ms = (Get-Median $cold)
    cold_max_ms = $(if ($cold.Count) { $cold[$cold.Count - 1] } else { $null })
    warm_median_ms = (Get-Median $warmMs)
    all_runs_painted = ($cold.Count -eq $RunCount)
  }
}

$R = [ordered]@{
  environment = [ordered]@{ os = $osInfo.os; build = $osInfo.build; logical_processors = $ncpu
    cap_rate_1_100_pct_of_total = $rate; runs_per_leg = $RunCount; warm_runs_per_leg = $WarmCount; app_dir = $AppDir; powershell = $PSVersionTable.PSVersion.ToString() }
  defender = $def
  defender_legs_distinguishable = $distinguishable
  legs = [ordered]@{}
}
if (-not $distinguishable) { $R.defender_note = 'Defender real-time protection is not active on this machine: the with/without exclusion legs run the same conditions and must not be read as a measured Defender effect.' }

foreach ($excl in @($false, $true)) {
  $okSet = $false
  if ($def.available) { $okSet = Set-DefenderExclusion $Work $excl }
  $exName = if ($excl) { 'excl' } else { 'noexcl' }
  foreach ($capped in @($false, $true)) {
    $capName = if ($capped) { 'capped' } else { 'uncapped' }
    $leg = "$exName-$capName"
    Write-Host "=== leg $leg (exclusion requested=$excl, applied-and-verified=$okSet) ==="
    $res = Measure-Leg $leg $capped
    $res.defender_exclusion_requested = $excl
    $res.defender_exclusion_verified = $okSet
    $R.legs[$leg] = $res
  }
}
if ($def.available) { $null = Set-DefenderExclusion $Work $false }

# ---- launcher splash: pairs with the control (ruling 3) --------------------------------------------------------------
$StageRoot = if ($StageDir) { (Resolve-Path $StageDir).Path } else { (Split-Path $AppDir -Parent) }
function Get-ControlPath {
  if (-not $ControlExe) { return $null }
  if (-not (Test-Path $ControlExe)) { return $null }
  $full = (Resolve-Path $ControlExe).Path -replace '\\', '/'
  foreach ($root in @($StageRoot, $AppDir)) {
    $r = ($root -replace '\\', '/').TrimEnd('/') + '/'
    if ($full.StartsWith($r, [StringComparison]::OrdinalIgnoreCase)) { throw "the control program ($full) is inside the staged tree ($root): it is a measuring tool and must never be staged or shipped" }
  }
  return (Resolve-Path $ControlExe).Path
}
$ControlSrc = Get-ControlPath

# One cold or warm run of the launcher or the control: the number the gates use plus the three timing-file keys.
function New-SplashRun([string]$Tag, [string]$Kind, $L, $Cache) {
  $m = [ordered]@{ tag = $Tag; kind = $Kind; first_paint_ms_outside = $L.splash_ms_outside; method = $L.method
    main_entry_ms = $L.main_entry_ms; window_created_ms = $L.window_created_ms; splash_painted_ms = $L.splash_painted_ms }
  if ($Cache) { $m.cache_purge = $Cache }
  return $m
}
function Write-SplashRun($M) {
  $c = $M.cache_purge
  if ($c) { Write-Host ("{0,-28} splash {1,6} ms outside (entry {2} / window {3} / painted {4}; standby {5} -> {6} MB, purge status {7})" -f $M.tag, $M.first_paint_ms_outside, $M.main_entry_ms, $M.window_created_ms, $M.splash_painted_ms, $c.standby_mb_before, $c.standby_mb_after, $c.purge_standby_status) }
  else { Write-Host ("{0,-28} splash {1,6} ms outside" -f $M.tag, $M.first_paint_ms_outside) }
}
# A cold launch: a fresh copy in a NEW directory, then the purge, then the launch. $What = 'launcher' (the whole staged tree) or 'control' (the exe alone).
function Invoke-ColdSplash([string]$What, [int]$Index) {
  if ($What -eq 'launcher') { $dir = Join-Path $Work "splash-$Index"; $exeName = 'launcher.exe'; $tag = "splash-cold$Index" }
  else { $dir = Join-Path $Work "ctl-$Index"; $exeName = 'splash_control.exe'; $tag = "ctl-cold$Index" }
  $null = New-Item -ItemType Directory -Force -Path $dir
  if ($What -eq 'launcher') { Copy-Item -Path (Join-Path $StageRoot '*') -Destination $dir -Recurse -Force }
  else { Copy-Item -Path $ControlSrc -Destination (Join-Path $dir $exeName) -Force }
  $cache = Clear-FileCache
  $l = Invoke-SplashLaunch (Join-Path $dir $exeName) $dir $tag 20000
  $m = New-SplashRun $tag 'cold' $l $cache
  Write-SplashRun $m
  return $m
}
function Measure-SplashLeg {
  $src = Join-Path $StageRoot 'launcher.exe'
  if (-not (Test-Path $src)) { return [ordered]@{ measured = $false; reason = "no launcher.exe in $StageRoot" } }
  $haveControl = [bool]$ControlSrc
  if (-not $haveControl) { Write-Host "no control program ($(if ($ControlExe) { "'$ControlExe' not found" } else { '-ControlExe not given' })): the launcher splash is measured WITHOUT a control, and the splash gate will FAIL" }
  $pairs = @()
  for ($i = 1; $i -le $SplashRuns; $i++) {
    # odd pairs: launcher first; even pairs: control first, so the order cannot favour either side
    $launcherFirst = (($i % 2) -eq 1)
    $order = if (-not $haveControl) { 'launcher-only' } elseif ($launcherFirst) { 'launcher-first' } else { 'control-first' }
    $lr = $null; $cr = $null
    if ($launcherFirst -or -not $haveControl) {
      $lr = Invoke-ColdSplash 'launcher' $i
      if ($haveControl) { $cr = Invoke-ColdSplash 'control' $i }
    } else {
      $cr = Invoke-ColdSplash 'control' $i
      $lr = Invoke-ColdSplash 'launcher' $i
    }
    $pairs += [ordered]@{ index = $i; order = $order; launcher = $lr; control = $cr }
  }
  # references only (not gated): the last copy of each program launched again at once, file cache warm
  $warmDir = Join-Path $Work "splash-$SplashRuns"
  $warmList = @()
  for ($w = 1; $w -le $WarmCount; $w++) {
    $l = Invoke-SplashLaunch (Join-Path $warmDir 'launcher.exe') $warmDir "splash-warm$w" 20000
    $m = New-SplashRun "splash-warm$w" 'warm_control' $l $null; Write-SplashRun $m; $warmList += $m
  }
  $ctlWarm = @()
  if ($haveControl) {
    $cdir = Join-Path $Work "ctl-$SplashRuns"
    for ($w = 1; $w -le $WarmCount; $w++) {
      $l = Invoke-SplashLaunch (Join-Path $cdir 'splash_control.exe') $cdir "ctl-warm$w" 20000
      $m = New-SplashRun "ctl-warm$w" 'warm_control' $l $null; Write-SplashRun $m; $ctlWarm += $m
    }
  }
  $coldRuns = @($pairs | ForEach-Object { $_.launcher })
  $ctlRuns = @($pairs | ForEach-Object { $_.control } | Where-Object { $_ -ne $null })
  $cold = @($coldRuns | ForEach-Object { $_.first_paint_ms_outside } | Where-Object { $_ -ne $null } | Sort-Object)
  $ctlCold = @($ctlRuns | ForEach-Object { $_.first_paint_ms_outside } | Where-Object { $_ -ne $null } | Sort-Object)
  $warmMs = @($warmList | ForEach-Object { $_.first_paint_ms_outside } | Where-Object { $_ -ne $null } | Sort-Object)
  $how = @($coldRuns | ForEach-Object { $_.method } | Where-Object { $_ } | Select-Object -Unique) -join ' / '
  if (-not $how) { $how = 'no splash seen' }
  return [ordered]@{ measured = $true; control_measured = $haveControl; control_exe = $(if ($haveControl) { $ControlSrc } else { $null })
    method = "process creation of launcher.exe to the first splash paint: $how"
    pairs = $pairs; warm_controls = $warmList; control_warm_controls = $ctlWarm
    cold_ms_outside_sorted = $cold; control_cold_ms_outside_sorted = $ctlCold; warm_ms_outside_sorted = $warmMs
    cold_median_ms = (Get-Median $cold); cold_max_ms = $(if ($cold.Count) { $cold[$cold.Count - 1] } else { $null })
    control_cold_median_ms = (Get-Median $ctlCold); control_cold_max_ms = $(if ($ctlCold.Count) { $ctlCold[$ctlCold.Count - 1] } else { $null })
    warm_median_ms = (Get-Median $warmMs); all_runs_painted = ($cold.Count -eq $SplashRuns) }
}
Write-Host '=== launcher splash (paired with the control) ==='
$R.splash = Measure-SplashLeg

$all = Get-AllGates $R $GateMs $WarmGateMs $SplashDeltaMs $PhaseGateMs $MinColdOverWarmRatio $MinColdOverWarmMs ([bool]$RequireSplash) ([bool]$RequireLauncherPhases)
$g = $all.gate; $gw = $all.gate_warm; $gs = $all.gate_splash; $gp = $all.gate_phase
$g.capped_reported_not_gated = [ordered]@{ noexcl_median_ms = $R.legs['noexcl-capped'].cold_median_ms; excl_median_ms = $R.legs['excl-capped'].cold_median_ms
  noexcl_max_ms = $R.legs['noexcl-capped'].cold_max_ms; excl_max_ms = $R.legs['excl-capped'].cold_max_ms }
$R.gate = $g; $R.gate_warm = $gw; $R.gate_splash = $gs; $R.gate_phase = $gp

$R | ConvertTo-Json -Depth 10 | Out-File -Encoding utf8 (Join-Path $OutDir 'coldstart.json')
$md = @('### Cold first paint (windows-2022, staged app, outside measurement, ms)', '', '| leg | cold runs (sorted) | median | max | warm control (sorted) | purge proven |', '|---|---|---|---|---|---|')
foreach ($k in $R.legs.Keys) {
  $l = $R.legs[$k]
  $pp = if ($g.legs.Contains($k)) { "$($g.legs[$k].purge_proven)" } else { 'n/a (capped legs are reported, not gated)' }
  $md += "| $k | $($l.cold_ms_outside_sorted -join ', ') | $($l.cold_median_ms) | $($l.cold_max_ms) | $($l.warm_ms_outside_sorted -join ', ') | $pp |"
}
$md += ''
if ($R.splash.measured) {
  $md += '| cold splash pair | order | launcher (ms) | control (ms) | delta (ms) | launcher entry / window / painted (ms) |'
  $md += '|---|---|---|---|---|---|'
  foreach ($pr in @($R.splash.pairs)) {
    $c = $pr.control; $l = $pr.launcher
    $cm = if ($c) { $c.first_paint_ms_outside } else { 'no control' }
    $d = ''; if ($c -and $null -ne $l.first_paint_ms_outside -and $null -ne $c.first_paint_ms_outside) { $d = [int]$l.first_paint_ms_outside - [int]$c.first_paint_ms_outside }
    $md += "| $($pr.index) | $($pr.order) | $($l.first_paint_ms_outside) | $cm | $d | $($l.main_entry_ms) / $($l.window_created_ms) / $($l.splash_painted_ms) |"
  }
}
$md += ''
$md += "Cold app gate: **$($g.state)** (median of the proven uncapped legs = $($g.uncapped_cold_median_ms) ms, limit $GateMs ms; cold max reported = $($g.uncapped_cold_max_ms) ms; legs with a proven purge: $(@($g.gated_legs) -join ', '))."
$md += "Warm app gate: **$($gw.state)** (worst warm median = $($gw.worst_warm_median_ms) ms, limit $WarmGateMs ms)."
if ($gs.Contains('launcher_cold_max_ms')) {
  $md += "Launcher splash gate (per pair, launcher <= control + $SplashDeltaMs ms): **$($gs.state)** (slowest pair +$($gs.max_delta_ms) ms, median +$($gs.median_delta_ms) ms; absolute cold, reported not gated: launcher median $($gs.launcher_cold_median_ms) / max $($gs.launcher_cold_max_ms) ms, control median $($gs.control_cold_median_ms) / max $($gs.control_cold_max_ms) ms)."
} else { $md += "Launcher splash gate (per pair, launcher <= control + $SplashDeltaMs ms): **$($gs.state)** ($($gs.reason))." }
if ($gp.Contains('phase_cold_max_ms')) {
  $md += "Launcher phase gate (wWinMain entry to first paint <= $PhaseGateMs ms): **$($gp.state)** (slowest cold run $($gp.phase_cold_max_ms) ms, median $($gp.phase_cold_median_ms) ms; entry to window $($gp.entry_to_window_median_ms) ms, window to paint $($gp.window_to_paint_median_ms) ms)."
} else { $md += "Launcher phase gate (wWinMain entry to first paint <= $PhaseGateMs ms): **$($gp.state)** ($($gp.reason))." }
if ($gs.Contains('purge_proven') -and -not $gs.purge_proven) {
  $md += ''; $md += '**The file-cache purge was NOT proven for the splash runs: the cold splash figures above are not verified cold, and no splash gate can pass.** Why:'
  foreach ($w in @($gs.not_proven_because)) { $md += "- $w" }
}
$md += "Defender real-time protection: $($def.realtime_protection); legs distinguishable: $distinguishable."
if ($g.state -eq 'cold_not_achieved') {
  $md += ''; $md += '**Cold not achieved: this is not a pass.** Why:'
  foreach ($k in $UncappedLegs) { foreach ($w in @($g.legs[$k].not_proven_because)) { $md += "- $k - $w" } }
}
$md -join "`n" | Out-File -Encoding utf8 (Join-Path $OutDir 'coldstart.md')
if ($env:GITHUB_STEP_SUMMARY) { $md -join "`n" | Out-File -Append -Encoding utf8 $env:GITHUB_STEP_SUMMARY }
Write-Host ($md -join "`n")
Write-GateResult $g $gw $gs $gp
exit 0
