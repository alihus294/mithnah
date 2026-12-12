# Windows platform layer of coldstart.ps1 (dot-sourced; replaced by a stub in the self-test, tools/ci/test/coldstart-stub.ps1).
# Windows PowerShell 5.1 compatible. Interface (the stub implements the same functions):
#   Get-OsInfo                                       -> @{ os; build; logical_processors }
#   Get-StandbyMb                                    -> standby list size in MB, or $null when the counters cannot be read
#   Invoke-MemList [int]cmd                          -> NTSTATUS of NtSetSystemInformation(SystemMemoryListInformation, cmd); 0 = success
#   Get-DefenderInfo                                 -> ordered hashtable (available, realtime_protection, ...)
#   Set-DefenderExclusion [string]path [bool]on      -> $true only when the exclusion list really has / lacks the path afterwards
#   Invoke-AppLaunch exe args dir capped rate startup timeoutMs -> @{ first_paint_ms_outside; exited; startup = key/value object or $null }
#   Invoke-SplashLaunch launcherExe dir tag timeoutMs -> @{ splash_ms_outside } : process creation of launcher.exe -> its first VISIBLE top-level
#                                                       window (the splash), or $null when none appears; the launcher and the app are killed afterwards
. (Join-Path $PSScriptRoot 'jobrun.ps1')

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

function Get-OsInfo {
  $os = Get-CimInstance Win32_OperatingSystem
  return [ordered]@{ os = $os.Caption; build = $os.BuildNumber; logical_processors = [Environment]::ProcessorCount }
}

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

function Invoke-MemList([int]$Cmd) { return [MemList]::Command($Cmd) }

function Get-DefenderInfo {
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
  return $def
}

function Set-DefenderExclusion([string]$Path, [bool]$On) {
  try {
    if ($On) { Add-MpPreference -ExclusionPath $Path } else { Remove-MpPreference -ExclusionPath $Path -ErrorAction SilentlyContinue }
    $paths = @((Get-MpPreference).ExclusionPath)
    $has = [bool]($paths | Where-Object { $_ -and $Path.StartsWith($_.TrimEnd('\'), [StringComparison]::OrdinalIgnoreCase) })
    return ($has -eq $On)
  } catch { Write-Host "exclusion change failed: $($_.Exception.Message)"; return $false }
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

# Process creation -> first paint, measured from outside (the app writes <log>.startup at its first paint).
function Invoke-AppLaunch([string]$Exe, [string]$LaunchArgs, [string]$Dir, [bool]$Capped, [uint32]$Rate, [string]$Startup, [int]$TimeoutMs) {
  if (Test-Path $Startup) { Remove-Item $Startup -Force }
  $sw = [Diagnostics.Stopwatch]::StartNew()
  $proc = $null
  if ($Capped) { $null = [JobRun]::StartInJob($Exe, $LaunchArgs, 1, $Rate, 512MB, $Dir) }
  else { $proc = Start-Process -FilePath $Exe -ArgumentList $LaunchArgs -WorkingDirectory $Dir -PassThru }
  $firstPaint = $null
  while ($sw.ElapsedMilliseconds -lt $TimeoutMs) {
    if (Test-Path $Startup) { $firstPaint = $sw.ElapsedMilliseconds; break }
    Start-Sleep -Milliseconds 20
  }
  # let it exit by itself (0.5 s after paint, slower under the cap); then make sure nothing is left running
  $exited = $false
  if ($Capped) { $exited = [JobRun]::Wait(60000); if (-not $exited) { [JobRun]::Kill() }; [JobRun]::Close() }
  else { $exited = $proc.WaitForExit(60000); if (-not $exited) { $proc.Kill() } }
  return [ordered]@{ first_paint_ms_outside = $firstPaint; exited = $exited; startup = (Get-KvFile $Startup) }
}

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class WinProbe {
  delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc p, IntPtr l);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  // True when the process owns a visible top-level window (any size: a splash is a window as soon as it is shown).
  public static bool HasVisibleWindow(int pid) {
    bool found = false;
    EnumWindows(delegate (IntPtr h, IntPtr l) {
      uint p; GetWindowThreadProcessId(h, out p);
      if ((int)p == pid && IsWindowVisible(h)) { found = true; return false; }
      return true;
    }, IntPtr.Zero);
    return found;
  }
}
'@

# Ruling 1: the launcher shows its splash within 1.5 s cold. Primary metric: 6A's measurement hook (launcher/README.md section 9),
# `launcher.exe --launcher-splash-only --launcher-splash-timing=<file>` paints the splash, writes splash_painted_ms=<ms since the launcher
# process was CREATED (GetProcessTimes, so loader time counts) to the first paint> and exits 0 without starting the app. Fallback for a
# launcher without the hook (or when the hook file stays empty): the time from CreateProcess to the first visible top-level window, polled
# from outside. $null = no splash seen. `method` says which one produced the number; both end up in coldstart.json.
function Invoke-SplashLaunch([string]$LauncherExe, [string]$Dir, [string]$Tag, [int]$TimeoutMs) {
  $timingFile = Join-Path $Dir "$Tag.splash-timing.txt"
  if (Test-Path $timingFile) { Remove-Item $timingFile -Force }
  $sw = [Diagnostics.Stopwatch]::StartNew()
  $proc = Start-Process -FilePath $LauncherExe -ArgumentList "--launcher-splash-only `"--launcher-splash-timing=$timingFile`"" -WorkingDirectory $Dir -PassThru
  $null = $proc.Handle
  $win = $null
  while ($sw.ElapsedMilliseconds -lt $TimeoutMs -and -not $proc.HasExited) {
    if ($null -eq $win -and [WinProbe]::HasVisibleWindow($proc.Id)) { $win = $sw.ElapsedMilliseconds }
    Start-Sleep -Milliseconds 5
  }
  $exitedMs = if ($proc.HasExited) { $sw.ElapsedMilliseconds } else { $null }
  try { if (-not $proc.HasExited) { $proc.Kill() } } catch {}
  Get-Process -Name mithnah -ErrorAction SilentlyContinue | Where-Object { try { $_.Path -and $_.Path.StartsWith($Dir, [StringComparison]::OrdinalIgnoreCase) } catch { $false } } | ForEach-Object { try { $_.Kill() } catch {} }
  $hook = $null
  if (Test-Path $timingFile) {
    $m = [regex]::Matches((Get-Content $timingFile -Raw), 'splash_painted_ms=(\d+)')
    if ($m.Count) { $hook = [int64]$m[$m.Count - 1].Groups[1].Value }
  }
  Start-Sleep -Milliseconds 300
  if ($null -ne $hook) { return [ordered]@{ splash_ms_outside = $hook; method = 'launcher hook splash_painted_ms'; window_probe_ms = $win; process_exit_ms = $exitedMs } }
  return [ordered]@{ splash_ms_outside = $win; method = 'first visible window polled from outside'; window_probe_ms = $win; process_exit_ms = $exitedMs }
}
