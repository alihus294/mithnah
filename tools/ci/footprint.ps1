<#
 Footprint regression for the real Mithnah installer (checks W5, W6 + decisions 5 and 6 of docs/rebuild/PHASE1-ORDERS.md).
 Windows PowerShell 5.1 compatible (CI runs it with shell: powershell). Adapted from spikes/footprint/measure.ps1.
 Usage: powershell -File footprint.ps1 -Installer Mithnah-setup.exe -OutDir out-footprint
 Writes footprint.json (+ screenshots, tick logs) into OutDir and exits 1 if any threshold fails.
 Gates (all under the 1-core / 10%-of-a-core / 512 MB Job Object cap unless stated):
   installer <= 20 MB, installed <= 45 MB, private working set <= 80 MB, idle CPU <= 2%, silent install <= 30 s,
   app alone under cap: tick lateness < 250 ms (after 5-tick warm-up), first paint <= 5 s (process start to first paint, measured outside),
   under contention (a CPU hog in the same capped job, decision 5): no crash, minute rollover <= 2 s late, recovery < 250 ms once the hog stops.
#>
param(
  [Parameter(Mandatory=$true)][string]$Installer,
  [string]$OutDir = 'out-footprint',
  [string]$InstallDir = (Join-Path $env:LOCALAPPDATA 'Programs\Mithnah'),
  [int]$IdleSeconds = 60,
  [int]$ThrottleSeconds = 600,
  [int]$HogSeconds = 70,
  [int]$RecoverSeconds = 25,
  [switch]$SkipThrottle
)
$ErrorActionPreference = 'Stop'
$null = New-Item -ItemType Directory -Force -Path $OutDir
$OutDir = (Resolve-Path $OutDir).Path
$Installer = (Resolve-Path $Installer).Path

$T = [ordered]@{
  installer_mb_max = 20; installed_mb_max = 45; private_ws_mb_max = 80;
  idle_cpu_pct_max = 2.0; silent_install_s_max = 30; tick_late_ms_max = 250
  first_paint_throttled_ms_max = 5000; contention_rollover_late_ms_max = 2000; contention_recovery_grace_s = 5
}
$R = [ordered]@{}
$checks = [ordered]@{}
function Check([string]$name, [bool]$ok, $value, $limit) {
  $script:checks[$name] = [ordered]@{ pass = $ok; value = $value; limit = $limit }
  Write-Host ("{0,-5} {1} = {2} (limit {3})" -f $(if ($ok) { 'PASS' } else { 'FAIL' }), $name, $value, $limit)
}

# ---- environment ------------------------------------------------------------------------------------------
$os = Get-CimInstance Win32_OperatingSystem
$R.environment = [ordered]@{
  os = $os.Caption; build = $os.BuildNumber; version = $os.Version; arch = $os.OSArchitecture
  logical_processors = [Environment]::ProcessorCount; ram_mb = [math]::Round($os.TotalVisibleMemorySize / 1024)
  runner = $env:RUNNER_NAME; image = $env:ImageVersion; powershell = $PSVersionTable.PSVersion.ToString()
}
Add-Type -AssemblyName System.Windows.Forms
$R.environment.screen = "{0}x{1}" -f [System.Windows.Forms.SystemInformation]::PrimaryMonitorSize.Width, [System.Windows.Forms.SystemInformation]::PrimaryMonitorSize.Height

# ---- helpers ---------------------------------------------------------------------------------------------
Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
public static class JobRun {
  [StructLayout(LayoutKind.Sequential)] struct BASIC { public long PerProcessUserTimeLimit, PerJobUserTimeLimit; public uint LimitFlags; public UIntPtr MinWS, MaxWS; public uint ActiveProcessLimit; public UIntPtr Affinity; public uint PriorityClass, SchedulingClass; }
  [StructLayout(LayoutKind.Sequential)] struct IOC { public ulong a, b, c, d, e, f; }
  [StructLayout(LayoutKind.Sequential)] struct EXT { public BASIC Basic; public IOC Io; public UIntPtr ProcessMemoryLimit, JobMemoryLimit, PeakProcessMemoryUsed, PeakJobMemoryUsed; }
  [StructLayout(LayoutKind.Sequential)] struct CPURATE { public uint ControlFlags; public uint CpuRate; }
  [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct STARTUPINFO { public int cb; public string r, d, t; public int x, y, xs, ys, xc, yc, fill, flags; public short show, res2; public IntPtr res2p, hin, hout, herr; }
  [StructLayout(LayoutKind.Sequential)] struct PI { public IntPtr hProcess, hThread; public int pid, tid; }
  [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern IntPtr CreateJobObject(IntPtr a, string name);
  [DllImport("kernel32.dll", SetLastError = true)] static extern bool SetInformationJobObject(IntPtr job, int cls, IntPtr info, int len);
  [DllImport("kernel32.dll", SetLastError = true)] static extern bool AssignProcessToJobObject(IntPtr job, IntPtr proc);
  [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool CreateProcess(string app, string cmd, IntPtr pa, IntPtr ta, bool inh, uint flags, IntPtr env, string cwd, ref STARTUPINFO si, out PI pi);
  [DllImport("kernel32.dll")] static extern uint ResumeThread(IntPtr t);
  [DllImport("kernel32.dll")] static extern uint WaitForSingleObject(IntPtr h, uint ms);
  [DllImport("kernel32.dll")] static extern bool GetExitCodeProcess(IntPtr h, out uint code);
  [DllImport("kernel32.dll")] static extern bool TerminateProcess(IntPtr h, uint code);
  [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
  public static IntPtr Job; public static IntPtr Proc; public static int Pid;
  static void Set(int cls, object s) {
    int n = Marshal.SizeOf(s.GetType()); IntPtr p = Marshal.AllocHGlobal(n);
    try { Marshal.StructureToPtr(s, p, false); if (!SetInformationJobObject(Job, cls, p, n)) throw new Win32Exception(Marshal.GetLastWin32Error(), "SetInformationJobObject " + cls); }
    finally { Marshal.FreeHGlobal(p); }
  }
  // affinityMask: 1 = single core. cpuRate: hard cap in 1/100 percent of TOTAL system CPU. memBytes: per-process commit limit.
  public static int StartInJob(string exe, string args, ulong affinityMask, uint cpuRate, ulong memBytes, string cwd) {
    Job = CreateJobObject(IntPtr.Zero, null);
    if (Job == IntPtr.Zero) throw new Win32Exception();
    EXT e = new EXT();
    e.Basic.LimitFlags = 0x10 /*AFFINITY*/ | 0x100 /*PROCESS_MEMORY*/ | 0x2000 /*KILL_ON_JOB_CLOSE*/;
    e.Basic.Affinity = new UIntPtr(affinityMask); e.ProcessMemoryLimit = new UIntPtr(memBytes);
    Set(9, e);
    CPURATE c = new CPURATE(); c.ControlFlags = 1 /*ENABLE*/ | 4 /*HARD_CAP*/; c.CpuRate = cpuRate; Set(15, c);
    STARTUPINFO si = new STARTUPINFO(); si.cb = Marshal.SizeOf(typeof(STARTUPINFO)); PI pi;
    if (!CreateProcess(exe, "\"" + exe + "\" " + args, IntPtr.Zero, IntPtr.Zero, false, 0x4 /*SUSPENDED*/, IntPtr.Zero, cwd, ref si, out pi)) throw new Win32Exception();
    if (!AssignProcessToJobObject(Job, pi.hProcess)) { int err = Marshal.GetLastWin32Error(); TerminateProcess(pi.hProcess, 1); throw new Win32Exception(err, "AssignProcessToJobObject"); }
    ResumeThread(pi.hThread); CloseHandle(pi.hThread);
    Proc = pi.hProcess; Pid = pi.pid; return pi.pid;
  }
  // Start another process inside the already created job (same limits and shared CPU cap).
  public static int AddProcess(string exe, string args, string cwd) {
    STARTUPINFO si = new STARTUPINFO(); si.cb = Marshal.SizeOf(typeof(STARTUPINFO)); PI pi;
    if (!CreateProcess(exe, "\"" + exe + "\" " + args, IntPtr.Zero, IntPtr.Zero, false, 0x4, IntPtr.Zero, cwd, ref si, out pi)) throw new Win32Exception();
    if (!AssignProcessToJobObject(Job, pi.hProcess)) { int err = Marshal.GetLastWin32Error(); TerminateProcess(pi.hProcess, 1); throw new Win32Exception(err, "AssignProcessToJobObject"); }
    ResumeThread(pi.hThread); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return pi.pid;
  }
  public static bool Wait(int ms) { return WaitForSingleObject(Proc, (uint)ms) == 0; }
  public static int ExitCode() { uint c; GetExitCodeProcess(Proc, out c); return unchecked((int)c); }
  public static void Kill() { TerminateProcess(Proc, 99); }
  public static void Close() { if (Proc != IntPtr.Zero) CloseHandle(Proc); if (Job != IntPtr.Zero) CloseHandle(Job); Proc = IntPtr.Zero; Job = IntPtr.Zero; }
}
'@

function Get-TickStats([string]$Csv, [int]$WarmupTicks = 0) {
  # WarmupTicks: ticks 1..N are startup transient (first paint / font warm-up, plus the cap catching up under the job
  # throttle). Both the raw maximum and the post-warm-up maximum are reported; gates use the post-warm-up value.
  if (-not (Test-Path $Csv)) { return $null }
  $rows = @(Import-Csv $Csv)
  $all = @($rows | ForEach-Object { [double]$_.late_ms })
  if ($all.Count -eq 0) { return @{ ticks = 0; max_late_ms = $null } }
  $late = if ($WarmupTicks -gt 0 -and $all.Count -gt $WarmupTicks) { @($all[$WarmupTicks..($all.Count - 1)]) } else { $all }
  $sorted = $late | Sort-Object
  return [ordered]@{ ticks = $all.Count; warmup_ticks_excluded = $WarmupTicks
    max_late_ms_including_warmup = ($all | Measure-Object -Maximum).Maximum; first_tick_late_ms = $all[0]
    max_late_ms = ($late | Measure-Object -Maximum).Maximum; min_late_ms = ($late | Measure-Object -Minimum).Minimum
    p99_late_ms = $sorted[[math]::Min($sorted.Count - 1, [math]::Floor($sorted.Count * 0.99))]
    mean_late_ms = [math]::Round((($late | Measure-Object -Average).Average), 2) }
}

function Get-KvFile([string]$Path) {
  # mithnah writes key=value lines next to the tick log: <log>.startup (first_paint_ms, shown_ms, paint_<section>_ms, engine, hinting,
  # platform, version, git_rev) and <log>.exit (paints, paint_total_ms, ticks, max_late_ms). Numbers become [int], the rest stay text.
  if (-not (Test-Path $Path)) { return $null }
  $o = [ordered]@{}
  foreach ($l in (Get-Content $Path)) {
    $mm = [regex]::Match($l, '^(\w+)=(.*)$')
    if ($mm.Success) { $v = $mm.Groups[2].Value; if ($v -match '^-?\d+$') { $o[$mm.Groups[1].Value] = [int]$v } else { $o[$mm.Groups[1].Value] = $v } }
  }
  return $o
}

function Get-PrivateWsMb([int]$ProcId, [string]$Name) {
  # "Working Set - Private" perf counter (Vista+): the pages only this process uses, resident in RAM.
  try {
    $cat = New-Object System.Diagnostics.PerformanceCounterCategory('Process')
    foreach ($inst in $cat.GetInstanceNames() | Where-Object { $_ -like "$Name*" }) {
      $idc = New-Object System.Diagnostics.PerformanceCounter('Process', 'ID Process', $inst, $true)
      if ([int]$idc.NextValue() -eq $ProcId) {
        $c = New-Object System.Diagnostics.PerformanceCounter('Process', 'Working Set - Private', $inst, $true)
        return [math]::Round($c.NextValue() / 1MB, 2)
      }
    }
  } catch { Write-Host "perf counter failed: $($_.Exception.Message)" }
  return $null
}

function Save-Desktop([string]$Path) {
  try {
    Add-Type -AssemblyName System.Windows.Forms, System.Drawing
    $b = [System.Windows.Forms.SystemInformation]::VirtualScreen
    $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($b.Left, $b.Top, 0, 0, $bmp.Size)
    $bmp.Save($Path, [System.Drawing.Imaging.ImageFormat]::Png); $g.Dispose(); $bmp.Dispose()
    return $true
  } catch { Write-Host "desktop screenshot failed: $($_.Exception.Message)"; return $false }
}


function Get-NowMs { [long]([DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds()) }

# Start the app in the capped job and wait until it writes its .startup file (= first paint done). Returns elapsed ms measured
# OUTSIDE the app (process creation to first paint, includes DLL loading), or $null on timeout.
function Wait-FirstPaint([string]$StartupFile, [Diagnostics.Stopwatch]$Clock, [int]$TimeoutMs = 60000) {
  while ($Clock.ElapsedMilliseconds -lt $TimeoutMs) {
    if (Test-Path $StartupFile) { return $Clock.ElapsedMilliseconds }
    Start-Sleep -Milliseconds 50
  }
  return $null
}

# ---- 1. installer size, silent install timing, installed size --------------------------------------------------
$instMb = [math]::Round((Get-Item $Installer).Length / 1MB, 3)
Check 'installer_size_mb' ($instMb -le $T.installer_mb_max) $instMb $T.installer_mb_max
if (Test-Path $InstallDir) { Remove-Item -Recurse -Force $InstallDir }
$sw = [Diagnostics.Stopwatch]::StartNew()
$pi = Start-Process -FilePath $Installer -ArgumentList '/S' -PassThru -Wait
$sw.Stop()
$installS = [math]::Round($sw.Elapsed.TotalSeconds, 2)
$launcher = Join-Path $InstallDir 'launcher.exe'
$exe = Join-Path $InstallDir 'app\mithnah.exe'
if (-not (Test-Path $exe)) { throw "installer exit code $($pi.ExitCode) but $exe does not exist" }
Check 'silent_install_exit_code' ($pi.ExitCode -eq 0) $pi.ExitCode 0
Check 'silent_install_s' ($installS -le $T.silent_install_s_max) $installS $T.silent_install_s_max
Check 'launcher_installed' (Test-Path $launcher) (Test-Path $launcher) $true
$files = Get-ChildItem -Recurse -File $InstallDir
$installedMb = [math]::Round((($files | Measure-Object Length -Sum).Sum) / 1MB, 3)
Check 'installed_size_mb' ($installedMb -le $T.installed_mb_max) $installedMb $T.installed_mb_max
$R.install = [ordered]@{ installer_bytes = (Get-Item $Installer).Length; installed_bytes = ($files | Measure-Object Length -Sum).Sum; file_count = $files.Count; silent_install_seconds = $installS; install_dir = $InstallDir }
$appDir = Join-Path $InstallDir 'app'

# ---- 2. W5: start (cold), screenshot, memory + idle CPU, clean exit -------------------------------------------------
$shot = Join-Path $OutDir 'screenshot.png'
$tickIdle = Join-Path $OutDir 'tick-idle.csv'
$warm = 10
# Cold start on a fresh runner can take 30+ s to first paint, so the app lives long enough for: cold start + warm-up + the
# whole sampling window + slack. The sampling window only starts after first paint and is checked to be fully inside the app's life.
$runFor = 90 + $warm + $IdleSeconds + 40
$args1 = "--size 1920x1080 --screenshot `"$shot`" --tick-log `"$tickIdle`" --exit-after $runFor"
$coldClock = [Diagnostics.Stopwatch]::StartNew()
$p = Start-Process -FilePath $exe -ArgumentList $args1 -WorkingDirectory $appDir -PassThru
$null = $p.Handle
$coldFirstPaintMs = Wait-FirstPaint "$tickIdle.startup" $coldClock 90000
Check 'app_started' (-not $p.HasExited) (-not $p.HasExited) $true
Start-Sleep -Seconds $warm
if (Test-Path $shot) { Write-Host "app screenshot: $((Get-Item $shot).Length) bytes" }
$null = Save-Desktop (Join-Path $OutDir 'desktop.png')
$startup = Get-KvFile "$tickIdle.startup"
Check 'font_engine_is_freetype' ($startup -ne $null -and $startup.engine -eq 'Freetype') $(if ($startup) { $startup.engine } else { $null }) 'Freetype'
Check 'font_hinting_is_none' ($startup -ne $null -and $startup.hinting -eq 'none') $(if ($startup) { $startup.hinting } else { $null }) 'none'
# CPU time is read three independent ways: a single counter read 0 over a 60 s window in CI runs 48833115468 and 48836764922 although the
# app painted ~22 times per second (the throttled run, which uses GetProcessById, measured 0.68%). The gate uses the largest delta, and a
# window with no CPU time in ANY reading fails 'idle_cpu_measurement_is_live' instead of passing as 0%.
function Get-CpuReadings([int]$ProcId) {
  $o = [ordered]@{}
  try { $o.dotnet_fresh_s = [Diagnostics.Process]::GetProcessById($ProcId).TotalProcessorTime.TotalSeconds } catch { $o.dotnet_fresh_s = $null }
  try { $o.get_process_cpu_s = [double](Get-Process -Id $ProcId -ErrorAction Stop).CPU } catch { $o.get_process_cpu_s = $null }
  try { $w = Get-CimInstance Win32_Process -Filter "ProcessId=$ProcId" -ErrorAction Stop; $o.cim_s = ([double]$w.KernelModeTime + [double]$w.UserModeTime) / 1e7 } catch { $o.cim_s = $null }
  return $o
}
$cpuA = Get-CpuReadings $p.Id; $t0 = Get-Date
$pws = @()
$end = $t0.AddSeconds($IdleSeconds)
while ((Get-Date) -lt $end) {
  $v = Get-PrivateWsMb $p.Id 'mithnah'
  if ($v -ne $null) { $pws += $v }
  Start-Sleep -Seconds 5
  $p.Refresh()
}
$cpuB = Get-CpuReadings $p.Id; $t1 = Get-Date
$p.Refresh()
$winS = ($t1 - $t0).TotalSeconds
$cpuDeltas = [ordered]@{}
foreach ($k in $cpuA.Keys) { if ($cpuA[$k] -ne $null -and $cpuB[$k] -ne $null) { $cpuDeltas[$k] = [math]::Round($cpuB[$k] - $cpuA[$k], 4) } }
$cpuMaxS = if ($cpuDeltas.Count) { ($cpuDeltas.Values | Measure-Object -Maximum).Maximum } else { 0 }
$cpuPct = [math]::Round(($cpuMaxS / $winS) * 100, 3)
$pwsMax = if ($pws.Count) { ($pws | Measure-Object -Maximum).Maximum } else { $null }
$pwsAvg = if ($pws.Count) { [math]::Round(($pws | Measure-Object -Average).Average, 2) } else { $null }
$aliveAtEnd = -not $p.HasExited
Check 'idle_window_process_alive_throughout' ($aliveAtEnd -and $pws.Count -ge ($IdleSeconds / 5 - 1)) "alive=$aliveAtEnd samples=$($pws.Count)" 'alive, >= 11 samples'
$ws64 = [math]::Round($p.WorkingSet64 / 1MB, 2); $pm64 = [math]::Round($p.PrivateMemorySize64 / 1MB, 2)
Check 'private_working_set_mb_max' ($pwsMax -ne $null -and $pwsMax -le $T.private_ws_mb_max) $pwsMax $T.private_ws_mb_max
Check 'idle_cpu_percent_of_one_core' ($cpuPct -le $T.idle_cpu_pct_max) $cpuPct $T.idle_cpu_pct_max
Check 'idle_cpu_measurement_is_live' ($cpuMaxS -gt 0) (($cpuDeltas.GetEnumerator() | ForEach-Object { "$($_.Key)=$($_.Value)s" }) -join ' ') '> 0 s in some reading (a frozen counter must not pass as 0%)'
Check 'screenshot_written' ((Test-Path $shot) -and (Get-Item $shot).Length -gt 10000) $(if (Test-Path $shot) { (Get-Item $shot).Length } else { 0 }) '>10000 bytes'
if (-not $p.WaitForExit(($runFor + 30) * 1000)) { $p.Kill(); Check 'clean_exit' $false 'timeout' 0 } else { Check 'clean_exit' ($p.ExitCode -eq 0) $p.ExitCode 0 }
$R.w5 = [ordered]@{ window = '1920x1080 frameless'; sample_seconds = [math]::Round(($t1 - $t0).TotalSeconds, 1); idle_cpu_percent_of_one_core = $cpuPct; idle_cpu_readings_start = $cpuA; idle_cpu_readings_end = $cpuB; idle_cpu_deltas_s = $cpuDeltas
  private_working_set_mb_samples = $pws; private_working_set_mb_max = $pwsMax; private_working_set_mb_avg = $pwsAvg
  working_set64_mb_at_end = $ws64; private_bytes_mb_at_end = $pm64
  cold_first_paint_ms_outside = $coldFirstPaintMs; startup_cold_start = $startup; exit_stats = (Get-KvFile "$tickIdle.exit"); tick_stats = (Get-TickStats $tickIdle) }

# ---- 3. W6: throttled run in a Job Object (1 core, 10% of one core, 512 MB) ----------------------------------------
if (-not $SkipThrottle) {
  $ncpu = [Environment]::ProcessorCount
  # CPU-rate hard cap is a share of TOTAL system CPU in 1/100 %: 10% of ONE core = 1000 / ncpu.
  $rate = [uint32][math]::Max(1, [math]::Round(1000 / $ncpu))

  # Calibration: prove the cap really bites with a busy loop in an identically configured job.
  $psExe = (Get-Command powershell.exe).Source
  $busy = '$s=[Diagnostics.Stopwatch]::StartNew(); while($s.Elapsed.TotalSeconds -lt 12){}'
  $pid0 = [JobRun]::StartInJob($psExe, "-NoProfile -Command `"$busy`"", 1, $rate, 512MB, $env:TEMP)
  $bp = [Diagnostics.Process]::GetProcessById($pid0)
  Start-Sleep -Seconds 2; $b0 = $bp.TotalProcessorTime; $bt0 = Get-Date
  Start-Sleep -Seconds 8; $bp.Refresh(); $b1 = $bp.TotalProcessorTime; $bt1 = Get-Date
  $busyPct = [math]::Round((($b1 - $b0).TotalSeconds / ($bt1 - $bt0).TotalSeconds) * 100, 2)
  [JobRun]::Kill(); [JobRun]::Close()
  Check 'throttle_calibration_busyloop_cpu_percent_of_one_core' ($busyPct -le 20) $busyPct '<= 20 (cap is 10)'

  # 3a. the app alone under the cap
  $tickThr = Join-Path $OutDir 'tick-throttled.csv'
  $args2 = "--size 1920x1080 --tick-log `"$tickThr`" --exit-after $ThrottleSeconds"
  $thrClock = [Diagnostics.Stopwatch]::StartNew()
  $pidT = [JobRun]::StartInJob($exe, $args2, 1, $rate, 512MB, $appDir)
  $tp = [Diagnostics.Process]::GetProcessById($pidT)
  $tc0 = $tp.TotalProcessorTime; $tt0 = Get-Date
  $thrFirstPaintMs = Wait-FirstPaint "$tickThr.startup" $thrClock 60000
  $deadline = (Get-Date).AddSeconds($ThrottleSeconds + 60)
  while ((Get-Date) -lt $deadline) { if ([JobRun]::Wait(5000)) { break } }
  $exited = [JobRun]::Wait(0)
  $tcode = if ($exited) { [JobRun]::ExitCode() } else { 'still running' }
  if (-not $exited) { [JobRun]::Kill() }
  $tt1 = Get-Date
  try { $tpct = [math]::Round((($tp.TotalProcessorTime - $tc0).TotalSeconds / ($tt1 - $tt0).TotalSeconds) * 100, 3) } catch { $tpct = $null }
  [JobRun]::Close()
  $st = Get-TickStats $tickThr 5
  $thrStartup = Get-KvFile "$tickThr.startup"
  Check 'throttled_clean_exit_after_run' ($exited -and $tcode -eq 0) $tcode 0
  Check 'throttled_ticks_logged' ($st -ne $null -and $st.ticks -ge ($ThrottleSeconds * 0.97)) $(if ($st) { $st.ticks } else { 0 }) ([math]::Floor($ThrottleSeconds * 0.97))
  Check 'throttled_tick_max_late_ms' ($st -ne $null -and $st.max_late_ms -ne $null -and $st.max_late_ms -lt $T.tick_late_ms_max) $(if ($st) { $st.max_late_ms } else { $null }) $T.tick_late_ms_max
  # Decision 6: first paint within 5 s under the cap (process creation to first paint, measured outside the app).
  Check 'throttled_first_paint_ms' ($thrFirstPaintMs -ne $null -and $thrFirstPaintMs -le $T.first_paint_throttled_ms_max) $thrFirstPaintMs $T.first_paint_throttled_ms_max
  $R.w6 = [ordered]@{ job = [ordered]@{ affinity_mask = 1; cpu_hard_cap_rate_1_100_pct_of_total = $rate; logical_processors = $ncpu; process_memory_limit_mb = 512 }
    calibration_busyloop_cpu_percent_of_one_core = $busyPct; seconds = $ThrottleSeconds; app_cpu_percent_of_one_core = $tpct
    first_paint_ms_outside = $thrFirstPaintMs; startup_throttled = $thrStartup; exit_stats = (Get-KvFile "$tickThr.exit"); tick_stats = $st }

  # 3b. decision 5, contention: a CPU hog shares the capped job with the app for $HogSeconds, then stops; the app runs $RecoverSeconds more.
  # Gates: no crash (clean exit), minute rollover <= 2 s late while the hog runs, lateness back under 250 ms after the hog is gone.
  if ($HogSeconds -gt 0) {
    $tickHog = Join-Path $OutDir 'tick-throttled-hog.csv'
    $appFor = $HogSeconds + $RecoverSeconds
    $args3 = "--size 1920x1080 --tick-log `"$tickHog`" --exit-after $appFor"
    $null = [JobRun]::StartInJob($exe, $args3, 1, $rate, 512MB, $appDir)
    $hogStartMs = Get-NowMs
    $hogCmd = "-NoProfile -Command `"`$s=[Diagnostics.Stopwatch]::StartNew(); while(`$s.Elapsed.TotalSeconds -lt $HogSeconds){}`""
    $hogPid = [JobRun]::AddProcess($psExe, $hogCmd, $env:TEMP)   # the hog competes with the app for the same capped budget
    $null = [JobRun]::Wait(($appFor + 60) * 1000)
    $hcode = if ([JobRun]::Wait(0)) { [JobRun]::ExitCode() } else { 'timeout' }
    if (-not [JobRun]::Wait(0)) { [JobRun]::Kill() }
    try { Stop-Process -Id $hogPid -Force -ErrorAction SilentlyContinue } catch {}
    [JobRun]::Close()
    # Conservative end of the hog: its own stopwatch runs HogSeconds after PowerShell has started (allow 5 s start-up slack under the cap).
    $hogEndMs = $hogStartMs + ($HogSeconds + 5) * 1000
    $rows = @(); if (Test-Path $tickHog) { $rows = @(Import-Csv $tickHog) }
    $during = @($rows | Where-Object { [long]$_.expected_ms -lt $hogEndMs })
    $rollover = @($during | Where-Object { ([long]$_.expected_ms / 1000) % 60 -eq 0 })
    $after = @($rows | Where-Object { [long]$_.expected_ms -ge ($hogEndMs + $T.contention_recovery_grace_s * 1000) })
    $duringLate = @($during | ForEach-Object { [double]$_.late_ms })
    $rolloverMax = if ($rollover.Count) { ($rollover | ForEach-Object { [double]$_.late_ms } | Measure-Object -Maximum).Maximum } else { $null }
    $afterMax = if ($after.Count) { ($after | ForEach-Object { [double]$_.late_ms } | Measure-Object -Maximum).Maximum } else { $null }
    $over250 = @($duringLate | Where-Object { $_ -gt $T.tick_late_ms_max }).Count
    Check 'contention_no_crash' ($hcode -eq 0 -and $rows.Count -gt 0) "exit=$hcode ticks=$($rows.Count)" 'exit 0 and ticks logged'
    Check 'contention_minute_rollover_late_ms' ($rolloverMax -ne $null -and $rolloverMax -le $T.contention_rollover_late_ms_max) "$rolloverMax (rollovers seen: $($rollover.Count))" $T.contention_rollover_late_ms_max
    Check 'contention_recovery_tick_max_late_ms' ($afterMax -ne $null -and $after.Count -ge 10 -and $afterMax -lt $T.tick_late_ms_max) "$afterMax (ticks after hog+grace: $($after.Count))" $T.tick_late_ms_max
    $R.w6.contention = [ordered]@{ hog_seconds = $HogSeconds; recover_seconds = $RecoverSeconds; exit_code = $hcode
      ticks_total = $rows.Count; ticks_during_hog = $during.Count; ticks_during_hog_over_250ms = $over250
      during_hog_max_late_ms = $(if ($duringLate.Count) { ($duringLate | Measure-Object -Maximum).Maximum } else { $null })
      during_hog_mean_late_ms = $(if ($duringLate.Count) { [math]::Round(($duringLate | Measure-Object -Average).Average, 1) } else { $null })
      minute_rollover_ticks = $rollover.Count; minute_rollover_max_late_ms = $rolloverMax
      ticks_after_recovery_grace = $after.Count; after_recovery_max_late_ms = $afterMax; exit_stats = (Get-KvFile "$tickHog.exit") }
  }
}

# ---- result ------------------------------------------------------------------------------------------------------
$failed = @($checks.Keys | Where-Object { -not $checks[$_].pass })
$R.thresholds = $T
$R.checks = $checks
$R.pass = ($failed.Count -eq 0)
$R.failed = $failed
[IO.File]::WriteAllText((Join-Path $OutDir 'footprint.json'), ($R | ConvertTo-Json -Depth 8), (New-Object System.Text.UTF8Encoding($false)))
Write-Host ("RESULT: {0}  ({1} checks, failed: {2})" -f $(if ($R.pass) { 'PASS' } else { 'FAIL' }), $checks.Count, ($failed -join ', '))
if (-not $R.pass) { exit 1 }
exit 0
