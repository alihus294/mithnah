<#
 Phase 0b footprint + throttle measurements (checks W5, W6). Windows PowerShell 5.1 compatible.
 Usage: powershell -File measure.ps1 -Installer MithnahSpike-setup.exe -OutDir out-footprint
 Writes footprint.json (+ screenshots, tick logs) into OutDir and exits 1 if any threshold fails.
#>
param(
  [Parameter(Mandatory=$true)][string]$Installer,
  [string]$OutDir = 'out-footprint',
  [string]$InstallDir = (Join-Path $env:LOCALAPPDATA 'Programs\MithnahSpike'),
  [int]$IdleSeconds = 60,
  [int]$ThrottleSeconds = 600,
  [int]$HogSeconds = 60,
  [int]$WsPort = 18765,
  [switch]$SkipThrottle
)
$ErrorActionPreference = 'Stop'
$null = New-Item -ItemType Directory -Force -Path $OutDir
$OutDir = (Resolve-Path $OutDir).Path
$Installer = (Resolve-Path $Installer).Path

$T = [ordered]@{
  installer_mb_max = 20; installed_mb_max = 45; private_ws_mb_max = 80;
  idle_cpu_pct_max = 2.0; silent_install_s_max = 30; tick_late_ms_max = 250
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

function Test-WsEchoOnce([int]$Port) {
  $ws = New-Object System.Net.WebSockets.ClientWebSocket
  $none = [Threading.CancellationToken]::None
  $sw = [Diagnostics.Stopwatch]::StartNew()
  try {
    $ws.ConnectAsync([Uri]"ws://127.0.0.1:$Port/", $none).Wait(5000) | Out-Null
    $msg = 'mithnah-ping-' + [guid]::NewGuid().ToString('N')
    $bytes = [Text.Encoding]::UTF8.GetBytes($msg)
    $ws.SendAsync((New-Object System.ArraySegment[byte] -ArgumentList (,$bytes)), [System.Net.WebSockets.WebSocketMessageType]::Text, $true, $none).Wait(5000) | Out-Null
    $buf = New-Object byte[] 1024
    $rt = $ws.ReceiveAsync((New-Object System.ArraySegment[byte] -ArgumentList (,$buf)), $none)
    if (-not $rt.Wait(5000)) { return @{ ok = $false; detail = 'receive timeout' } }
    $got = [Text.Encoding]::UTF8.GetString($buf, 0, $rt.Result.Count)
    try { $ws.CloseAsync([System.Net.WebSockets.WebSocketCloseStatus]::NormalClosure, 'bye', $none).Wait(2000) | Out-Null } catch {}
    return @{ ok = ($got -eq $msg); detail = "sent=$msg got=$got"; rtt_ms = $sw.Elapsed.TotalMilliseconds }
  } catch { return @{ ok = $false; detail = $_.Exception.Message } }
  finally { $ws.Dispose() }
}

# The server only answers once the app's first paint is done (cold start on a fresh runner takes seconds), so retry.
function Test-WsEcho([int]$Port, [int]$TimeoutS = 40) {
  $sw = [Diagnostics.Stopwatch]::StartNew(); $n = 0
  do {
    $n++
    $r = Test-WsEchoOnce $Port
    if ($r.ok) { break }
    Start-Sleep -Milliseconds 500
  } while ($sw.Elapsed.TotalSeconds -lt $TimeoutS)
  $r.attempts = $n; $r.seconds_until_ok = [math]::Round($sw.Elapsed.TotalSeconds, 2)
  return $r
}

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
  # hello-wall writes key=value lines next to the tick log: <log>.startup (first_paint_ms, shown_ms, paint_<section>_ms)
  # and <log>.exit (paints, paint_total_ms, ticks, max_late_ms).
  if (-not (Test-Path $Path)) { return $null }
  $o = [ordered]@{}
  foreach ($l in (Get-Content $Path)) { $mm = [regex]::Match($l, '^(\w+)=(\d+)$'); if ($mm.Success) { $o[$mm.Groups[1].Value] = [int]$mm.Groups[2].Value } }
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

# ---- 1. installer size, silent install timing, installed size --------------------------------------------------
$instMb = [math]::Round((Get-Item $Installer).Length / 1MB, 3)
Check 'installer_size_mb' ($instMb -le $T.installer_mb_max) $instMb $T.installer_mb_max
if (Test-Path $InstallDir) { Remove-Item -Recurse -Force $InstallDir }
$sw = [Diagnostics.Stopwatch]::StartNew()
$pi = Start-Process -FilePath $Installer -ArgumentList '/S' -PassThru -Wait
$sw.Stop()
$installS = [math]::Round($sw.Elapsed.TotalSeconds, 2)
$exe = Join-Path $InstallDir 'hello-wall.exe'
if (-not (Test-Path $exe)) { throw "installer exit code $($pi.ExitCode) but $exe does not exist" }
Check 'silent_install_exit_code' ($pi.ExitCode -eq 0) $pi.ExitCode 0
Check 'silent_install_s' ($installS -le $T.silent_install_s_max) $installS $T.silent_install_s_max
$files = Get-ChildItem -Recurse -File $InstallDir
$installedMb = [math]::Round((($files | Measure-Object Length -Sum).Sum) / 1MB, 3)
Check 'installed_size_mb' ($installedMb -le $T.installed_mb_max) $installedMb $T.installed_mb_max
$R.install = [ordered]@{ installer_bytes = (Get-Item $Installer).Length; installed_bytes = ($files | Measure-Object Length -Sum).Sum; file_count = $files.Count; silent_install_seconds = $installS; install_dir = $InstallDir }

# ---- 2. W5: start, screenshot, WebSocket round trip, memory + idle CPU, clean exit ---------------------------------
$shot = Join-Path $OutDir 'screenshot.png'
$tickIdle = Join-Path $OutDir 'tick-idle.csv'
$warm = 10
# Cold start on a fresh runner can take 30+ s to first paint, so the app lives long enough for: cold start + warm-up + the
# whole sampling window + slack. The sampling window only starts after first paint and is checked to be fully inside the app's life.
$runFor = 90 + $warm + $IdleSeconds + 40
$args1 = "--size 1920x1080 --ws-port $WsPort --screenshot `"$shot`" --tick-log `"$tickIdle`" --exit-after $runFor"
$p = Start-Process -FilePath $exe -ArgumentList $args1 -WorkingDirectory $InstallDir -PassThru
$null = $p.Handle
Start-Sleep -Seconds 1
Check 'app_started' (-not $p.HasExited) (-not $p.HasExited) $true
$ws = Test-WsEcho $WsPort
Check 'websocket_roundtrip' $ws.ok $ws.detail 'echo equals sent'
# wait for first paint (the app starts ticking right after it), then warm up
$fpDeadline = (Get-Date).AddSeconds(90)
while (-not (Test-Path "$tickIdle.startup") -and (Get-Date) -lt $fpDeadline -and -not $p.HasExited) { Start-Sleep -Milliseconds 500 }
Start-Sleep -Seconds $warm
if (Test-Path $shot) { Write-Host "app screenshot: $((Get-Item $shot).Length) bytes" }
$null = Save-Desktop (Join-Path $OutDir 'desktop.png')
$cpu0 = $p.TotalProcessorTime; $t0 = Get-Date
$pws = @(); $peakPrivate = 0.0
$end = $t0.AddSeconds($IdleSeconds)
while ((Get-Date) -lt $end) {
  $v = Get-PrivateWsMb $p.Id 'hello-wall'
  if ($v -ne $null) { $pws += $v }
  Start-Sleep -Seconds 5
  $p.Refresh()
}
$cpu1 = $p.TotalProcessorTime; $t1 = Get-Date
$p.Refresh()
$cpuPct = [math]::Round((($cpu1 - $cpu0).TotalSeconds / ($t1 - $t0).TotalSeconds) * 100, 3)
$pwsMax = if ($pws.Count) { ($pws | Measure-Object -Maximum).Maximum } else { $null }
$pwsAvg = if ($pws.Count) { [math]::Round(($pws | Measure-Object -Average).Average, 2) } else { $null }
$aliveAtEnd = -not $p.HasExited
Check 'idle_window_process_alive_throughout' ($aliveAtEnd -and $pws.Count -ge ($IdleSeconds / 5 - 1)) "alive=$aliveAtEnd samples=$($pws.Count)" 'alive, >= 11 samples'
$ws64 = [math]::Round($p.WorkingSet64 / 1MB, 2); $pm64 = [math]::Round($p.PrivateMemorySize64 / 1MB, 2)
Check 'private_working_set_mb_max' ($pwsMax -ne $null -and $pwsMax -le $T.private_ws_mb_max) $pwsMax $T.private_ws_mb_max
Check 'idle_cpu_percent_of_one_core' ($cpuPct -le $T.idle_cpu_pct_max) $cpuPct $T.idle_cpu_pct_max
Check 'screenshot_written' ((Test-Path $shot) -and (Get-Item $shot).Length -gt 10000) $(if (Test-Path $shot) { (Get-Item $shot).Length } else { 0 }) '>10000 bytes'
if (-not $p.WaitForExit(($runFor + 30) * 1000)) { $p.Kill(); Check 'clean_exit' $false 'timeout' 0 } else { Check 'clean_exit' ($p.ExitCode -eq 0) $p.ExitCode 0 }
$R.w5 = [ordered]@{ window = '1920x1080 frameless'; sample_seconds = [math]::Round(($t1 - $t0).TotalSeconds, 1); idle_cpu_percent_of_one_core = $cpuPct
  private_working_set_mb_samples = $pws; private_working_set_mb_max = $pwsMax; private_working_set_mb_avg = $pwsAvg
  working_set64_mb_at_end = $ws64; private_bytes_mb_at_end = $pm64; websocket = $ws; startup_cold_start = (Get-KvFile "$tickIdle.startup"); exit_stats = (Get-KvFile "$tickIdle.exit"); tick_stats = (Get-TickStats $tickIdle) }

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

  $tickThr = Join-Path $OutDir 'tick-throttled.csv'
  $args2 = "--size 1920x1080 --ws-port $($WsPort + 1) --tick-log `"$tickThr`" --exit-after $ThrottleSeconds"
  $pidT = [JobRun]::StartInJob($exe, $args2, 1, $rate, 512MB, $InstallDir)
  $tp = [Diagnostics.Process]::GetProcessById($pidT)
  $tc0 = $tp.TotalProcessorTime; $tt0 = Get-Date
  $alive = $true
  $deadline = (Get-Date).AddSeconds($ThrottleSeconds + 60)
  while ((Get-Date) -lt $deadline) { if ([JobRun]::Wait(5000)) { break } }
  $exited = [JobRun]::Wait(0)
  $tcode = if ($exited) { [JobRun]::ExitCode() } else { 'still running' }
  if (-not $exited) { [JobRun]::Kill() }
  $tt1 = Get-Date
  try { $tpct = [math]::Round((($tp.TotalProcessorTime - $tc0).TotalSeconds / ($tt1 - $tt0).TotalSeconds) * 100, 3) } catch { $tpct = $null }
  [JobRun]::Close()
  $st = Get-TickStats $tickThr 5
  Check 'throttled_clean_exit_after_run' ($exited -and $tcode -eq 0) $tcode 0
  Check 'throttled_ticks_logged' ($st -ne $null -and $st.ticks -ge ($ThrottleSeconds * 0.97)) $(if ($st) { $st.ticks } else { 0 }) ([math]::Floor($ThrottleSeconds * 0.97))
  Check 'throttled_tick_max_late_ms' ($st -ne $null -and $st.max_late_ms -ne $null -and $st.max_late_ms -lt $T.tick_late_ms_max) $(if ($st) { $st.max_late_ms } else { $null }) $T.tick_late_ms_max
  $R.w6 = [ordered]@{ job = [ordered]@{ affinity_mask = 1; cpu_hard_cap_rate_1_100_pct_of_total = $rate; logical_processors = $ncpu; process_memory_limit_mb = 512 }
    calibration_busyloop_cpu_percent_of_one_core = $busyPct; seconds = $ThrottleSeconds; app_cpu_percent_of_one_core = $tpct; startup_throttled = (Get-KvFile "$tickThr.startup"); exit_stats = (Get-KvFile "$tickThr.exit"); tick_stats = $st }

  # Strict extra (informational, not gating): the app shares the capped job with a CPU hog.
  if ($HogSeconds -gt 0) {
    $tickHog = Join-Path $OutDir 'tick-throttled-hog.csv'
    $args3 = "--size 1920x1080 --tick-log `"$tickHog`" --exit-after $HogSeconds"
    $null = [JobRun]::StartInJob($exe, $args3, 1, $rate, 512MB, $InstallDir)
    $hogCmd = "-NoProfile -Command `"`$s=[Diagnostics.Stopwatch]::StartNew(); while(`$s.Elapsed.TotalSeconds -lt $($HogSeconds + 5)){}`""
    $hogPid = [JobRun]::AddProcess($psExe, $hogCmd, $env:TEMP)   # the hog competes with the app for the same capped budget
    $null = [JobRun]::Wait(($HogSeconds + 30) * 1000)
    $hcode = if ([JobRun]::Wait(0)) { [JobRun]::ExitCode() } else { 'timeout' }
    if (-not [JobRun]::Wait(0)) { [JobRun]::Kill() }
    try { Stop-Process -Id $hogPid -Force -ErrorAction SilentlyContinue } catch {}
    [JobRun]::Close()
    $R.w6.strict_with_hog = [ordered]@{ seconds = $HogSeconds; exit_code = $hcode; tick_stats = (Get-TickStats $tickHog) }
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
