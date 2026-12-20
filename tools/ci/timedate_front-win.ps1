# Windows platform layer of timedate_front.ps1 (dot-sourced; replaced by a stub in the self-test, tools/ci/test/timedate_front-stub.ps1).
# Windows PowerShell 5.1 compatible. Interface (the stub implements the same functions):
#   Get-ScreenRect                      -> @{ left; top; right; bottom } of the virtual screen (all monitors)
#   Get-TopWindows                      -> every visible top-level window, TOP OF THE Z-ORDER FIRST, as @{ hwnd; pid; process; title; cls; minimized; owner; left; top; right; bottom }
#   Get-ForegroundHwnd                  -> the foreground window's handle (0 when none)
#   New-SeededDataDir [string]dir       -> a data folder that a finished first run would have (config.json, a time.json at the present) and no PIN
#   Start-Wall [string]exe [string]dir  -> @{ pid } : the app as the kiosk starts it: no --size, so full screen
#   Test-ProcessAlive [int]pid          -> $true while the process runs
#   Stop-Wall [int]pid                  -> $true when the process is gone afterwards
#   Show-Wall [long]hwnd                -> $true when the window is the foreground window afterwards (what a person's click does; the keys go to it)
#   Send-Key [int]vk                    -> one key press to the foreground window (keybd_event)
#   Open-TimedateDirect                 -> $true when control.exe was started: the same call the app's button makes (QProcess::startDetached control.exe timedate.cpl)
#   Close-Window [long]hwnd [int]pid    -> asks the window to close (WM_CLOSE) and, if it is still there after 5 s, ends its process when that is rundll32 or control
#   Save-Screen [string]path            -> $true when a PNG of the virtual screen was written
#   Copy-AppLogs [string]dir [string]to -> copies the app's *.log files (small) next to the evidence
Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
public static class FrontProbe {
  delegate bool EnumProc(IntPtr h, IntPtr l);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc p, IntPtr l);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] static extern bool IsIconic(IntPtr h);
  [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr h, int cmd);
  [DllImport("user32.dll")] static extern bool PostMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] static extern bool IsWindow(IntPtr h);
  [DllImport("user32.dll")] static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr h, uint cmd);
  [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s, int n);

  // One line per visible top-level window, in z-order (EnumWindows goes from the top): hwnd|pid|minimized|owner|l|t|r|b|class|title (the title last: it may hold a bar)
  public static string[] Top() {
    List<string> o = new List<string>();
    EnumWindows(delegate (IntPtr h, IntPtr l) {
      if (!IsWindowVisible(h)) return true;
      uint pid; GetWindowThreadProcessId(h, out pid);
      RECT r; GetWindowRect(h, out r);
      StringBuilder t = new StringBuilder(512); GetWindowText(h, t, 512);
      StringBuilder c = new StringBuilder(256); GetClassName(h, c, 256);
      IntPtr own = GetWindow(h, 4);
      o.Add(h.ToInt64() + "|" + pid + "|" + (IsIconic(h) ? 1 : 0) + "|" + own.ToInt64() + "|" + r.L + "|" + r.T + "|" + r.R + "|" + r.B + "|" + c + "|" + t);
      return true;
    }, IntPtr.Zero);
    return o.ToArray();
  }
  public static long Foreground() { return GetForegroundWindow().ToInt64(); }
  // What bring_to_front in tests/acceptance/lib/osx.py does: a tap of ALT lets SetForegroundWindow through.
  public static bool Front(long h) {
    IntPtr w = new IntPtr(h);
    ShowWindow(w, 5);
    keybd_event(0x12, 0, 0, UIntPtr.Zero); keybd_event(0x12, 0, 2, UIntPtr.Zero);
    SetForegroundWindow(w);
    System.Threading.Thread.Sleep(300);
    return GetForegroundWindow() == w;
  }
  public static void Key(int vk) {
    keybd_event((byte)vk, 0, 0, UIntPtr.Zero);
    System.Threading.Thread.Sleep(50);
    keybd_event((byte)vk, 0, 2, UIntPtr.Zero);
  }
  public static void Close(long h) { PostMessage(new IntPtr(h), 0x10, IntPtr.Zero, IntPtr.Zero); }
  public static bool Exists(long h) { return IsWindow(new IntPtr(h)); }
}
'@

function Get-ScreenRect {
  Add-Type -AssemblyName System.Windows.Forms
  $b = [System.Windows.Forms.SystemInformation]::VirtualScreen
  return @{ left = $b.Left; top = $b.Top; right = $b.Right; bottom = $b.Bottom }
}

function Get-TopWindows {
  $out = @()
  foreach ($l in [FrontProbe]::Top()) {
    $p = $l -split '\|', 10
    if ($p.Count -lt 10) { continue }
    $procName = ''
    try { $procName = (Get-Process -Id ([int]$p[1]) -ErrorAction Stop).ProcessName } catch { }
    $out += @{ hwnd = [long]$p[0]; pid = [int]$p[1]; process = $procName; minimized = ($p[2] -eq '1'); owner = [long]$p[3]
               left = [int]$p[4]; top = [int]$p[5]; right = [int]$p[6]; bottom = [int]$p[7]; cls = $p[8]; title = $p[9] }
  }
  return $out
}

function Get-ForegroundHwnd { return [FrontProbe]::Foreground() }

function New-SeededDataDir([string]$Dir) {
  # the acceptance runs' own seed (tests/acceptance/lib/seed.py): a finished first run, and a time.json at the present (a confirmed time, no question)
  $acc = Join-Path (Join-Path (Join-Path $PSScriptRoot '..\..') 'tests') 'acceptance'
  $acc = (Resolve-Path $acc).Path
  $null = New-Item -ItemType Directory -Force -Path $Dir
  $py = "import sys, time; sys.path.insert(0, r'$acc'); from lib import seed; d = r'$Dir'; seed.write(d); seed.write_time_store(d, int(time.time() * 1000) - 60000)"
  & python -c $py
  if ($LASTEXITCODE) { throw "the seed script failed (python exit code $LASTEXITCODE)" }
  $global:LASTEXITCODE = 0
  return $Dir
}

function Start-Wall([string]$Exe, [string]$DataDir) {
  # no --size: full screen, as the kiosk starts it (app/main.cpp: window.showWall(!cli.hasSize, ...))
  $p = Start-Process -FilePath $Exe -ArgumentList ('--data-dir "' + $DataDir + '"') -WorkingDirectory (Split-Path $Exe) -PassThru
  return @{ pid = $p.Id }
}

function Test-ProcessAlive([int]$ProcId) { return [bool](Get-Process -Id $ProcId -ErrorAction SilentlyContinue) }

function Stop-Wall([int]$ProcId) {
  try { Stop-Process -Id $ProcId -Force -ErrorAction Stop } catch { }
  $w = [Diagnostics.Stopwatch]::StartNew()
  while ($w.ElapsedMilliseconds -lt 10000) {
    if (-not (Get-Process -Id $ProcId -ErrorAction SilentlyContinue)) { return $true }
    Start-Sleep -Milliseconds 100
  }
  return $false
}

function Show-Wall([long]$Hwnd) { return [FrontProbe]::Front($Hwnd) }
function Send-Key([int]$Vk) { [FrontProbe]::Key($Vk) }

function Open-TimedateDirect {
  # control.exe by its full path in the system folder, as the app does (app/settings/feature.cpp controlExePath)
  $control = Join-Path ([Environment]::SystemDirectory) 'control.exe'
  try { $null = Start-Process -FilePath $control -ArgumentList 'timedate.cpl'; return $true } catch { Write-Host "control.exe timedate.cpl did not start: $($_.Exception.Message)"; return $false }
}

function Close-Window([long]$Hwnd, [int]$ProcId) {
  [FrontProbe]::Close($Hwnd)
  $w = [Diagnostics.Stopwatch]::StartNew()
  while ($w.ElapsedMilliseconds -lt 5000) {
    if (-not [FrontProbe]::Exists($Hwnd)) { return }
    Start-Sleep -Milliseconds 100
  }
  # only the two programs that host this dialog, only the process that owned the window we found
  $p = Get-Process -Id $ProcId -ErrorAction SilentlyContinue
  if ($p -and @('rundll32', 'control') -contains $p.ProcessName.ToLowerInvariant()) { Stop-Process -Id $ProcId -Force -ErrorAction SilentlyContinue }
}

function Save-Screen([string]$Path) {
  try {
    Add-Type -AssemblyName System.Windows.Forms, System.Drawing
    $b = [System.Windows.Forms.SystemInformation]::VirtualScreen
    $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($b.Left, $b.Top, 0, 0, $bmp.Size)
    $bmp.Save($Path, [System.Drawing.Imaging.ImageFormat]::Png); $g.Dispose(); $bmp.Dispose()
    return ((Test-Path $Path) -and (Get-Item $Path).Length -gt 2000)
  } catch { Write-Host "screen capture failed: $($_.Exception.Message)"; return $false }
}

function Copy-AppLogs([string]$Dir, [string]$To) {
  $null = New-Item -ItemType Directory -Force -Path $To
  Get-ChildItem -Path $Dir -Recurse -Filter '*.log' -ErrorAction SilentlyContinue | Where-Object { $_.Length -lt 2MB } | ForEach-Object { Copy-Item $_.FullName (Join-Path $To $_.Name) -ErrorAction SilentlyContinue }
}
