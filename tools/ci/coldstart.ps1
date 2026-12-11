<#
 Cold first-paint measurement (Phase 2 ruling 8, work order F-A; gate rule: Phase 3 ruling 15). Windows PowerShell 5.1 compatible (CI: shell: powershell, as admin).
 Usage: powershell -File coldstart.ps1 -AppDir stage\app -OutDir out-ci\coldstart [-Runs 5]
        powershell -File coldstart.ps1 -Gate -OutDir out-ci\coldstart          (re-evaluate an existing coldstart.json)
 Measures process creation -> first paint (outside the app, like footprint.ps1) of the staged mithnah.exe in four legs, -Runs cold runs each
 (+ -WarmRuns deliberately warm runs per leg as a control):
     defender exclusion OFF | ON   x   uncapped | capped (Job Object: 1 core, 10% of one core, 512 MB, as the wall PC is simulated)
 "Cold" means: a fresh copy of the app tree in a NEW directory (no path-keyed scan result or cache) AND the OS standby (file cache) list purged
 right before the launch (NtSetSystemInformation SystemMemoryListInformation, documented behaviour used by RAMMap/EmptyStandbyList; no download).
 Qt's own font database reads C:\Windows\Fonts on the first text draw; that folder is NOT copied and NOT excluded, so it is cold only through the purge.
 Defender legs: real-time protection state and the exclusion list are recorded; if real-time protection is off, the legs are reported as
 "not distinguishable" instead of claiming a difference. Exclusion = the directory holding the app copies (what an operator could set).

 GATE (ruling 15). The gate judges COLD first paint, so it only gates when the purge is PROVEN for a leg. A leg's purge is proven when ALL hold:
   (1) every cold run: purge_standby_status == 0 (NTSTATUS success),
   (2) every cold run: standby size before AND after both read (not null) and after < before (the standby list really shrank),
   (3) cold is measurably slower than the warm control: cold median >= warm median x MinColdOverWarmRatio AND cold median - warm median >= MinColdOverWarmMs.
 States (coldstart.json gate.state):
   pass               at least one uncapped leg has a proven purge and the worst cold first paint of the proven uncapped legs <= GateMs
   fail               a proven uncapped leg exceeds GateMs, OR any uncapped cold run never painted (the app is broken; independent of the purge)
   cold_not_achieved  no uncapped leg has a proven purge: the numbers are reported, the gate does NOT pass and does NOT fail ("cold not achieved")
 Measuring always exits 0 after writing coldstart.json; -Gate exits 1 only for state fail, prints the state, and for cold_not_achieved emits a
 ::warning:: workflow command (never the word PASS). The CI step runs LAST in the windows job, so none of the other evidence is skipped.
 Platform access (memory lists, Defender, process launch) lives in coldstart-win.ps1; -StubScript replaces it for tools/ci/test/coldstart.tests.ps1.
#>
param(
  [string]$AppDir = 'stage\app',
  [string]$OutDir = 'out-ci\coldstart',
  [int]$Runs = 5,
  [int]$WarmRuns = 3,
  [int]$GateMs = 5000,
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

# Pure function of the legs: $Legs is the ordered hashtable of the measurement or the PSCustomObject read back from coldstart.json.
function Get-ColdGate($Legs, [int]$Limit, [double]$Ratio, [int]$MinDiff) {
  $eval = [ordered]@{}
  $unpainted = @()
  $gated = @()
  $maxes = @()
  foreach ($name in $UncappedLegs) {
    $leg = $Legs.$name
    $why = @()
    $cold = @($leg.runs | Where-Object { $_ -ne $null })
    foreach ($r in $cold) {
      $p = Test-RunPurge $r
      if ($p) { $why += ('{0}: {1}' -f $r.tag, $p) }
    }
    $coldMs = @($leg.cold_ms_outside_sorted | Where-Object { $_ -ne $null })
    $warmMs = @($leg.warm_ms_outside_sorted | Where-Object { $_ -ne $null })
    $coldMedian = Get-Median $coldMs
    $warmMedian = Get-Median $warmMs
    if ($null -eq $coldMedian -or $null -eq $warmMedian) { $why += 'no cold or no warm first-paint reading to compare' }
    elseif (-not ($coldMedian -ge ($warmMedian * $Ratio) -and ($coldMedian - $warmMedian) -ge $MinDiff)) {
      $why += ('cold not measurably slower than warm (cold median {0} ms, warm median {1} ms; needs >= x{2} and >= +{3} ms)' -f $coldMedian, $warmMedian, $Ratio, $MinDiff)
    }
    $allPainted = [bool]$leg.all_runs_painted
    if (-not $allPainted) { $unpainted += $name }
    $proven = ($why.Count -eq 0)
    $max = $null
    if ($coldMs.Count) { $max = ($coldMs | Measure-Object -Maximum).Maximum }
    $eval[$name] = [ordered]@{ purge_proven = $proven; not_proven_because = $why; all_runs_painted = $allPainted
      cold_median_ms = $coldMedian; cold_max_ms = $max; warm_median_ms = $warmMedian }
    if ($proven) { $gated += $name; if ($null -ne $max) { $maxes += $max } }
  }
  $state = 'cold_not_achieved'
  $maxAll = $null
  if ($maxes.Count) { $maxAll = ($maxes | Measure-Object -Maximum).Maximum }
  if ($unpainted.Count) { $state = 'fail' }
  elseif ($gated.Count -eq 0) { $state = 'cold_not_achieved' }
  elseif ($null -ne $maxAll -and $maxAll -le $Limit) { $state = 'pass' }
  else { $state = 'fail' }
  return [ordered]@{ state = $state; pass = ($state -eq 'pass'); limit_ms = $Limit
    metric = 'uncapped cold first paint, process creation to first paint, max over the runs of every uncapped leg whose purge is proven'
    gated_legs = $gated; unpainted_legs = $unpainted; uncapped_cold_max_ms = $maxAll; legs = $eval
    criteria = [ordered]@{ min_cold_over_warm_ratio = $Ratio; min_cold_over_warm_ms = $MinDiff } }
}

function Write-GateResult($g) {
  switch ($g.state) {
    'pass' { Write-Host ("COLD START GATE: PASS - uncapped cold first paint max = {0} ms (limit {1} ms), purge proven on: {2}" -f $g.uncapped_cold_max_ms, $g.limit_ms, ($g.gated_legs -join ', ')) }
    'fail' {
      if (@($g.unpainted_legs).Count) { Write-Host ("COLD START GATE: FAIL - the app never painted in some cold runs of: {0}" -f (@($g.unpainted_legs) -join ', ')) }
      else { Write-Host ("COLD START GATE: FAIL - uncapped cold first paint max = {0} ms (limit {1} ms), purge proven on: {2}" -f $g.uncapped_cold_max_ms, $g.limit_ms, (@($g.gated_legs) -join ', ')) }
    }
    default {
      Write-Host "COLD START GATE: COLD NOT ACHIEVED - the file-cache purge could not be proven, so this is not a pass and not a fail."
      foreach ($k in $UncappedLegs) { $l = $g.legs.$k; foreach ($w in @($l.not_proven_because)) { Write-Host ("  {0}: {1}" -f $k, $w) } }
      Write-Host "::warning title=cold start gate::cold not achieved - the cold first paint was NOT verified on this runner (see coldstart.json, gate.legs)"
    }
  }
}

if ($Gate) {
  $path = Join-Path $OutDir 'coldstart.json'
  if (-not (Test-Path $path)) { Write-Host "COLD START GATE: FAIL - no coldstart.json (the measurement step did not finish)"; exit 1 }
  $j = Get-Content $path -Raw | ConvertFrom-Json
  $ratio = $MinColdOverWarmRatio; $diff = $MinColdOverWarmMs; $limit = $GateMs
  if ($j.gate -and $j.gate.criteria) { $ratio = [double]$j.gate.criteria.min_cold_over_warm_ratio; $diff = [int]$j.gate.criteria.min_cold_over_warm_ms }
  if ($j.gate -and $j.gate.limit_ms) { $limit = [int]$j.gate.limit_ms }
  $g = Get-ColdGate $j.legs $limit $ratio $diff
  Write-GateResult $g
  if ($g.state -eq 'fail') { exit 1 }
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

$g = Get-ColdGate $R.legs $GateMs $MinColdOverWarmRatio $MinColdOverWarmMs
$g.capped_reported_not_gated = [ordered]@{ noexcl_max_ms = $R.legs['noexcl-capped'].cold_max_ms; excl_max_ms = $R.legs['excl-capped'].cold_max_ms }
$R.gate = $g

$R | ConvertTo-Json -Depth 10 | Out-File -Encoding utf8 (Join-Path $OutDir 'coldstart.json')
$md = @('### Cold first paint (windows-2022, staged app, outside measurement, ms)', '', '| leg | cold runs (sorted) | median | max | warm control (sorted) | purge proven |', '|---|---|---|---|---|---|')
foreach ($k in $R.legs.Keys) {
  $l = $R.legs[$k]
  $pp = if ($g.legs.Contains($k)) { "$($g.legs[$k].purge_proven)" } else { 'n/a (capped legs are reported, not gated)' }
  $md += "| $k | $($l.cold_ms_outside_sorted -join ', ') | $($l.cold_median_ms) | $($l.cold_max_ms) | $($l.warm_ms_outside_sorted -join ', ') | $pp |"
}
$md += ''
$md += "Gate state: **$($g.state)** (uncapped cold max of proven legs = $($g.uncapped_cold_max_ms) ms, limit $GateMs ms; legs with a proven purge: $(@($g.gated_legs) -join ', ')). Defender real-time protection: $($def.realtime_protection); legs distinguishable: $distinguishable."
if ($g.state -eq 'cold_not_achieved') {
  $md += ''; $md += '**Cold not achieved: this is not a pass.** Why:'
  foreach ($k in $UncappedLegs) { foreach ($w in @($g.legs[$k].not_proven_because)) { $md += "- $k - $w" } }
}
$md -join "`n" | Out-File -Encoding utf8 (Join-Path $OutDir 'coldstart.md')
if ($env:GITHUB_STEP_SUMMARY) { $md -join "`n" | Out-File -Append -Encoding utf8 $env:GITHUB_STEP_SUMMARY }
Write-Host ($md -join "`n")
Write-GateResult $g
exit 0
