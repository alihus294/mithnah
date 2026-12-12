# Self-test of tools/ci/loadtrace-lib.ps1 (pure functions). Runs under pwsh anywhere:  pwsh -NoProfile -File tools/ci/test/loadtrace.tests.ps1
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\loadtrace-lib.ps1')
$fails = 0
function Assert([bool]$ok, [string]$what) { if ($ok) { Write-Host "  ok   $what" } else { Write-Host "  FAIL $what"; $script:fails++ } }

$root = 'C:\w\stage'
$sys = @('C:\Windows\System32', 'C:\Windows\SysWOW64')
$base = @('app/mithnah.exe', 'app/Qt5Core.dll', 'app/Qt5Gui.dll', 'app/Qt5Widgets.dll', 'app/platforms/qwindows.dll')
$loadedBase = @('C:\w\stage\app\mithnah.exe', 'C:\w\stage\app\Qt5Core.dll', 'C:\w\stage\app\Qt5Gui.dll', 'C:\w\stage\app\Qt5Widgets.dll',
  'C:\w\stage\app\platforms\qwindows.dll', 'C:\Windows\SysWOW64\kernel32.dll', 'C:\Windows\System32\user32.dll')
$shipped = @('app/Qt5Core.dll', 'app/Qt5Gui.dll', 'app/Qt5Widgets.dll', 'app/platforms/qwindows.dll')

Write-Host 'all shipped DLLs loaded, nothing foreign'
$r = Test-LoadTrace $loadedBase $shipped $root $sys @()
Assert $r.ok 'ok'

Write-Host 'case and slash differences do not matter'
$r = Test-LoadTrace ($loadedBase | ForEach-Object { $_.ToUpperInvariant() }) $shipped $root $sys @()
Assert $r.ok 'upper-cased paths still match'

Write-Host 'a shipped DLL that is never loaded fails'
$r = Test-LoadTrace $loadedBase ($shipped + 'app/styles/qwindowsvistastyle.dll') $root $sys @()
Assert (-not $r.ok) 'not ok'
Assert ($r.unloaded -contains 'app/styles/qwindowsvistastyle.dll') 'named in unloaded'

Write-Host 'the allowlist (with a reason) accepts it, and reports the reason'
$tmp = Join-Path ([IO.Path]::GetTempPath()) ('lt-' + [guid]::NewGuid().ToString('N') + '.txt')
"# comment`n`napp/styles/*.dll  # loaded lazily on first dialog`n" | Out-File -Encoding utf8 $tmp
$allow = Read-LoadAllowlist $tmp
$r = Test-LoadTrace $loadedBase ($shipped + 'app/styles/qwindowsvistastyle.dll') $root $sys $allow
Assert $r.ok 'ok with the allowlist rule'
Assert ($r.allowlisted_unloaded[0].reason -eq 'loaded lazily on first dialog') 'reason carried into the report'
"app/styles/*.dll`n" | Out-File -Encoding utf8 $tmp
$threw = $false; try { Read-LoadAllowlist $tmp | Out-Null } catch { $threw = $true }
Assert $threw 'a rule without a reason is refused'
Remove-Item $tmp -Force

Write-Host 'a module from outside the tree and the system folders fails'
$r = Test-LoadTrace ($loadedBase + 'C:\Qt\5.15.2\mingw81_32\bin\Qt5Network.dll') $shipped $root $sys @()
Assert (-not $r.ok) 'not ok'
Assert ($r.unexpected -contains 'C:\Qt\5.15.2\mingw81_32\bin\Qt5Network.dll') 'named in unexpected'

Write-Host 'a prefix lookalike of the stage folder is outside it'
$r = Test-LoadTrace ($loadedBase + 'C:\w\stage-other\app\x.dll') $shipped $root $sys @()
Assert ($r.unexpected -contains 'C:\w\stage-other\app\x.dll') 'stage-other is not stage'

Write-Host 'a trace without the toolkit is not trusted'
$r = Test-LoadTrace @('C:\Windows\System32\kernel32.dll') @() $root $sys @()
Assert (-not $r.ok -and ($r.problems -join ' ') -match 'not trustworthy') 'fails as not trustworthy'

if ($fails) { Write-Host "$fails assertion(s) FAILED"; exit 1 }
Write-Host 'loadtrace self-test: all assertions passed'
exit 0
