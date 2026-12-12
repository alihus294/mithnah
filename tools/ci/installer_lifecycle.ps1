<#
 Install / upgrade / uninstall of the real installer on the Windows runner (work order 6C; the Wine twin is tools/ci/wine_installer_test.sh, which
 cannot exercise the real firewall or UAC). Windows PowerShell 5.1 compatible. UNVERIFIED until the first Windows CI run.
   powershell -File tools\ci\installer_lifecycle.ps1 -Installer Mithnah-setup.exe -OutDir out-ci\installer [-RequireFirewall]
 Steps (every line prints PASS or FAIL; exit 1 when any FAIL):
   1  clean start (an earlier install, e.g. the footprint step's, is uninstalled first); %APPDATA%\Mithnah\config.json seeded with a sentinel
   2  install with /S /FIREWALL: files, Run value (quoted launcher path), uninstall key, Start Menu shortcut, install-info.ini;
      the firewall rule: exactly one rule named "Mithnah remote (local network)", inbound, allow, RemoteIP LocalSubnet, TCP, program app\mithnah.exe,
      all profiles. A hosted runner is an elevated admin without UAC, so "ok" is expected: with -RequireFirewall anything else FAILS, without it
      "declined/unconfirmed" is a warning (that is exactly the graceful-decline path: the install itself must still succeed).
   3  upgrade over the existing install: stale file in app\ and leftovers (app.old, app.new, app.failed, update\) removed; still exactly one rule,
      one Run value
   4  upgrade while launcher.exe and mithnah.exe RUN: both stopped, install completes
   5  uninstall /S /FIREWALL: files, Run value, shortcut, uninstall key, firewall rule gone; %APPDATA%\Mithnah survives byte for byte
   6  a custom folder with a space and a foreign file in it (/D=): only our files are removed on uninstall
#>
param(
  [Parameter(Mandatory = $true)][string]$Installer,
  [string]$OutDir = 'out-ci\installer',
  [switch]$RequireFirewall
)
$ErrorActionPreference = 'Stop'
$null = New-Item -ItemType Directory -Force -Path $OutDir
$Installer = (Resolve-Path $Installer).Path
$inst = Join-Path $env:LOCALAPPDATA 'Programs\Mithnah'
$data = Join-Path $env:APPDATA 'Mithnah'
$runKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$unKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Mithnah'
$rule = 'Mithnah remote (local network)'
$script:fails = 0
$results = New-Object System.Collections.ArrayList
function Check([string]$what, [bool]$ok) {
  if ($ok) { Write-Host "PASS  $what" } else { Write-Host "FAIL  $what"; $script:fails++ }
  [void]$results.Add([ordered]@{ check = $what; pass = $ok })
}

function Invoke-Setup([string]$Exe, [string]$ArgString) {
  # a single argument string is handed over verbatim (NSIS wants /D= last and unquoted)
  $p = Start-Process -FilePath $Exe -ArgumentList $ArgString -PassThru -Wait
  return $p.ExitCode
}
function Invoke-Uninstall([string]$Dir, [string]$Extra) {
  # _?= runs the uninstaller in place so -Wait really waits (a plain uninstall.exe re-launches a temp copy and returns at once)
  $u = Join-Path $Dir 'uninstall.exe'
  if (-not (Test-Path $u)) { return $null }
  return (Invoke-Setup $u ("/S $Extra _?=$Dir").Replace('  ', ' '))
}
function Get-InstallInfo([string]$Dir, [string]$Key) {
  $f = Join-Path $Dir 'install-info.ini'
  if (-not (Test-Path $f)) { return $null }
  foreach ($l in (Get-Content $f)) { if ($l -match ('^' + [regex]::Escape($Key) + '=(.*)$')) { return $Matches[1].Trim() } }
  return $null
}
function Get-FirewallRules {
  # netsh output is localized text; the rule name is ours, so counting its "Rule Name:" blocks needs no translation of anything but the label
  $o = (& "$env:SystemRoot\System32\netsh.exe" advfirewall firewall show rule name="$rule" verbose 2>&1 | Out-String)
  return $o
}
function Get-RuleCount([string]$Text) { return ([regex]::Matches($Text, [regex]::Escape($rule))).Count }
function Get-Sha([string]$Path) { return (Get-FileHash -Algorithm SHA256 $Path).Hash }
function Wait-Gone([string]$Path, [int]$Seconds) { for ($i = 0; $i -lt $Seconds * 2; $i++) { if (-not (Test-Path $Path)) { return $true }; Start-Sleep -Milliseconds 500 }; return (-not (Test-Path $Path)) }
function Plant-Leftovers {
  foreach ($d in 'app.old', 'app.new', 'app.failed', 'update\staging') { $null = New-Item -ItemType Directory -Force (Join-Path $inst $d); 'old' | Out-File (Join-Path $inst "$d\x") }
  'old' | Out-File (Join-Path $inst 'app\stale-qt-plugin.dll')
  "mithnah-journal 1`nphase swap`nversion 9.9.9`nprevious 0.0.1`nattempts 1`nreason -`n" | Out-File -Encoding ascii (Join-Path $inst 'update\journal.txt')
}
function Assert-Installed([string]$label) {
  Check "${label}: launcher.exe at the root" (Test-Path (Join-Path $inst 'launcher.exe'))
  Check "${label}: app\mithnah.exe" (Test-Path (Join-Path $inst 'app\mithnah.exe'))
  Check "${label}: app\platforms\qwindows.dll" (Test-Path (Join-Path $inst 'app\platforms\qwindows.dll'))
  Check "${label}: uninstall.exe" (Test-Path (Join-Path $inst 'uninstall.exe'))
  Check "${label}: stale file in app\ removed (no overlay)" (-not (Test-Path (Join-Path $inst 'app\stale-qt-plugin.dll')))
  Check "${label}: app.old, app.new, app.failed and update\ (stale journal) removed" (-not ((Test-Path (Join-Path $inst 'app.old')) -or (Test-Path (Join-Path $inst 'app.new')) -or (Test-Path (Join-Path $inst 'app.failed')) -or (Test-Path (Join-Path $inst 'update'))))
  $run = (Get-ItemProperty $runKey -ErrorAction SilentlyContinue).Mithnah
  Check "${label}: Run value is the quoted launcher path (got: $run)" ($run -eq ('"' + (Join-Path $inst 'launcher.exe') + '"'))
  $runNames = @((Get-Item $runKey).Property | Where-Object { $_ -ieq 'Mithnah' })
  Check "${label}: exactly one Run value named Mithnah" ($runNames.Count -eq 1)
  Check "${label}: uninstall key (InstallLocation, DisplayVersion)" ((Get-ItemProperty $unKey -ErrorAction SilentlyContinue).InstallLocation -eq $inst -and (Get-ItemProperty $unKey).DisplayVersion)
  Check "${label}: Start Menu shortcut" (Test-Path (Join-Path ([Environment]::GetFolderPath('Programs')) 'Mithnah.lnk'))
  Check "${label}: user data untouched" ((Test-Path "$data\config.json") -and ((Get-Sha "$data\config.json") -eq $script:dataSha))
}
function Assert-Rule([string]$label) {
  $fw = Get-InstallInfo $inst 'firewall'
  Write-Host "INFO  ${label}: install-info.ini firewall=$fw"
  if ($fw -eq 'ok') {
    $t = Get-FirewallRules
    Check "${label}: exactly one firewall rule named '$rule'" ((Get-RuleCount $t) -eq 1)
    Check "${label}: rule is inbound + allow + enabled" (($t -match '(?im)^\s*Enabled:\s+Yes') -and ($t -match '(?im)^\s*Direction:\s+In') -and ($t -match '(?im)^\s*Action:\s+Allow'))
    Check "${label}: rule remote address is LocalSubnet" ($t -match '(?im)^\s*RemoteIP:\s+LocalSubnet')
    Check "${label}: rule is for app\mithnah.exe" ($t.ToLowerInvariant().Contains((Join-Path $inst 'app\mithnah.exe').ToLowerInvariant()))
    Check "${label}: rule covers every profile" ($t -match '(?im)^\s*Profiles:\s+Domain,Private,Public')
  } elseif ($RequireFirewall) {
    Check "${label}: firewall rule added (got '$fw'; this runner is an elevated admin, so 'ok' is expected)" $false
  } else {
    Write-Host "::warning title=installer firewall step::outcome '$fw' on this runner (not ok): the rule could not be verified; the install itself succeeded"
  }
}

# ---- 1 -------------------------------------------------------------------------------------------------------------------------------
$rc = Invoke-Uninstall $inst '/FIREWALL'
if ($null -ne $rc) { Write-Host "INFO  removed an earlier install (rc=$rc)"; Start-Sleep 1 }
$null = New-Item -ItemType Directory -Force $data
('{"sentinel":"keep-me","n":' + (Get-Random) + '}') | Out-File -Encoding ascii "$data\config.json"
$script:dataSha = Get-Sha "$data\config.json"
Set-ItemProperty $runKey -Name 'com.squirrel.Mithnah.Mithnah' -Value 'C:\old\electron.exe'   # a value the old Electron/Squirrel app would have left

# ---- 2 -------------------------------------------------------------------------------------------------------------------------------
$sw = [Diagnostics.Stopwatch]::StartNew()
$rc = Invoke-Setup $Installer '/S /FIREWALL'
Check "install /S /FIREWALL: exit code 0 (rc=$rc, $([int]$sw.Elapsed.TotalSeconds) s)" ($rc -eq 0)
Assert-Installed 'install'
Check 'install: old Squirrel Run value removed' (-not ((Get-Item $runKey).Property -contains 'com.squirrel.Mithnah.Mithnah'))
Assert-Rule 'install'

# ---- 3 -------------------------------------------------------------------------------------------------------------------------------
Plant-Leftovers
$rc = Invoke-Setup $Installer '/S /FIREWALL'
Check "upgrade over the existing install: exit code 0 (rc=$rc)" ($rc -eq 0)
Assert-Installed 'upgrade'
Assert-Rule 'upgrade'
# 3b: a silent install WITHOUT /FIREWALL must not touch the firewall and must say so
Plant-Leftovers
$before = Get-RuleCount (Get-FirewallRules)
$rc = Invoke-Setup $Installer '/S'
Check "silent install without /FIREWALL: exit code 0 (rc=$rc)" ($rc -eq 0)
Check "silent install without /FIREWALL: install-info.ini firewall=skipped (got '$(Get-InstallInfo $inst 'firewall')')" ((Get-InstallInfo $inst 'firewall') -eq 'skipped')
Check 'silent install without /FIREWALL: the existing rule is left as it was' ((Get-RuleCount (Get-FirewallRules)) -eq $before)
Assert-Installed 'upgrade-no-firewall'

# ---- 4 -------------------------------------------------------------------------------------------------------------------------------
$lp = Start-Process -FilePath (Join-Path $inst 'launcher.exe') -ArgumentList '--size 800x600' -WorkingDirectory $inst -PassThru
$up = $false
for ($i = 0; $i -lt 60; $i++) { if (Get-Process -Name mithnah -ErrorAction SilentlyContinue) { $up = $true; break }; Start-Sleep -Milliseconds 500 }
Check 'launcher started the app (precondition of the running-upgrade test)' $up
Plant-Leftovers
$rc = Invoke-Setup $Installer '/S'
Check "upgrade while launcher and app run: exit code 0 (rc=$rc)" ($rc -eq 0)
Start-Sleep 1
$left = @(Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.Name -in 'launcher', 'mithnah' })
Check "upgrade while running: launcher and app were stopped (left: $($left.Count))" ($left.Count -eq 0)
Assert-Installed 'upgrade-while-running'
$left | ForEach-Object { try { $_.Kill() } catch {} }

# ---- 5 -------------------------------------------------------------------------------------------------------------------------------
$rc = Invoke-Uninstall $inst '/FIREWALL'
Check "uninstall /S /FIREWALL: exit code 0 (rc=$rc)" ($rc -eq 0)
Check 'uninstall: app\ and launcher.exe gone' ((Wait-Gone (Join-Path $inst 'app') 20) -and -not (Test-Path (Join-Path $inst 'launcher.exe')))
Check 'uninstall: Run value gone' (-not ((Get-Item $runKey).Property -contains 'Mithnah'))
Check 'uninstall: uninstall key gone' (-not (Test-Path $unKey))
Check 'uninstall: Start Menu shortcut gone' (-not (Test-Path (Join-Path ([Environment]::GetFolderPath('Programs')) 'Mithnah.lnk')))
Check "uninstall: firewall rule gone" ((Get-RuleCount (Get-FirewallRules)) -eq 0)
Check 'uninstall: %APPDATA%\Mithnah survives byte for byte' ((Test-Path "$data\config.json") -and ((Get-Sha "$data\config.json") -eq $script:dataSha))

# ---- 6 -------------------------------------------------------------------------------------------------------------------------------
$custom = Join-Path $env:RUNNER_TEMP 'Test Folder\Mithnah'
if (-not $env:RUNNER_TEMP) { $custom = Join-Path ([IO.Path]::GetTempPath()) 'Test Folder\Mithnah' }
$null = New-Item -ItemType Directory -Force $custom
'mine' | Out-File (Join-Path $custom 'not-ours.txt')
$rc = Invoke-Setup $Installer "/S /D=$custom"
Check "custom folder with a space: install exit code 0 (rc=$rc)" ($rc -eq 0)
Check 'custom folder: launcher.exe and app\mithnah.exe there' ((Test-Path (Join-Path $custom 'launcher.exe')) -and (Test-Path (Join-Path $custom 'app\mithnah.exe')))
$run = (Get-ItemProperty $runKey -ErrorAction SilentlyContinue).Mithnah
Check "custom folder: Run value points into it (got: $run)" ($run -eq ('"' + (Join-Path $custom 'launcher.exe') + '"'))
$rc = Invoke-Uninstall $custom ''
Check 'custom folder: our files removed' ((Wait-Gone (Join-Path $custom 'app') 20) -and -not (Test-Path (Join-Path $custom 'launcher.exe')) -and -not (Test-Path (Join-Path $custom 'uninstall.exe')))
Check 'custom folder: the foreign file is still there' (Test-Path (Join-Path $custom 'not-ours.txt'))
Check 'custom folder: user data still intact' ((Get-Sha "$data\config.json") -eq $script:dataSha)
Remove-Item -Recurse -Force (Split-Path $custom -Parent) -ErrorAction SilentlyContinue
Remove-Item -Force "$data\config.json" -ErrorAction SilentlyContinue

$results | ConvertTo-Json -Depth 3 | Out-File -Encoding utf8 (Join-Path $OutDir 'installer-lifecycle.json')
Write-Host ''
if ($script:fails) { Write-Host "RESULT: FAIL ($($script:fails) check(s) failed)"; exit 1 }
Write-Host 'RESULT: PASS (installer lifecycle on the runner)'
exit 0
