<#
 The proof of UX-D5 (rulings 379, 533, 801): the window of Windows' date and time, opened from the app's settings, is IN FRONT of the full-screen wall.
 The wall is a full-screen frameless window with no always-on-top flag; the dialog is another program's window. If the dialog opened behind the wall, a person
 at the mosque would press the button and see nothing happen. This step runs on the real Windows runner, in windows-gates (the start gates are measured in another job), and fails
 when the window does not open or is not in front.

 What it does, in order:
   1. A seeded data folder (a finished first run, a time at the present, no PIN) and the app started DIRECTLY: mithnah.exe --data-dir <dir>, no --size (full screen, as
      app/main.cpp makes it). It is NOT started through launcher.exe and its splash as the kiosk does: the launcher and the splash have their own steps, and the window
      this step judges is the app's own.
   2. Route "app" (the gate): the wall gets the foreground, then the keys an operator presses: F3 (settings), PageDown x4 (the Time tab), End (the last control of the
      tab: since 1.0.6 the button that sets the time in the app itself, row time.set), Up (the one above it: the button that opens Windows' date and time settings, row
      time.open, whose label is Arabic), Enter. The APP then starts control.exe timedate.cpl itself
      (app/settings/feature.cpp: QProcess::startDetached with the full path in the system folder), with the foreground right the app's own window holds. If no window
      came, ONE retry: Escape twice, then the same keys again; the retry is said in the log and in the JSON (retried).
   3. It waits for a new window that is that dialog (its title is Windows' own, in English or Arabic, AND its class is #32770; a new window of rundll32 or control with any other
      title, or none, is INCONCLUSIVE and fails: a RunDLL error box looks like that), lets it settle, and judges at the same moment: the foreground window and its process and title; the dialog's rectangle
      inside the screen and not minimized; the z-order (EnumWindows goes from the top: the dialog must come before the wall's window); the wall still there and still full
      screen; a picture of the screen (an artifact). Then it closes the dialog.
   4. Route "direct" (a control, never the gate): the same call from this step's process (control.exe timedate.cpl by its full path) with the wall in front. It says what
      the RUNNER can show when the app's button was not what opened the window: if "app" fails and "direct" passes, the keys missed the button or the app's call is wrong;
      if both fail, the runner cannot show the dialog in front at all, and the step says which facts it did prove.
   5. The wall is stopped, and what is still open that was not open before is named, among the windows of rundll32, control and the wall only (other programs' windows
      come and go on a runner): one left open fails the step, and is then closed so that the runner is left clean.

 NOT proved here, and never claimed: that a person's finger on the touch screen or a mouse click does the same as the keys (the button's own action is the same code, the
 tests/unit settings_ui suite counts its calls); anything on a Windows other than the runner's (Server 2022, 1024x768 desktop, UAC not asking); that the administrator
 prompt of a real PC (the dialog asks for it when the time is set, not when it opens) is answered; ruling 718's K1 (the first Enter in the app after Windows' date
 dialog has closed may be ignored) is NOT probed; the app started through the launcher and its splash. The two routes differ in bitness: the app is a 32-bit program, so
 its system folder is SysWOW64 on a 64-bit Windows, while the control route runs from this step's own (64-bit) PowerShell and uses System32; the dialog is the same one.
 The file is pure ASCII on purpose: Windows PowerShell 5.1 reads a script without a BOM as cp1252, where UTF-8 Arabic bytes turn into quotes and break the parse.

 Usage: powershell -File timedate_front.ps1 -AppDir stage\app -OutDir out-ci\timedate-front
 Writes timedate-front.json, timedate-front.txt, the pictures, the app's logs. Exit code 0 = PASS, 1 = FAIL (the lines say which fact).
 Windows PowerShell 5.1 compatible. Self-test: tools/ci/test/timedate_front.tests.ps1 (the Windows layer replaced by a stub).
#>
param(
  [string]$AppDir = 'stage\app',
  [string]$OutDir = 'out-ci\timedate-front',
  [string]$StubScript = '',
  [string]$Routes = 'app,direct',
  [int]$OpenTimeoutMs = 20000,
  [int]$SettleMs = 1500,
  [int]$WallTimeoutMs = 60000,
  [double]$SleepScale = 1.0       # the self-test runs the same sequence with the waits cut to a fraction
)
$ErrorActionPreference = 'Stop'
if ($StubScript) { . $StubScript } else { . (Join-Path $PSScriptRoot 'timedate_front-win.ps1') }

$null = New-Item -ItemType Directory -Force -Path $OutDir
$OutDir = (Resolve-Path $OutDir).Path
# Windows' own title, in English or in Arabic (the Arabic is written as \u escapes, which the regex engine reads: this file stays ASCII)
$TitleRe = '(?i)^\s*date\s*(and|&)\s*time|\u0627\u0644\u062a\u0627\u0631\u064a\u062e\s*\u0648\s*\u0627\u0644\u0648\u0642\u062a'
$DialogClass = '#32770'                                          # the class of a dialog box
$LeftoverProcs = @('rundll32', 'control')                        # the programs whose windows the cleanup looks at (besides the wall's)
$HostProcs = @('rundll32', 'control')                           # the programs that host timedate.cpl
$VK = @{ F3 = 0x72; PageDown = 0x22; End = 0x23; Up = 0x26; Enter = 0x0D; Escape = 0x1B }
$lines = New-Object System.Collections.ArrayList
function Nap([int]$ms) { Start-Sleep -Milliseconds ([int]($ms * $SleepScale)) }
function Say([string]$t) { Write-Host $t; $null = $script:lines.Add($t) }

# ---- the judgement: a pure function of what was seen (the self-test feeds it directly) ------------------------------------------------
# $f: @{ screen; wall = @{hwnd; pid; left..bottom}; wall_alive; wall_before = @{left..bottom}; dialog = $null or @{hwnd; pid; process; title; minimized; left..bottom; matched_by};
#        foreground = @{hwnd; pid; process; title}; order = hwnds top first; shot = bool; ...}
function Test-FrontFacts($f) {
  $checks = @()
  function C([string]$name, [bool]$ok, [string]$detail) { $script:__c += ,([ordered]@{ name = $name; ok = $ok; detail = $detail }) }
  $script:__c = @()
  $s = $f.screen; $w = $f.wall; $d = $f.dialog
  $covers = $w -and $w.left -le $s.left -and $w.top -le $s.top -and $w.right -ge $s.right -and $w.bottom -ge $s.bottom
  C 'wall_full_screen' ([bool]$covers) $(if ($w) { "wall window ($($w.left),$($w.top))-($($w.right),$($w.bottom)) on a screen ($($s.left),$($s.top))-($($s.right),$($s.bottom))" } else { 'no window of the wall was found' })
  $st = $f.stray
  C 'dialog_opened' ([bool]$d) $(if ($d) { "a new window ""$($d.title)"" of $($d.process) (pid $($d.pid), class $($d.cls)), found by $($d.matched_by)" } elseif ($st) { "INCONCLUSIVE: a new window of $($st.process) appeared (title ""$($st.title)"", class $($st.cls)) that is not titled as Windows' date and time dialog; nothing is proved (a RunDLL error box looks like this)" } else { 'no new window of the date and time dialog appeared' })
  if ($d) {
    $fg = $f.foreground
    $fgOk = [bool]($fg -and ($fg.hwnd -eq $d.hwnd -or $fg.pid -eq $d.pid))
    C 'dialog_is_foreground' $fgOk $(if ($fg) { "foreground: ""$($fg.title)"" of $($fg.process) (pid $($fg.pid)), hwnd $($fg.hwnd); the dialog is hwnd $($d.hwnd), pid $($d.pid)" } else { 'no foreground window' })
    $iDlg = [array]::IndexOf(@($f.order), $d.hwnd)
    $iWall = if ($w) { [array]::IndexOf(@($f.order), $w.hwnd) } else { -1 }
    C 'dialog_above_wall_in_z_order' ([bool]($iDlg -ge 0 -and $iWall -ge 0 -and $iDlg -lt $iWall)) "z-order position from the top: dialog $iDlg, wall $iWall (-1 = not in the list)"
    $inside = $d.left -ge $s.left -and $d.top -ge $s.top -and $d.right -le $s.right -and $d.bottom -le $s.bottom -and ($d.right - $d.left) -gt 100 -and ($d.bottom - $d.top) -gt 100
    C 'dialog_rect_inside_screen' ([bool]$inside) "dialog ($($d.left),$($d.top))-($($d.right),$($d.bottom)) on the screen ($($s.left),$($s.top))-($($s.right),$($s.bottom))"
    C 'dialog_not_minimized' (-not $d.minimized) $(if ($d.minimized) { 'the dialog is minimized' } else { 'the dialog is shown' })
  }
  C 'wall_still_running' ([bool]$f.wall_alive) $(if ($f.wall_alive) { 'the wall process is running' } else { 'the wall process is gone' })
  if ($w -and $f.wall_before) {
    $same = $w.left -eq $f.wall_before.left -and $w.top -eq $f.wall_before.top -and $w.right -eq $f.wall_before.right -and $w.bottom -eq $f.wall_before.bottom
    C 'wall_rect_unchanged' ([bool]$same) $(if ($same) { 'the wall window kept its rectangle' } else { 'the wall window changed its rectangle while the dialog opened' })
  }
  C 'screenshot_written' ([bool]$f.shot) $(if ($f.shot) { 'a picture of the screen was saved' } else { 'no picture of the screen could be saved' })
  return $script:__c
}

# ---- the evidence of one route ---------------------------------------------------------------------------------------------------------
function Test-NewWindow($x, $before, [int]$wallPid) { return -not ($before -contains $x.hwnd -or $x.pid -eq $wallPid) }

# The dialog: a new window titled as Windows titles it AND of the class of a dialog box. Nothing else counts, however it was started.
function Find-Dialog($before, [int]$wallPid) {
  foreach ($x in @(Get-TopWindows)) {
    if (-not (Test-NewWindow $x $before $wallPid)) { continue }
    if ($x.title -match $TitleRe -and $x.cls -eq $DialogClass) { $x.matched_by = "title and class $DialogClass"; return $x }
  }
  return $null
}

# A new window of the programs that host timedate.cpl (or titled as the dialog but not a dialog box) that Find-Dialog did not take: it proves nothing, and it is closed again.
function Find-Stray($before, [int]$wallPid) {
  foreach ($x in @(Get-TopWindows)) {
    if (-not (Test-NewWindow $x $before $wallPid)) { continue }
    if ($x.owner) { continue }
    if ($LeftoverProcs -contains ([string]$x.process).ToLowerInvariant() -or $x.title -match $TitleRe) { return $x }
  }
  return $null
}

function Wait-Dialog($before, [int]$wallPid, [int]$timeoutMs) {
  $sw = [Diagnostics.Stopwatch]::StartNew()
  while ($sw.ElapsedMilliseconds -lt $timeoutMs) {
    $d = Find-Dialog $before $wallPid
    if ($d) { return $d }
    Nap 250
  }
  return $null
}

function Get-WallWindow([int]$wallPid, $screen) {
  foreach ($x in @(Get-TopWindows)) {
    if ($x.pid -eq $wallPid -and ($x.right - $x.left) -gt 300) { return $x }
  }
  return $null
}

# an operator's keys. Settings opens on its first tab; PageDown moves to the next (mosque, screen, prayer, place, TIME); End puts the focus on the tab's last control, the
# button that sets the time in the app (time.set), and Up on the one above it, which opens Windows' dialog (SettingsModel::addTimeSpecials, a confirmed time: time.open, then
# time.set); Enter presses it.
function Send-AppKeys([string]$tag) {
  Send-Key $VK.F3; Nap 2500
  Save-Screen (Join-Path $OutDir "app-1-settings$tag.png") | Out-Null
  foreach ($i in 1..4) { Send-Key $VK.PageDown; Nap 600 }
  Send-Key $VK.End; Nap 800
  Send-Key $VK.Up; Nap 600
  Save-Screen (Join-Path $OutDir "app-2-time-tab-before-enter$tag.png") | Out-Null
  Send-Key $VK.Enter
}

function Invoke-Route([string]$name, $ctx) {
  Say "--- route $name"
  $wall = Get-WallWindow $ctx.wall_pid $ctx.screen
  if (-not $wall) { Say "route ${name}: no window of the wall"; return [ordered]@{ route = $name; pass = $false; checks = @(Test-FrontFacts @{ screen = $ctx.screen; wall = $null; wall_alive = $true; shot = $false }); evidence = @{} } }
  $wallBefore = @{ left = $wall.left; top = $wall.top; right = $wall.right; bottom = $wall.bottom }
  $shown = Show-Wall $wall.hwnd
  Say "the wall gets the foreground: $shown (foreground is now hwnd $(Get-ForegroundHwnd), the wall is hwnd $($wall.hwnd))"
  $before = @(Get-TopWindows | ForEach-Object { $_.hwnd })
  $trigger = ''
  if ($name -eq 'app') {
    Send-AppKeys ''
    $trigger = 'F3, PageDown x4, End, Up, Enter (the app starts control.exe timedate.cpl)'
  } else {
    $started = Open-TimedateDirect
    $trigger = "control.exe timedate.cpl from this step's process (started: $started)"
  }
  Say "trigger: $trigger"
  $dlg = Wait-Dialog $before $ctx.wall_pid $OpenTimeoutMs
  $retried = $false
  if (-not $dlg -and $name -eq 'app' -and -not (Find-Stray $before $ctx.wall_pid)) {
    # a key press can be lost on a busy runner: once more, from a known state (Escape closes the settings screen, and whatever is on top of it)
    $retried = $true
    Say 'no window came after the keys: ONE retry (Escape twice, then F3, PageDown x4, End, Up, Enter again)'
    Send-Key $VK.Escape; Nap 700
    Send-Key $VK.Escape; Nap 700
    $null = Show-Wall $wall.hwnd
    Send-AppKeys '-retry'
    $trigger += ' - and once more after Escape, the first try having opened nothing'
    $dlg = Wait-Dialog $before $ctx.wall_pid $OpenTimeoutMs
  }
  $stray = $null
  if (-not $dlg) { $stray = Find-Stray $before $ctx.wall_pid }
  if ($dlg) {
    Nap $SettleMs                                  # the foreground can settle late; the judgement is made after it
    $dlg = Find-Dialog $before $ctx.wall_pid                             # (it may have been re-created or moved)
  }
  $top = @(Get-TopWindows)
  $fgH = Get-ForegroundHwnd
  $fg = $top | Where-Object { $_.hwnd -eq $fgH } | Select-Object -First 1
  $shotPath = Join-Path $OutDir ("$name-3-front.png")
  $shot = Save-Screen $shotPath
  $wallNow = Get-WallWindow $ctx.wall_pid $ctx.screen
  $facts = @{ screen = $ctx.screen; wall = $wallNow; wall_before = $wallBefore; wall_alive = (Test-ProcessAlive $ctx.wall_pid)
              dialog = $dlg; stray = $stray; foreground = $(if ($fg) { @{ hwnd = $fg.hwnd; pid = $fg.pid; process = $fg.process; title = $fg.title } } else { $null })
              order = @($top | ForEach-Object { $_.hwnd }); shot = $shot }
  $checks = @(Test-FrontFacts $facts)
  foreach ($c in $checks) { Say ('  {0,-5} {1}: {2}' -f $(if ($c.ok) { 'PASS' } else { 'FAIL' }), $c.name, $c.detail) }
  $listText = (@($top | Select-Object -First 6 | ForEach-Object { '[' + $_.process + ' ' + $_.pid + ' ' + $_.cls + ' "' + $_.title + '"]' }) -join ' ')
  Say "  window list, top first: $listText"
  # close it again, for the next route and for the runner
  if ($dlg) { Close-Window $dlg.hwnd $dlg.pid; Nap 500 }
  if ($stray) { Close-Window $stray.hwnd $stray.pid; Nap 500 }
  $pass = (@($checks | Where-Object { -not $_.ok }).Count -eq 0)
  return [ordered]@{ route = $name; trigger = $trigger; retried = $retried; pass = $pass; checks = $checks; evidence = [ordered]@{ stray = $stray; picture = $(if ($shot) { Split-Path $shotPath -Leaf } else { $null }); foreground = $facts.foreground; dialog = $dlg } }
}

# ---- the run ---------------------------------------------------------------------------------------------------------------------------
$exe = Join-Path $AppDir 'mithnah.exe'
$screen = Get-ScreenRect
$baseline = @(Get-TopWindows | ForEach-Object { $_.hwnd })
$data = Join-Path $OutDir 'data'
$ctx = @{ screen = $screen; wall_pid = 0 }
$results = @()
$problem = $null
$wallStopped = $true
$stopText = ''
try {
  if (-not (Test-Path $exe)) { throw "missing $exe (the staged app)" }
  New-SeededDataDir $data | Out-Null
  $wp = Start-Wall $exe $data
  $ctx.wall_pid = $wp.pid
  $wallStopped = $false
  Say "the wall started: pid $($wp.pid), no --size (full screen), data folder seeded; screen ($($screen.left),$($screen.top))-($($screen.right),$($screen.bottom))"
  $sw = [Diagnostics.Stopwatch]::StartNew()
  $w = $null
  while ($sw.ElapsedMilliseconds -lt $WallTimeoutMs) {
    if (-not (Test-ProcessAlive $wp.pid)) { throw "the wall exited before it showed a window" }
    $w = Get-WallWindow $wp.pid $screen
    if ($w) { break }
    Nap 250
  }
  if (-not $w) { throw "the wall showed no window within $WallTimeoutMs ms" }
  Nap 5000                                    # first paint, the router and the settings overlay are up
  Save-Screen (Join-Path $OutDir '0-wall.png') | Out-Null
  foreach ($r in @($Routes -split ',')) {
    if ($r) { $results += ,(Invoke-Route $r $ctx) }
  }
} catch {
  $problem = "the step could not run to its end: $($_.Exception.Message)"
  Say $problem
} finally {
  if ($ctx.wall_pid) {
    $stopped = Stop-Wall $ctx.wall_pid
    $wallStopped = $stopped
    Copy-AppLogs $data (Join-Path $OutDir 'app-logs')
  }
}
# nothing may stay open: a window that is on the desktop now and was not before this step started (the wall's own is gone with the process)
Nap 800
# only the windows of rundll32, control and the wall are looked at: other programs' windows come and go on a runner and are not this step's business
$left = @(Get-TopWindows | Where-Object { $baseline -notcontains $_.hwnd -and ($LeftoverProcs -contains ([string]$_.process).ToLowerInvariant() -or ($ctx.wall_pid -and $_.pid -eq $ctx.wall_pid)) })
$leftText = (@($left | ForEach-Object { '"' + $_.title + '" of ' + $_.process + ' (pid ' + $_.pid + ')' }) -join '; ')
$cleanup = @(
  [ordered]@{ name = 'wall_stopped'; ok = [bool]$wallStopped; detail = $(if ($wallStopped) { 'the wall process was ended' } else { 'the wall process is still running' }) },
  [ordered]@{ name = 'no_window_left_open'; ok = ($left.Count -eq 0); detail = $(if ($left.Count) { "still open: $leftText" } else { 'every window that was opened is closed' }) }
)
# a final cleanup, whatever the verdict: a dialog that is still open is closed (the runner's next step must not find it)
foreach ($x in $left) { if ($LeftoverProcs -contains ([string]$x.process).ToLowerInvariant()) { Close-Window $x.hwnd $x.pid } }
Say '--- cleanup'
foreach ($c in $cleanup) { Say ('  {0,-5} {1}: {2}' -f $(if ($c.ok) { 'PASS' } else { 'FAIL' }), $c.name, $c.detail) }

# ---- the verdict: the gate is the route "app" and the cleanup; "direct" is a control ---------------------------------------------------------
$app = @($results | Where-Object { $_.route -eq 'app' }) | Select-Object -First 1
$direct = @($results | Where-Object { $_.route -eq 'direct' }) | Select-Object -First 1
$cleanOk = (@($cleanup | Where-Object { -not $_.ok }).Count -eq 0)
$gate = [bool]($app -and $app.pass -and $cleanOk -and -not $problem)
$why = @()
if ($problem) { $why += $problem }
if (-not $app) { $why += 'the route "app" did not run' }
elseif (-not $app.pass) {
  $why += 'route app: ' + ((@($app.checks | Where-Object { -not $_.ok } | ForEach-Object { $_.name })) -join ', ')
  if ($app.evidence.stray) { $why += 'INCONCLUSIVE: a window of ' + $app.evidence.stray.process + ' titled "' + $app.evidence.stray.title + '" is not the date and time dialog' }
}
if (-not $cleanOk) { $why += 'cleanup: ' + ((@($cleanup | Where-Object { -not $_.ok } | ForEach-Object { $_.name })) -join ', ') }
$reading = ''
if ($app -and -not $app.pass -and $direct) {
  if ($direct.pass) { $reading = 'the runner CAN show the dialog in front (route direct passed), so the app''s button was not reached by the keys, or the app''s call does not bring it up: read app-2-time-tab-before-enter.png and the app log' }
  else { $reading = 'the runner could NOT show the dialog in front by either route: the proven facts are the ones marked PASS above; "in front" is not proved on this runner' }
}
$result = if ($gate) { 'PASS' } else { 'FAIL' }
Say ''
Say ("TIMEDATE-FRONT: $result - " + $(if ($gate) { 'the date and time window opened from the app''s button is the foreground window, above the full-screen wall, inside the screen' + $(if ($app.retried) { ' (after one retry of the keys)' } else { '' }) } else { ($why -join ' | ') }))
if ($direct) { Say ("TIMEDATE-FRONT (control, not the gate): route direct " + $(if ($direct.pass) { 'PASS' } else { 'FAIL' })) }
if ($reading) { Say "TIMEDATE-FRONT: $reading" }

$doc = [ordered]@{ result = $result; gate = 'route app and cleanup'; sha = $env:GITHUB_SHA; run = $env:GITHUB_RUN_ID; screen = $screen; routes = $results; cleanup = $cleanup; reading = $reading; problem = $problem }
$doc | ConvertTo-Json -Depth 8 | Out-File -Encoding utf8 (Join-Path $OutDir 'timedate-front.json')
($lines -join "`n") | Out-File -Encoding utf8 (Join-Path $OutDir 'timedate-front.txt')
if ($env:GITHUB_STEP_SUMMARY) {
  "### Date and time window in front of the wall (UX-D5)`n`n" + '```' + "`n" + ($lines -join "`n") + "`n" + '```' | Out-File -Append -Encoding utf8 $env:GITHUB_STEP_SUMMARY
}
if ($gate) { exit 0 } else { exit 1 }
