# Self-test of tools/ci/timedate_front.ps1 (the proof that Windows' date and time window opens IN FRONT of the full-screen wall, UX-D5). Runs anywhere PowerShell runs: the Windows
# layer is replaced by timedate_front-stub.ps1, a small desktop in memory that models the settings screen's keys and the windows' z-order. CI runs it under pwsh 7 (linux job)
# and under Windows PowerShell 5.1 (windows job, the shell the step runs in).
#   pwsh -NoProfile -File tools/ci/test/timedate_front.tests.ps1
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$tf = Join-Path $here '..\timedate_front.ps1'
$stub = Join-Path $here 'timedate_front-stub.ps1'
$tmp = Join-Path ([IO.Path]::GetTempPath()) ('timedate-test-' + [guid]::NewGuid().ToString('N'))
$app = Join-Path (Join-Path $tmp 'stage') 'app'
$null = New-Item -ItemType Directory -Force -Path $app
'x' | Out-File (Join-Path $app 'mithnah.exe')
$env:GITHUB_STEP_SUMMARY = ''
$fails = 0
function Assert([bool]$ok, [string]$what) { if ($ok) { Write-Host "  ok   $what" } else { Write-Host "  FAIL $what"; $script:fails++ } }

function Run-Scenario([string]$name, [string]$more = '') {
  $env:TIMEDATE_STUB_SCENARIO = $name
  $out = Join-Path $tmp (($name -replace '[^a-z0-9-]', '_') + '-' + [guid]::NewGuid().ToString('N').Substring(0, 6))
  $extra = @{}
  if ($more) { $extra['Routes'] = $more }
  $log = & $tf -AppDir $app -OutDir $out -StubScript $stub -SleepScale 0 -SettleMs 0 -OpenTimeoutMs 300 -WallTimeoutMs 300 @extra *>&1 | Out-String
  $code = $LASTEXITCODE
  $json = Get-Content (Join-Path $out 'timedate-front.json') -Raw | ConvertFrom-Json
  return [pscustomobject]@{ name = $name; out = $out; log = $log; code = $code; json = $json }
}
function Failed($r, [string]$route) {
  $x = @($r.json.routes | Where-Object { $_.route -eq $route })[0]
  if (-not $x) { return @('(route did not run)') }
  return @($x.checks | Where-Object { -not $_.ok } | ForEach-Object { $_.name })
}
function Same($a, $b) { return (((@($a) | Sort-Object) -join ',') -eq ((@($b) | Sort-Object) -join ',')) }

Write-Host "PowerShell $($PSVersionTable.PSVersion)"

Write-Host 'scenario pass: the dialog opens in front of the wall, in the foreground, inside the screen, and both windows are closed again'
$r = Run-Scenario ''
Assert ($r.code -eq 0) 'exit 0'
Assert ($r.json.result -eq 'PASS' -and $r.log -match 'TIMEDATE-FRONT: PASS') 'the verdict says PASS'
Assert (@($r.json.routes).Count -eq 2 -and @($r.json.routes | Where-Object { $_.pass }).Count -eq 2) 'both routes (app, direct) pass'
Assert (@($r.json.routes[0].checks | Where-Object { $_.name -eq 'dialog_is_foreground' -and $_.ok }).Count -eq 1) 'the foreground window is judged'
foreach ($n in 'dialog_opened', 'dialog_is_foreground', 'dialog_above_wall_in_z_order', 'dialog_rect_inside_screen', 'dialog_not_minimized', 'wall_full_screen', 'wall_still_running', 'wall_rect_unchanged', 'screenshot_written') {
  Assert (@($r.json.routes[0].checks | Where-Object { $_.name -eq $n }).Count -eq 1) "the app route judges $n"
}
Assert ($r.json.routes[0].route -eq 'app' -and $r.json.routes[0].trigger -match 'F3, PageDown x4, End, Up, Enter') 'the app route is the keys F3, PageDown x4, End, Up, Enter'
Assert ($r.json.routes[0].evidence.dialog.title -eq 'Date and Time' -and $r.json.routes[0].evidence.dialog.matched_by -match 'title and class #32770' -and -not $r.json.routes[0].retried) 'the dialog is found by its title and its class, without a retry'
Assert ((Test-Path (Join-Path $r.out 'app-3-front.png')) -and (Test-Path (Join-Path $r.out 'app-2-time-tab-before-enter.png')) -and (Test-Path (Join-Path $r.out '0-wall.png'))) 'the pictures are written (the wall, the time tab before Enter, the dialog in front)'
Assert (@($r.json.cleanup | Where-Object { -not $_.ok }).Count -eq 0) 'the wall is stopped and no window is left open'
Assert ($r.log -notmatch 'FAIL') 'no FAIL line in a passing run'

Write-Host 'the dialog opens BEHIND the wall (the failure this step exists for)'
$r = Run-Scenario 'app-behind'
Assert ($r.code -eq 1 -and $r.json.result -eq 'FAIL') 'exit 1'
Assert (Same (Failed $r 'app') @('dialog_is_foreground', 'dialog_above_wall_in_z_order')) ("the foreground and the z-order facts fail, nothing else (got: " + ((Failed $r 'app') -join ', ') + ')')
Assert ($r.log -match 'TIMEDATE-FRONT: FAIL') 'the verdict says FAIL'

Write-Host 'first in the z-order but another window is the foreground window'
$r = Run-Scenario 'app-nofront'
Assert ($r.code -eq 1 -and (Same (Failed $r 'app') @('dialog_is_foreground'))) 'exit 1, only the foreground fact fails'

Write-Host 'the dialog does not open from the app (the keys missed the button, or the app does not start it), the runner can show it'
$r = Run-Scenario 'app-noopen'
Assert ($r.code -eq 1 -and (Failed $r 'app') -contains 'dialog_opened') 'exit 1, dialog_opened fails'
Assert ($r.json.routes[0].retried) 'after one retry'
Assert ($r.json.routes[1].route -eq 'direct' -and $r.json.routes[1].pass) 'the direct control passes'
Assert ($r.json.reading -match 'CAN show the dialog in front' -and $r.log -match 'route direct PASS') 'the step says what the runner can show'

Write-Host 'the dialog opens from neither route: the runner cannot show it in front'
$r = Run-Scenario 'app-noopen,direct-noopen'
Assert ($r.code -eq 1 -and $r.json.reading -match 'could NOT show the dialog in front') 'exit 1, and the step says what it can and cannot prove'

Write-Host 'the key sequence matters: with the Time tab one tab earlier the same keys press another control'
$r = Run-Scenario 'tabshift'
Assert ($r.code -eq 1 -and (Failed $r 'app') -contains 'dialog_opened') 'exit 1: the sequence is checked against the screen it drives'

Write-Host 'the control route is not the gate'
$r = Run-Scenario 'direct-behind'
Assert ($r.code -eq 0 -and $r.json.result -eq 'PASS') 'the app route passes, the step passes'
Assert ($r.log -match 'route direct FAIL') 'the failed control is printed'

Write-Host 'the other facts, one at a time'
$r = Run-Scenario 'offscreen'
Assert ($r.code -eq 1 -and (Same (Failed $r 'app') @('dialog_rect_inside_screen'))) 'a rectangle beyond the screen fails'
$r = Run-Scenario 'minimized'
Assert ($r.code -eq 1 -and (Same (Failed $r 'app') @('dialog_not_minimized'))) 'a minimized dialog fails'
$r = Run-Scenario 'noshot'
Assert ($r.code -eq 1 -and (Same (Failed $r 'app') @('screenshot_written'))) 'no picture fails'
$r = Run-Scenario 'wallwindowed'
Assert ($r.code -eq 1 -and (Failed $r 'app') -contains 'wall_full_screen') 'a wall that is not full screen fails'
$r = Run-Scenario 'wallmoves'
Assert ($r.code -eq 1 -and (Failed $r 'app') -contains 'wall_rect_unchanged') 'a wall that changed its rectangle fails'
$r = Run-Scenario 'notitle'
Assert ($r.code -eq 1 -and (Failed $r 'app') -contains 'dialog_opened') 'a new rundll32 window without a title is NOT taken for the dialog (a failure)'
Assert ($r.log -match 'INCONCLUSIVE' -and $r.json.routes[0].evidence.stray.process -eq 'rundll32') 'and the step says it is inconclusive, and names the window'
Assert (@($r.json.cleanup | Where-Object { -not $_.ok }).Count -eq 0) 'and the stray window was closed again'
$r = Run-Scenario 'errorbox'
Assert ($r.code -eq 1 -and (Failed $r 'app') -contains 'dialog_opened' -and $r.log -match 'INCONCLUSIVE') 'an error box of rundll32 does not pass as the dialog'
$r = Run-Scenario 'oddclass'
Assert ($r.code -eq 1 -and (Failed $r 'app') -contains 'dialog_opened') 'the right title on a window that is not a dialog box does not pass'
$r = Run-Scenario 'arabic'
Assert ($r.code -eq 0 -and $r.json.routes[0].evidence.dialog.matched_by -match 'title') 'the Arabic title of Windows is found too'
$r = Run-Scenario 'foreignwindow'
Assert ($r.code -eq 0 -and @($r.json.cleanup | Where-Object { -not $_.ok }).Count -eq 0) 'a window of another program that came up in the meantime is not this step''s business'

Write-Host 'a lost key press: one retry, said in the log'
$r = Run-Scenario 'dropfirst'
Assert ($r.code -eq 0 -and $r.json.routes[0].retried -and $r.log -match 'ONE retry' -and $r.log -match 'after one retry of the keys') 'the first F3 is lost: the retry opens the dialog, the step passes and says so'
Assert ((Test-Path (Join-Path $r.out 'app-2-time-tab-before-enter-retry.png'))) 'and the retry has its own picture'
$r = Run-Scenario ''
Assert (-not $r.json.routes[0].retried) 'no retry when the first try worked'
$r = Run-Scenario 'tabshift'
Assert ($r.code -eq 1 -and $r.json.routes[0].retried) 'a wrong key sequence is retried once and still fails'

Write-Host 'cleanup'
$r = Run-Scenario 'leftopen'
Assert ($r.code -eq 1 -and (@($r.json.cleanup | Where-Object { $_.name -eq 'no_window_left_open' -and -not $_.ok }).Count -eq 1)) 'a window left open fails the step, though every route fact passed'
Assert ($r.log -match 'still open: ') 'and names it'
$r = Run-Scenario 'wallsurvives'
Assert ($r.code -eq 1 -and (@($r.json.cleanup | Where-Object { $_.name -eq 'wall_stopped' -and -not $_.ok }).Count -eq 1)) 'a wall that is still running fails the step'

Write-Host 'the wall never shows a window'
$r = Run-Scenario 'nowall'
Assert ($r.code -eq 1 -and $r.json.problem -match 'showed no window') 'exit 1 and the step says why'

Write-Host 'only the named routes run'
$r = Run-Scenario '' 'app'
Assert ($r.code -eq 0 -and @($r.json.routes).Count -eq 1) 'route app alone'

Write-Host 'the workflow'
$all = Get-Content (Join-Path $here '..\..\..\.github\workflows\ci.yml') -Raw
# the job that measures and uploads this evidence: other jobs have uploads of their own
$ci = [regex]::Match($all, '(?ms)^  windows-gates:.*?(?=^  \S|\z)').Value
# anchored on commands and artifact names, not on the titles of other lanes' steps
$gates = [regex]::Match($all, '(?ms)^  start-gates:.*?(?=^  \S|\z)').Value
$iStep = $ci.IndexOf('timedate_front.ps1 -AppDir stage\app')
$iSelf = $ci.IndexOf('test\timedate_front.tests.ps1')
$iUpload = $ci.IndexOf('name: ci-evidence')
Assert ($gates.Contains('coldstart.ps1 -Gate -OutDir out-ci\coldstart') -and -not $ci.Contains('coldstart.ps1 -AppDir') -and -not $ci.Contains('coldstart.ps1 -Gate')) 'the start gates are measured on another runner, so the step cannot disturb them'
Assert ($iStep -ge 0 -and $iStep -lt $iUpload) 'the step runs before the evidence upload'
Assert ($iSelf -ge 0 -and $iSelf -lt $iStep) 'the self-test runs under Windows PowerShell 5.1 before the step'
Assert ($ci -match 'name: timedate-front') 'the pictures and the verdict are uploaded as an artifact'
Assert ($ci -match '(?s)name: ci-evidence\s+path: \|\s+out-ci/\s+!out-ci/timedate-front/data/\*\*') 'the seeded data folder is kept out of the general evidence upload'

Write-Host 'every PowerShell script of tools/ci is pure ASCII (Windows PowerShell 5.1 reads a file without a BOM as cp1252: UTF-8 Arabic turns into quotes and breaks the parse)'
foreach ($f in @(Get-ChildItem -Path (Join-Path $here '..') -Recurse -Filter '*.ps1')) {
  $bad = @([IO.File]::ReadAllBytes($f.FullName) | Where-Object { $_ -gt 127 }).Count
  Assert ($bad -eq 0) ("$($f.Name) is ASCII" + $(if ($bad) { " ($bad bytes above 127)" } else { '' }))
}

Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
Remove-Item Env:TIMEDATE_STUB_SCENARIO -ErrorAction SilentlyContinue
if ($fails) { Write-Host "$fails assertion(s) FAILED"; exit 1 }
Write-Host 'timedate_front self-test: all assertions passed'
exit 0
