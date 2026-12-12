<#
 Cold / warm start measurement and the ruling-1 gates (Phase 2 ruling 8, work order F-A; PHASE4-6-ORDERS ruling 1 + 15, work order 6C).
 Windows PowerShell 5.1 compatible (CI: shell: powershell, as admin).
 Usage: powershell -File coldstart.ps1 -AppDir stage\app -OutDir out-ci\coldstart [-Runs 5] [-RequireSplash]
        powershell -File coldstart.ps1 -Gate -OutDir out-ci\coldstart          (re-evaluate an existing coldstart.json)
 Measures process creation -> first paint (outside the app, like footprint.ps1) of the staged mithnah.exe in four legs, -Runs cold runs each
 (+ -WarmRuns deliberately warm runs per leg as a control):
     defender exclusion OFF | ON   x   uncapped | capped (Job Object: 1 core, 10% of one core, 512 MB, as the wall PC is simulated)
 and, when the staged tree has a launcher.exe next to app\ (-StageDir, default: the parent of -AppDir), the launcher's SPLASH: process creation
 of launcher.exe -> its first visible window, -SplashRuns cold runs + -WarmRuns warm controls, uncapped.
 "Cold" means: a fresh copy of the tree in a NEW directory (no path-keyed scan result or cache) AND the OS standby (file cache) list purged
 right before the launch (NtSetSystemInformation SystemMemoryListInformation, documented behaviour used by RAMMap/EmptyStandbyList; no download).
 Qt's own font database reads C:\Windows\Fonts on the first text draw; that folder is NOT copied and NOT excluded, so it is cold only through the purge.
 Defender legs: real-time protection state and the exclusion list are recorded; if real-time protection is off, the legs are reported as
 "not distinguishable" instead of claiming a difference. Exclusion = the directory holding the app copies (what an operator could set).

 GATES (ruling 1; the purge rule of ruling 15 is unchanged). Three independent gates, each with its own state in coldstart.json:
   gate        COLD app first paint: the MEDIAN of the runs of every proven uncapped leg must be <= -GateMs (10 s). The cold max is REPORTED, not gated.
   gate_warm   WARM app first paint: the median of the warm controls of every uncapped leg must be <= -WarmGateMs (1 s). Needs no purge.
   gate_splash COLD launcher splash: the slowest cold run of the proven splash leg must be <= -SplashGateMs (1.5 s, "within 1.5 s cold").
               Without a splash window in any run the state is not_measured (a warning; the Phase 1 launcher stub has no window); with
               -RequireSplash (CI passes it once the 6A launcher exists) not_measured is a FAIL.
 A leg's purge is proven when ALL hold:
   (1) every cold run: purge_standby_status == 0 (NTSTATUS success),
   (2) every cold run: standby size before AND after both read (not null) and after < before (the standby list really shrank),
   (3) cold is measurably slower than the warm control: cold median >= warm median x MinColdOverWarmRatio AND cold median - warm median >= MinColdOverWarmMs.
 States: pass | fail | cold_not_achieved (cold gates only: no leg has a proven purge: numbers reported, neither pass nor fail) | not_measured (splash).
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
  [int]$SplashGateMs = 1500,
  [int]$SplashRuns = 5,
  [string]$StageDir = '',
  [switch]$RequireSplash,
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

# COLD launcher splash (ruling 1: "within 1.5 s cold"): the slowest cold run of the proven splash leg must be <= Limit.
function Get-SplashGate($Splash, [int]$Limit, [double]$Ratio, [int]$MinDiff, [bool]$Require) {
  $none = ($null -eq $Splash -or -not $Splash.measured)
  if (-not $none) {
    $any = @($Splash.cold_ms_outside_sorted | Where-Object { $_ -ne $null }).Count
    if ($any -eq 0) { $none = $true }
  }
  if ($none) {
    $state = if ($Require) { 'fail' } else { 'not_measured' }
    return [ordered]@{ state = $state; pass = $false; limit_ms = $Limit; require = $Require
      metric = 'cold launcher splash (process creation to first visible window): slowest cold run'
      reason = 'no splash window was seen (no launcher.exe in the staged tree, or the launcher shows no window yet)' }
  }
  $e = Get-LegEval $Splash $Ratio $MinDiff
  # A splash that is OVER the limit fails whether or not the purge is proven: a launch that was not provably cold cannot be slower than a true
  # cold one, so "over the limit" needs no proof. Only a PASS does (a warm-ish run proves nothing about cold). The launcher is a ~1 MB static exe,
  # so cold may well never be measurably slower than warm on the runner (criterion 3); then a good splash ends as cold_not_achieved, a bad one fails.
  if (-not $e.all_runs_painted) { $state = 'fail' }
  elseif ($null -ne $e.cold_max_ms -and $e.cold_max_ms -gt $Limit) { $state = 'fail' }
  elseif (-not $e.purge_proven) { $state = 'cold_not_achieved' }
  elseif ($null -ne $e.cold_max_ms) { $state = 'pass' }
  else { $state = 'fail' }
  return [ordered]@{ state = $state; pass = ($state -eq 'pass'); limit_ms = $Limit; require = $Require
    metric = 'cold launcher splash (process creation to first splash paint): slowest cold run; over the limit = fail (no purge proof needed), pass needs the proven purge'
    splash_cold_max_ms = $e.cold_max_ms; splash_cold_median_ms = $e.cold_median_ms; splash_warm_median_ms = $e.warm_median_ms
    purge_proven = $e.purge_proven; not_proven_because = $e.not_proven_because; all_runs_shown = $e.all_runs_painted }
}

function Write-GateResult($g, $gw, $gs) {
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
  switch ($gs.state) {
    'pass' { Write-Host ("SPLASH GATE: PASS - cold launcher splash max = {0} ms (limit {1} ms)" -f $gs.splash_cold_max_ms, $gs.limit_ms) }
    'fail' {
      if ($gs.Contains('reason')) { Write-Host ("SPLASH GATE: FAIL - {0} (-RequireSplash is set)" -f $gs.reason) }
      else { Write-Host ("SPLASH GATE: FAIL - cold launcher splash max = {0} ms (limit {1} ms), all runs showed a window: {2}" -f $gs.splash_cold_max_ms, $gs.limit_ms, $gs.all_runs_shown) }
    }
    'cold_not_achieved' {
      Write-Host "SPLASH GATE: COLD NOT ACHIEVED - the purge could not be proven for the splash runs (not a pass, not a fail)"
      foreach ($w in @($gs.not_proven_because)) { Write-Host ("  splash: {0}" -f $w) }
      Write-Host "::warning title=splash gate::cold not achieved - the cold launcher splash was NOT verified on this runner"
    }
    default {
      Write-Host ("SPLASH GATE: NOT MEASURED - {0}" -f $gs.reason)
      Write-Host "::warning title=splash gate::the launcher splash was not measured (no splash window); the gate arms with -RequireSplash once the Phase 6 launcher exists"
    }
  }
}

function Get-AllGates($J, [int]$Limit, [int]$WarmLimit, [int]$SplashLimit, [double]$Ratio, [int]$MinDiff, [bool]$Require) {
  return [ordered]@{
    gate = (Get-ColdGate $J.legs $Limit $Ratio $MinDiff)
    gate_warm = (Get-WarmGate $J.legs $WarmLimit)
    gate_splash = (Get-SplashGate $J.splash $SplashLimit $Ratio $MinDiff $Require) }
}

if ($Gate) {
  $path = Join-Path $OutDir 'coldstart.json'
  if (-not (Test-Path $path)) { Write-Host "START GATES: FAIL - no coldstart.json (the measurement step did not finish)"; exit 1 }
  $j = Get-Content $path -Raw | ConvertFrom-Json
  $ratio = $MinColdOverWarmRatio; $diff = $MinColdOverWarmMs; $limit = $GateMs; $wlimit = $WarmGateMs; $slimit = $SplashGateMs; $req = [bool]$RequireSplash
  # the limits recorded at measurement time win over the defaults, so a re-evaluation judges what was measured by the rules it was measured under
  if ($j.gate -and $j.gate.criteria) { $ratio = [double]$j.gate.criteria.min_cold_over_warm_ratio; $diff = [int]$j.gate.criteria.min_cold_over_warm_ms }
  if ($j.gate -and $j.gate.limit_ms) { $limit = [int]$j.gate.limit_ms }
  if ($j.gate_warm -and $j.gate_warm.limit_ms) { $wlimit = [int]$j.gate_warm.limit_ms }
  if ($j.gate_splash -and $j.gate_splash.limit_ms) { $slimit = [int]$j.gate_splash.limit_ms }
  if ($j.gate_splash -and $null -ne $j.gate_splash.require) { $req = ([bool]$j.gate_splash.require -or $req) }
  $all = Get-AllGates $j $limit $wlimit $slimit $ratio $diff $req
  Write-GateResult $all.gate $all.gate_warm $all.gate_splash
  if ($all.gate.state -eq 'fail' -or $all.gate_warm.state -eq 'fail' -or $all.gate_splash.state -eq 'fail') { exit 1 }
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

# ---- launcher splash (ruling 1) ------------------------------------------------------------------------------------
$StageRoot = if ($StageDir) { (Resolve-Path $StageDir).Path } else { (Split-Path $AppDir -Parent) }
function Measure-SplashLeg {
  $src = Join-Path $StageRoot 'launcher.exe'
  if (-not (Test-Path $src)) { return [ordered]@{ measured = $false; reason = "no launcher.exe in $StageRoot" } }
  $coldRuns = @()
  for ($i = 1; $i -le $SplashRuns; $i++) {
    $dir = Join-Path $Work "splash-$i"
    $null = New-Item -ItemType Directory -Force -Path $dir
    Copy-Item -Path (Join-Path $StageRoot '*') -Destination $dir -Recurse -Force
    $cache = Clear-FileCache
    $l = Invoke-SplashLaunch (Join-Path $dir 'launcher.exe') $dir "splash-cold$i" 20000
    $m = [ordered]@{ tag = "splash-cold$i"; kind = 'cold'; first_paint_ms_outside = $l.splash_ms_outside; method = $l.method; cache_purge = $cache }
    Write-Host ("{0,-28} splash {1,6} ms outside (standby {2} -> {3} MB, purge status {4})" -f $m.tag, $m.first_paint_ms_outside, $cache.standby_mb_before, $cache.standby_mb_after, $cache.purge_standby_status)
    $coldRuns += $m
  }
  $warmDir = Join-Path $Work "splash-$SplashRuns"
  $warmList = @()
  for ($w = 1; $w -le $WarmCount; $w++) {
    $l = Invoke-SplashLaunch (Join-Path $warmDir 'launcher.exe') $warmDir "splash-warm$w" 20000
    Write-Host ("{0,-28} splash {1,6} ms outside" -f "splash-warm$w", $l.splash_ms_outside)
    $warmList += [ordered]@{ tag = "splash-warm$w"; kind = 'warm_control'; first_paint_ms_outside = $l.splash_ms_outside }
  }
  $cold = @($coldRuns | ForEach-Object { $_.first_paint_ms_outside } | Where-Object { $_ -ne $null } | Sort-Object)
  $warmMs = @($warmList | ForEach-Object { $_.first_paint_ms_outside } | Where-Object { $_ -ne $null } | Sort-Object)
  $how = @($coldRuns | ForEach-Object { $_.method } | Where-Object { $_ } | Select-Object -Unique) -join ' / '
  if (-not $how) { $how = 'no splash seen' }
  return [ordered]@{ measured = $true; method = "process creation of launcher.exe to the first splash paint: $how"
    runs = $coldRuns; warm_controls = $warmList; cold_ms_outside_sorted = $cold; warm_ms_outside_sorted = $warmMs
    cold_median_ms = (Get-Median $cold); cold_max_ms = $(if ($cold.Count) { $cold[$cold.Count - 1] } else { $null }); warm_median_ms = (Get-Median $warmMs)
    all_runs_painted = ($cold.Count -eq $SplashRuns) }
}
Write-Host '=== launcher splash ==='
$R.splash = Measure-SplashLeg

$all = Get-AllGates $R $GateMs $WarmGateMs $SplashGateMs $MinColdOverWarmRatio $MinColdOverWarmMs ([bool]$RequireSplash)
$g = $all.gate; $gw = $all.gate_warm; $gs = $all.gate_splash
$g.capped_reported_not_gated = [ordered]@{ noexcl_median_ms = $R.legs['noexcl-capped'].cold_median_ms; excl_median_ms = $R.legs['excl-capped'].cold_median_ms
  noexcl_max_ms = $R.legs['noexcl-capped'].cold_max_ms; excl_max_ms = $R.legs['excl-capped'].cold_max_ms }
$R.gate = $g; $R.gate_warm = $gw; $R.gate_splash = $gs

$R | ConvertTo-Json -Depth 10 | Out-File -Encoding utf8 (Join-Path $OutDir 'coldstart.json')
$md = @('### Cold first paint (windows-2022, staged app, outside measurement, ms)', '', '| leg | cold runs (sorted) | median | max | warm control (sorted) | purge proven |', '|---|---|---|---|---|---|')
foreach ($k in $R.legs.Keys) {
  $l = $R.legs[$k]
  $pp = if ($g.legs.Contains($k)) { "$($g.legs[$k].purge_proven)" } else { 'n/a (capped legs are reported, not gated)' }
  $md += "| $k | $($l.cold_ms_outside_sorted -join ', ') | $($l.cold_median_ms) | $($l.cold_max_ms) | $($l.warm_ms_outside_sorted -join ', ') | $pp |"
}
if ($R.splash.measured) {
  $sp = $R.splash
  $md += "| launcher splash (uncapped) | $($sp.cold_ms_outside_sorted -join ', ') | $($sp.cold_median_ms) | $($sp.cold_max_ms) | $($sp.warm_ms_outside_sorted -join ', ') | $($gs.purge_proven) |"
}
$md += ''
$md += "Cold app gate: **$($g.state)** (median of the proven uncapped legs = $($g.uncapped_cold_median_ms) ms, limit $GateMs ms; cold max reported = $($g.uncapped_cold_max_ms) ms; legs with a proven purge: $(@($g.gated_legs) -join ', '))."
$md += "Warm app gate: **$($gw.state)** (worst warm median = $($gw.worst_warm_median_ms) ms, limit $WarmGateMs ms)."
$md += "Launcher splash gate: **$($gs.state)** (cold max = $($gs.splash_cold_max_ms) ms, limit $SplashGateMs ms)."
$md += "Defender real-time protection: $($def.realtime_protection); legs distinguishable: $distinguishable."
if ($g.state -eq 'cold_not_achieved') {
  $md += ''; $md += '**Cold not achieved: this is not a pass.** Why:'
  foreach ($k in $UncappedLegs) { foreach ($w in @($g.legs[$k].not_proven_because)) { $md += "- $k - $w" } }
}
$md -join "`n" | Out-File -Encoding utf8 (Join-Path $OutDir 'coldstart.md')
if ($env:GITHUB_STEP_SUMMARY) { $md -join "`n" | Out-File -Append -Encoding utf8 $env:GITHUB_STEP_SUMMARY }
Write-Host ($md -join "`n")
Write-GateResult $g $gw $gs
exit 0
