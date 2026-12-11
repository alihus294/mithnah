<#
 Cold first-paint measurement (Phase 2 ruling 8, work order F-A). Windows PowerShell 5.1 compatible (CI: shell: powershell, as admin).
 Usage: powershell -File coldstart.ps1 -AppDir stage\app -OutDir out-ci\coldstart [-Runs 5]
 Measures process creation -> first paint (outside the app, like footprint.ps1) of the staged mithnah.exe in four legs, 5 cold runs each
 (+ 1 deliberately warm run per leg as a control):
     defender exclusion OFF | ON   x   uncapped | capped (Job Object: 1 core, 10% of one core, 512 MB, as the wall PC is simulated)
 "Cold" means: a fresh copy of the app tree in a NEW directory (no path-keyed scan result or cache) AND the OS standby (file cache) list purged
 right before the launch (NtSetSystemInformation SystemMemoryListInformation, documented behaviour used by RAMMap/EmptyStandbyList; no download).
 The standby size before/after and the warm control are recorded, so a purge that did not work shows up as cold ~ warm. Qt's own font
 database reads C:\Windows\Fonts on the first text draw; that folder is NOT copied and NOT excluded, so it is cold only through the purge.
 Defender legs: real-time protection state and the exclusion list are recorded; if real-time protection is off, the legs are reported as
 "not distinguishable" instead of claiming a difference. Exclusion = the directory holding the app copies (what an operator could set).
 Writes coldstart.json and ALWAYS exits 0 after measuring: the gate (uncapped cold <= 5 s, max of the runs, both Defender legs) is evaluated
 by the last CI step from coldstart.json, so a red gate does not hide the other evidence. -Gate re-evaluates an existing json and exits 1 on FAIL.
#>
param(
  [string]$AppDir = 'stage\app',
  [string]$OutDir = 'out-ci\coldstart',
  [int]$Runs = 5,
  [int]$GateMs = 5000,
  [switch]$Gate
)
$ErrorActionPreference = 'Stop'

if ($Gate) {
  $j = Get-Content (Join-Path $OutDir 'coldstart.json') -Raw | ConvertFrom-Json
  $g = $j.gate
  Write-Host ("COLD START GATE: uncapped cold first paint max = {0} ms (limit {1} ms): {2}" -f $g.uncapped_cold_max_ms, $g.limit_ms, $(if ($g.pass) { 'PASS' } else { 'FAIL' }))
  if (-not $g.pass) { exit 1 }
  exit 0
}

. (Join-Path $PSScriptRoot 'jobrun.ps1')
$AppDir = (Resolve-Path $AppDir).Path
$null = New-Item -ItemType Directory -Force -Path $OutDir
$OutDir = (Resolve-Path $OutDir).Path
$tempBase = if ($env:RUNNER_TEMP) { $env:RUNNER_TEMP } else { $env:TEMP }
$Work = Join-Path $tempBase 'mithnah-coldstart'
if (Test-Path $Work) { Remove-Item -Recurse -Force $Work }
$null = New-Item -ItemType Directory -Force -Path $Work

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class MemList {
  [DllImport("ntdll.dll")] static extern int RtlAdjustPrivilege(int privilege, bool enable, bool currentThread, out bool previous);
  [DllImport("ntdll.dll")] static extern int NtSetSystemInformation(int infoClass, IntPtr info, int length);
  // SystemMemoryListInformation = 80. Commands: 2 empty working sets, 3 flush modified list, 4 purge standby list.
  public static int Command(int cmd) {
    bool prev; int st = RtlAdjustPrivilege(13 /*SE_PROF_SINGLE_PROCESS_PRIVILEGE*/, true, false, out prev);
    if (st != 0) return st;
    IntPtr p = Marshal.AllocHGlobal(4);
    try { Marshal.WriteInt32(p, cmd); return NtSetSystemInformation(80, p, 4); } finally { Marshal.FreeHGlobal(p); }
  }
}
'@

function Get-StandbyMb {
  try {
    $sum = 0.0
    foreach ($n in 'Standby Cache Reserve Bytes', 'Standby Cache Normal Priority Bytes', 'Standby Cache Core Bytes') {
      $c = New-Object System.Diagnostics.PerformanceCounter('Memory', $n, '', $true)
      $sum += $c.NextValue()
    }
    return [math]::Round($sum / 1MB, 1)
  } catch { return $null }
}

function Clear-FileCache {
  $before = Get-StandbyMb
  $r = [ordered]@{ standby_mb_before = $before }
  $r.empty_working_sets_status = [MemList]::Command(2)
  $r.flush_modified_status = [MemList]::Command(3)
  $r.purge_standby_status = [MemList]::Command(4)
  Start-Sleep -Milliseconds 300
  $r.standby_mb_after = Get-StandbyMb
  return $r
}

function Get-KvFile([string]$Path) {
  if (-not (Test-Path $Path)) { return $null }
  $o = [ordered]@{}
  foreach ($l in (Get-Content $Path)) {
    $mm = [regex]::Match($l, '^(\w+)=(.*)$')
    if ($mm.Success) { $v = $mm.Groups[2].Value; if ($v -match '^-?\d+$') { $o[$mm.Groups[1].Value] = [int]$v } else { $o[$mm.Groups[1].Value] = $v } }
  }
  return $o
}

# ---- Defender state ------------------------------------------------------------------------------------------------
$def = [ordered]@{ available = $false }
try {
  $st = Get-MpComputerStatus
  $def.available = $true
  $def.realtime_protection = [bool]$st.RealTimeProtectionEnabled
  $def.antivirus_enabled = [bool]$st.AntivirusEnabled
  $def.antispyware_signature_version = "$($st.AntispywareSignatureVersion)"
  $def.engine_version = "$($st.AMEngineVersion)"
  $def.tamper_protected = "$($st.IsTamperProtected)"
  $pref = Get-MpPreference
  $def.exclusion_paths_at_start = @($pref.ExclusionPath)
  $def.exclusion_processes_at_start = @($pref.ExclusionProcess)
  $def.disable_realtime_monitoring_pref = "$($pref.DisableRealtimeMonitoring)"
} catch { $def.error = $_.Exception.Message }
Write-Host ("Defender: " + ($def | ConvertTo-Json -Compress))
$distinguishable = [bool]($def.available -and $def.realtime_protection)

function Set-Exclusion([bool]$On) {
  if (-not $def.available) { return $false }
  try {
    if ($On) { Add-MpPreference -ExclusionPath $Work } else { Remove-MpPreference -ExclusionPath $Work -ErrorAction SilentlyContinue }
    $paths = @((Get-MpPreference).ExclusionPath)
    $has = [bool]($paths | Where-Object { $_ -and $Work.StartsWith($_.TrimEnd('\'), [StringComparison]::OrdinalIgnoreCase) })
    return ($has -eq $On)
  } catch { Write-Host "exclusion change failed: $($_.Exception.Message)"; return $false }
}

# ---- one launch --------------------------------------------------------------------------------------------------------
$ncpu = [Environment]::ProcessorCount
$rate = [uint32][math]::Max(1, [math]::Round(1000 / $ncpu))

function Measure-Launch([string]$Dir, [string]$Tag, [bool]$Capped) {
  $exe = Join-Path $Dir 'mithnah.exe'
  $log = Join-Path $OutDir "$Tag.csv"
  $startup = "$log.startup"
  if (Test-Path $startup) { Remove-Item $startup -Force }
  $args1 = "--size 1920x1080 --exit-after-first-paint 0.5 --tick-log `"$log`""
  $sw = [Diagnostics.Stopwatch]::StartNew()
  $proc = $null
  if ($Capped) { $null = [JobRun]::StartInJob($exe, $args1, 1, $rate, 512MB, $Dir) }
  else { $proc = Start-Process -FilePath $exe -ArgumentList $args1 -WorkingDirectory $Dir -PassThru }
  $firstPaint = $null
  while ($sw.ElapsedMilliseconds -lt 120000) {
    if (Test-Path $startup) { $firstPaint = $sw.ElapsedMilliseconds; break }
    Start-Sleep -Milliseconds 20
  }
  # let it exit by itself (0.5 s after paint, slower under the cap); then make sure nothing is left running
  $exited = $false
  if ($Capped) { $exited = [JobRun]::Wait(60000); if (-not $exited) { [JobRun]::Kill() }; [JobRun]::Close() }
  else { $exited = $proc.WaitForExit(60000); if (-not $exited) { $proc.Kill() } }
  $kv = Get-KvFile $startup
  return [ordered]@{
    tag = $Tag; capped = $Capped; first_paint_ms_outside = $firstPaint
    first_paint_ms_inside = $(if ($kv) { $kv.first_paint_ms } else { $null }); shown_ms_inside = $(if ($kv) { $kv.shown_ms } else { $null })
    paint_clock_ms = $(if ($kv) { $kv.paint_clock_ms } else { $null }); paint_slide_ms = $(if ($kv) { $kv.paint_slide_ms } else { $null })
    exited_by_itself = $exited
  }
}

function Measure-Leg([string]$LegName, [bool]$Capped) {
  $runs = @()
  $src = $AppDir
  for ($i = 1; $i -le $Runs; $i++) {
    $dir = Join-Path $Work "$LegName-$i\app"
    $null = New-Item -ItemType Directory -Force -Path $dir
    Copy-Item -Path (Join-Path $src '*') -Destination $dir -Recurse -Force
    $cache = Clear-FileCache
    $m = Measure-Launch $dir "$LegName-cold$i" $Capped
    $m.cache_purge = $cache
    $m.kind = 'cold'
    Write-Host ("{0,-28} first paint {1,6} ms outside, {2,6} ms inside (standby {3} -> {4} MB)" -f $m.tag, $m.first_paint_ms_outside, $m.first_paint_ms_inside, $cache.standby_mb_before, $cache.standby_mb_after)
    $runs += $m
  }
  # control: the same tree launched again at once, file cache warm. If the cold runs look like this, the purge did not work.
  $dir = Join-Path $Work "$LegName-$Runs\app"
  $w = Measure-Launch $dir "$LegName-warm" $Capped
  $w.kind = 'warm_control'
  Write-Host ("{0,-28} first paint {1,6} ms outside, {2,6} ms inside" -f $w.tag, $w.first_paint_ms_outside, $w.first_paint_ms_inside)
  $cold = @($runs | ForEach-Object { $_.first_paint_ms_outside } | Where-Object { $_ -ne $null } | Sort-Object)
  $sum = [ordered]@{
    runs = $runs; warm_control = $w
    cold_ms_outside_sorted = $cold
    cold_min_ms = $(if ($cold.Count) { $cold[0] } else { $null })
    cold_median_ms = $(if ($cold.Count) { $cold[[math]::Floor(($cold.Count - 1) / 2)] } else { $null })
    cold_max_ms = $(if ($cold.Count) { $cold[$cold.Count - 1] } else { $null })
    all_runs_painted = ($cold.Count -eq $Runs)
  }
  return $sum
}

$R = [ordered]@{
  environment = [ordered]@{ os = (Get-CimInstance Win32_OperatingSystem).Caption; build = (Get-CimInstance Win32_OperatingSystem).BuildNumber; logical_processors = $ncpu
    cap_rate_1_100_pct_of_total = $rate; runs_per_leg = $Runs; app_dir = $AppDir; powershell = $PSVersionTable.PSVersion.ToString() }
  defender = $def
  defender_legs_distinguishable = $distinguishable
  legs = [ordered]@{}
}
if (-not $distinguishable) { $R.defender_note = 'Defender real-time protection is not active on this machine: the with/without exclusion legs run the same conditions and must not be read as a measured Defender effect.' }

foreach ($excl in @($false, $true)) {
  $okSet = Set-Exclusion $excl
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
$null = Set-Exclusion $false

# gate: uncapped cold first paint, the worst run of both Defender legs
$unc = @($R.legs['noexcl-uncapped'].cold_ms_outside_sorted) + @($R.legs['excl-uncapped'].cold_ms_outside_sorted)
$allPainted = $R.legs['noexcl-uncapped'].all_runs_painted -and $R.legs['excl-uncapped'].all_runs_painted
$maxUnc = if ($unc.Count) { ($unc | Measure-Object -Maximum).Maximum } else { $null }
$R.gate = [ordered]@{ metric = 'uncapped cold first paint, process creation to first paint, max over 2 x runs'; limit_ms = $GateMs
  uncapped_cold_max_ms = $maxUnc; pass = [bool]($allPainted -and $maxUnc -ne $null -and $maxUnc -le $GateMs)
  capped_reported_not_gated = [ordered]@{ noexcl_max_ms = $R.legs['noexcl-capped'].cold_max_ms; excl_max_ms = $R.legs['excl-capped'].cold_max_ms } }

$R | ConvertTo-Json -Depth 8 | Out-File -Encoding utf8 (Join-Path $OutDir 'coldstart.json')
$md = @('### Cold first paint (windows-2022, staged app, outside measurement, ms)', '', '| leg | cold runs (sorted) | median | max | warm control |', '|---|---|---|---|---|')
foreach ($k in $R.legs.Keys) { $l = $R.legs[$k]; $md += "| $k | $($l.cold_ms_outside_sorted -join ', ') | $($l.cold_median_ms) | $($l.cold_max_ms) | $($l.warm_control.first_paint_ms_outside) |" }
$md += ''; $md += "Gate (uncapped, max of both Defender legs <= $GateMs ms): max = $maxUnc ms, pass = $($R.gate.pass). Defender real-time protection: $($def.realtime_protection); legs distinguishable: $distinguishable."
$md -join "`n" | Out-File -Encoding utf8 (Join-Path $OutDir 'coldstart.md')
if ($env:GITHUB_STEP_SUMMARY) { $md -join "`n" | Out-File -Append -Encoding utf8 $env:GITHUB_STEP_SUMMARY }
Write-Host ($md -join "`n")
exit 0
