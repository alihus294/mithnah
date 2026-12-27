# Test double for tools/ci/timedate_front-win.ps1 (same function names). A small desktop in memory: a full-screen wall window, the keys of the app's settings screen
# (F3 opens it, PageDown moves to the next tab, End puts the focus on the last control, Up on the one above it, Enter on the time tab's last control but one starts Windows' dialog; the last one sets the time in the app) and a dialog that opens
# as the scenario says. The scenario comes from $env:TIMEDATE_STUB_SCENARIO: tokens separated by commas, tested with (Has 'name').
#   (none)            the app route opens the dialog in front, in the foreground, inside the screen; the direct route does the same
#   app-noopen / direct-noopen      that route opens nothing
#   app-behind / direct-behind      the dialog opens BEHIND the wall in the z-order (the foreground stays with the wall)
#   app-nofront / direct-nofront    the dialog is first in the z-order but the foreground window is another one
#   offscreen         the dialog's rectangle reaches beyond the screen
#   minimized         the dialog opens minimized
#   notitle           the dialog has no title: a new window of rundll32 that is not proved to be the dialog (INCONCLUSIVE, a failure; the window is closed again)
#   errorbox          a RunDLL-style error box (title "RunDLL", a dialog box of rundll32) opens instead of the dialog: INCONCLUSIVE
#   oddclass          the dialog has the right title but is not a dialog box (class Foo): not taken as the dialog
#   arabic            the dialog has Windows' Arabic title (the regex reads \u escapes)
#   dropfirst         the first F3 is lost (a busy runner): the one retry opens the dialog and the step says so
#   foreignwindow     another program (notepad) opens a window during the run: not this step's business, no failure
#   leftopen          Close-Window does not close it (the window stays on the desktop)
#   nowall            the wall never shows a window
#   wallwindowed      the wall's window is 1280x720 on a 1920x1080 desktop (not full screen)
#   wallsurvives      Stop-Wall reports that the process is still there
#   noshot            Save-Screen writes nothing
#   wallmoves         the wall's window changes its rectangle when the dialog opens
#   tabshift          the Time tab is the fourth section, not the fifth: the keys of the step then press another control and nothing opens (a change of the key sequence is caught)
$script:Tokens = @(([string]$env:TIMEDATE_STUB_SCENARIO) -split ',')
function Has([string]$t) { return ($script:Tokens -contains $t) }
$script:Screen = @{ left = 0; top = 0; right = 1024; bottom = 768 }
if (Has 'wallwindowed') { $script:Screen = @{ left = 0; top = 0; right = 1920; bottom = 1080 } }
$script:Wins = New-Object System.Collections.ArrayList     # top of the z-order first
$script:Fg = 0
$script:Route = ''
$script:SettingsOpen = $false
$script:Tab = 0
$script:FocusLast = $false
$script:FocusAbove = $false
$script:WallAlive = $false
$script:Keys = @()
$script:Closed = @()
$script:Calls = @()
$script:Next = 900
$script:F3Seen = 0
$script:BaselineWin = @{ hwnd = 50; pid = 40; process = 'explorer'; title = 'Program Manager'; cls = 'Progman'; minimized = $false; owner = 0; left = 0; top = 0; right = 1024; bottom = 768 }
$null = $script:Wins.Add($script:BaselineWin)

function Get-ScreenRect { return $script:Screen }
function Get-TopWindows { return @($script:Wins | ForEach-Object { $_.Clone() }) }
function Get-ForegroundHwnd { return $script:Fg }
function New-SeededDataDir([string]$Dir) { $null = New-Item -ItemType Directory -Force -Path $Dir; return $Dir }
function Test-ProcessAlive([int]$ProcId) { return ($ProcId -eq 500 -and $script:WallAlive) }

function Start-Wall([string]$Exe, [string]$DataDir) {
  $script:Calls += "Start-Wall $Exe"
  $script:WallAlive = $true
  if (-not (Has 'nowall')) {
    $r = if (Has 'wallwindowed') { @{ left = 100; top = 100; right = 1380; bottom = 820 } } else { @{ left = 0; top = 0; right = $script:Screen.right; bottom = $script:Screen.bottom } }
    $w = @{ hwnd = 100; pid = 500; process = 'mithnah'; title = [regex]::Unescape('\u0645\u062b\u0646\u0649'); cls = 'Qt5QWindowIcon'; minimized = $false; owner = 0 } + $r
    $script:Wins.Insert(0, $w)
    $script:Fg = 100
  }
  return @{ pid = 500 }
}
function Stop-Wall([int]$ProcId) {
  $script:Calls += "Stop-Wall $ProcId"
  if (Has 'wallsurvives') { return $false }
  $script:WallAlive = $false
  foreach ($w in @($script:Wins | Where-Object { $_.pid -eq $ProcId })) { $script:Wins.Remove($w) }
  return $true
}
function Show-Wall([long]$Hwnd) { $script:Calls += "Show-Wall $Hwnd"; $script:Fg = $Hwnd; return $true }

function Open-Dialog([string]$route) {
  if (Has "$route-noopen") { return }
  $rect = @{ left = 300; top = 150; right = 720; bottom = 620 }
  if (Has 'offscreen') { $rect = @{ left = 700; top = 400; right = 1180; bottom = 880 } }
  $title = 'Date and Time'
  if (Has 'notitle') { $title = '' }
  if (Has 'errorbox') { $title = 'RunDLL' }
  if (Has 'arabic') { $title = [regex]::Unescape('\u0627\u0644\u062a\u0627\u0631\u064a\u062e \u0648 \u0627\u0644\u0648\u0642\u062a') }
  $cls = $(if (Has 'oddclass') { 'Foo' } else { '#32770' })
  $d = @{ hwnd = $script:Next; pid = 700; process = 'rundll32'; title = $title; cls = $cls; minimized = (Has 'minimized'); owner = 0 } + $rect
  $script:Next++
  if (Has "$route-behind") {
    $idx = 0; for ($i = 0; $i -lt $script:Wins.Count; $i++) { if ($script:Wins[$i].hwnd -eq 100) { $idx = $i } }
    $script:Wins.Insert($idx + 1, $d)                    # behind the wall
  } else { $script:Wins.Insert(0, $d) }
  if (Has "$route-behind") { $script:Fg = 100 }
  elseif (Has "$route-nofront") { $script:Fg = 50 }
  else { $script:Fg = $d.hwnd }
  if ((Has 'foreignwindow') -and -not ($script:Wins | Where-Object { $_.hwnd -eq 60 })) { $null = $script:Wins.Add(@{ hwnd = 60; pid = 41; process = 'notepad'; title = 'Untitled'; cls = 'Notepad'; minimized = $false; owner = 0; left = 10; top = 10; right = 400; bottom = 300 }) }
  if (Has 'wallmoves') { foreach ($w in $script:Wins) { if ($w.hwnd -eq 100) { $w.left = 10 } } }
}

function Send-Key([int]$Vk) {
  $script:Keys += $Vk
  if ($script:Fg -ne 100) { return }                                    # the keys go to the foreground window: only the wall answers them
  switch ($Vk) {
    0x72 {
      $script:F3Seen++
      if (-not ((Has 'dropfirst') -and $script:F3Seen -eq 1)) { $script:SettingsOpen = $true; $script:Tab = 0; $script:FocusLast = $false; $script:FocusAbove = $false }
    }
    0x1B { $script:SettingsOpen = $false }
    0x22 { if ($script:SettingsOpen) { $script:Tab = [Math]::Min(7, $script:Tab + 1); $script:FocusLast = $false; $script:FocusAbove = $false } }
    0x23 { if ($script:SettingsOpen) { $script:FocusLast = $true; $script:FocusAbove = $false } }
    0x26 { if ($script:SettingsOpen -and $script:FocusLast) { $script:FocusLast = $false; $script:FocusAbove = $true } }
    0x0D { if ($script:SettingsOpen -and $script:Tab -eq $(if (Has 'tabshift') { 3 } else { 4 }) -and $script:FocusAbove) { Open-Dialog 'app' } }
  }
}
function Open-TimedateDirect { $script:Calls += 'Open-TimedateDirect'; Open-Dialog 'direct'; return $true }

function Close-Window([long]$Hwnd, [int]$ProcId) {
  $script:Closed += $Hwnd
  if (Has 'leftopen') { return }
  foreach ($w in @($script:Wins | Where-Object { $_.hwnd -eq $Hwnd })) { $script:Wins.Remove($w) }
  if ($script:Fg -eq $Hwnd) { $script:Fg = 100 }
  $script:SettingsOpen = $false
}
function Save-Screen([string]$Path) {
  if (Has 'noshot') { return $false }
  [IO.File]::WriteAllBytes($Path, (New-Object byte[] 3000))
  return $true
}
function Copy-AppLogs([string]$Dir, [string]$To) { }
