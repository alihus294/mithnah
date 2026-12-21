# Windows platform layer of coldstart.ps1 (dot-sourced; replaced by a stub in the self-test, tools/ci/test/coldstart-stub.ps1).
# Windows PowerShell 5.1 compatible. Interface (the stub implements the same functions):
#   Get-OsInfo                                       -> @{ os; build; logical_processors }
#   Get-StandbyMb                                    -> standby list size in MB, or $null when the counters cannot be read
#   Invoke-MemList [int]cmd                          -> NTSTATUS of NtSetSystemInformation(SystemMemoryListInformation, cmd); 0 = success
#   Get-DefenderInfo                                 -> ordered hashtable (available, realtime_protection, ...)
#   Set-DefenderExclusion [string]path [bool]on      -> $true only when the exclusion list really has / lacks the path afterwards
#   Invoke-AppLaunch exe args dir capped rate startup timeoutMs -> @{ first_paint_ms_outside; exited; startup = key/value object or $null }
#   Invoke-SplashLaunch exe dir tag timeoutMs        -> @{ splash_ms_outside; method; main_entry_ms; window_created_ms; splash_painted_ms }
#                                                       for launcher.exe AND the control program (same timing-file contract, see the top of coldstart.ps1):
#                                                       splash_ms_outside = the number the gates use (the hook's splash_painted_ms, else the first VISIBLE
#                                                       top-level window polled from outside), $null when no splash appears; the three phase keys are
#                                                       $null when the program did not write them; the process and the app are killed afterwards
#   Get-LauncherStatic exe                           -> @{ size_bytes; imports; delay_imports; error } (tools/ci/pe-static.ps1; the stub returns canned values)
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
    if ($mm.Success) { $v = $mm.Groups[2].Value; $k = $mm.Groups[1].Value; $n = 0L; if ($k -ne 'git_rev' -and $k -ne 'version' -and $v -match '^-?\d+$' -and [long]::TryParse($v, [ref]$n)) { $o[$k] = $n } else { $o[$k] = $v } }
  }
  return $o
}

# Windows' time zone (ruling 783: the special starts set one ahead of Baghdad and put the old one back). A set that did not take is an error.
function Get-WindowsZoneId { return (Get-TimeZone).Id }
function Set-WindowsZoneId([string]$Id) {
  Set-TimeZone -Id $Id
  $now = (Get-TimeZone).Id
  if ($now -ne $Id) { throw "the zone is $now after Set-TimeZone -Id $Id" }
}

# The text of a file as it is at this moment, or $null (no file, or a writer holds it: no snapshot is better than a wrong one). Ruling 783.
function Read-FileSnapshot([string]$Path) {
  try {
    $fs = [IO.File]::Open($Path, [IO.FileMode]::Open, [IO.FileAccess]::Read, ([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
    try { $sr = New-Object IO.StreamReader($fs); return $sr.ReadToEnd() } finally { $fs.Dispose() }
  } catch { return $null }
}

# $SnapshotFile (ruling 783, the special starts only): the file whose text is taken at the moment the first paint is seen (within one poll, 20 ms), so that
# what the app did BEFORE its first frame can be told from what it does when it quits.
# Process creation -> first paint, measured from outside (the app writes <log>.startup at its first paint).
function Invoke-AppLaunch([string]$Exe, [string]$LaunchArgs, [string]$Dir, [bool]$Capped, [uint32]$Rate, [string]$Startup, [int]$TimeoutMs, [string]$SnapshotFile = '') {
  if (Test-Path $Startup) { Remove-Item $Startup -Force }
  $sw = [Diagnostics.Stopwatch]::StartNew()
  $proc = $null
  if ($Capped) { $null = [JobRun]::StartInJob($Exe, $LaunchArgs, 1, $Rate, 512MB, $Dir) }
  else { $proc = Start-Process -FilePath $Exe -ArgumentList $LaunchArgs -WorkingDirectory $Dir -PassThru }
  $firstPaint = $null
  $snapshot = $null
  while ($sw.ElapsedMilliseconds -lt $TimeoutMs) {
    if (Test-Path $Startup) { $firstPaint = $sw.ElapsedMilliseconds; if ($SnapshotFile) { $snapshot = Read-FileSnapshot $SnapshotFile }; break }
    Start-Sleep -Milliseconds 20
  }
  # let it exit by itself (0.5 s after paint, slower under the cap); then make sure nothing is left running
  $exited = $false
  if ($Capped) { $exited = [JobRun]::Wait(60000); if (-not $exited) { [JobRun]::Kill() }; [JobRun]::Close() }
  else { $exited = $proc.WaitForExit(60000); if (-not $exited) { $proc.Kill() } }
  $res = [ordered]@{ first_paint_ms_outside = $firstPaint; exited = $exited; startup = (Get-KvFile $Startup) }
  if ($SnapshotFile) { $res.time_file_at_first_frame = $snapshot }
  return $res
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

# Ruling 3: the launcher splash (and the control program) measured through the timing-file contract (top of coldstart.ps1):
# `<exe> --launcher-splash-only --launcher-splash-timing=<file>` paints, appends main_entry_ms / window_created_ms / splash_painted_ms (ms since the
# process was CREATED, GetProcessTimes, so loader time counts) and exits 0 without starting the app. Fallback for a program without the hook (or
# when the file stays empty): the time from CreateProcess to the first visible top-level window, polled from outside. $null = no splash seen.
# `method` says which one produced splash_ms_outside; both end up in coldstart.json.
function Read-TimingKey([string]$Text, [string]$Key) {
  $m = [regex]::Matches($Text, '(?m)^' + $Key + '=(\d+)\s*$')
  if ($m.Count) { return [int64]$m[$m.Count - 1].Groups[1].Value }
  return $null
}
function Invoke-SplashLaunch([string]$Exe, [string]$Dir, [string]$Tag, [int]$TimeoutMs) {
  $timingFile = Join-Path $Dir "$Tag.splash-timing.txt"
  if (Test-Path $timingFile) { Remove-Item $timingFile -Force }
  $sw = [Diagnostics.Stopwatch]::StartNew()
  $proc = Start-Process -FilePath $Exe -ArgumentList "--launcher-splash-only `"--launcher-splash-timing=$timingFile`"" -WorkingDirectory $Dir -PassThru
  $null = $proc.Handle
  $win = $null
  while ($sw.ElapsedMilliseconds -lt $TimeoutMs -and -not $proc.HasExited) {
    if ($null -eq $win -and [WinProbe]::HasVisibleWindow($proc.Id)) { $win = $sw.ElapsedMilliseconds }
    Start-Sleep -Milliseconds 5
  }
  $exitedMs = if ($proc.HasExited) { $sw.ElapsedMilliseconds } else { $null }
  try { if (-not $proc.HasExited) { $proc.Kill() } } catch {}
  Get-Process -Name mithnah -ErrorAction SilentlyContinue | Where-Object { try { $_.Path -and $_.Path.StartsWith($Dir, [StringComparison]::OrdinalIgnoreCase) } catch { $false } } | ForEach-Object { try { $_.Kill() } catch {} }
  $entry = $null; $created = $null; $hook = $null
  if (Test-Path $timingFile) {
    $text = Get-Content $timingFile -Raw
    if ($text) {
      $entry = Read-TimingKey $text 'main_entry_ms'
      $created = Read-TimingKey $text 'window_created_ms'
      $hook = Read-TimingKey $text 'splash_painted_ms'
    }
  }
  Start-Sleep -Milliseconds 300
  $r = [ordered]@{ method = 'first visible window polled from outside'; splash_ms_outside = $win; main_entry_ms = $entry; window_created_ms = $created
    splash_painted_ms = $hook; window_probe_ms = $win; process_exit_ms = $exitedMs }
  if ($null -ne $hook) { $r.method = 'timing file splash_painted_ms'; $r.splash_ms_outside = $hook }
  return $r
}

# The built launcher.exe, statically (ruling 39: size cap, load-time import allowlist). Pure .NET, see pe-static.ps1.
function Get-LauncherStatic([string]$Exe) { return (Get-PeStatic $Exe) }
