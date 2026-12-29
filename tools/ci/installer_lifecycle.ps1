<#
 Install / upgrade / uninstall of the real installer on the Windows runner (work order 6C; the Wine twin is tools/ci/wine_installer_test.sh, which
 cannot exercise the real firewall or UAC). Windows PowerShell 5.1 compatible. UNVERIFIED until the first Windows CI run.
   powershell -File tools\ci\installer_lifecycle.ps1 -Installer Mithnah-setup.exe -OutDir out-ci\installer [-RequireFirewall]
 Steps (every line prints PASS or FAIL; exit 1 when any FAIL):
   1  clean start (an earlier install, e.g. the footprint step's, is uninstalled first); %APPDATA%\Mithnah\config.json seeded with a sentinel
   2  install with /S /FIREWALL: files, Run value (quoted launcher path), uninstall key, Start Menu shortcut, install-info.ini;
      the firewall rule: exactly ONE rule named "Mithnah remote (local network)", for program app\mithnah.exe: inbound, allow, RemoteIP LocalSubnet, TCP,
      all profiles. A hosted runner is an elevated admin without UAC, so "ok" is expected: with -RequireFirewall anything else FAILS, without it
      "declined/unconfirmed" is a warning (that is exactly the graceful-decline path: the install itself must still succeed).
   3  upgrade over the existing install: stale file in app\ and leftovers (app.old, app.new, app.failed, update\) removed; still exactly one rule (no duplicate),
      one Run value
   3c a file held open in each of app.old, app.failed, app.new and update\ (journal, snapshot): exit code 4 after ~5 s, app\ untouched; after release the install succeeds
   4  upgrade while launcher.exe and mithnah.exe RUN: both stopped, install completes
   5  uninstall /S /FIREWALL: files, Run value, shortcut, uninstall key, the firewall rule gone; %APPDATA%\Mithnah survives byte for byte
   6  custom folders (/D=, a space in the path): a non-empty folder that is not ours (a foreign file; the user's own app\ and update\) is REFUSED with
      exit code 3 and nothing in it changes; an empty, a new and an earlier-install-of-ours folder are accepted (marker .mithnah-install written);
      an upgrade there keeps the user's files; uninstall removes only ours and the marker; an uninstall.exe copied into a foreign folder removes nothing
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
# UX-A1, ruling 863: the printable card and its Start-menu shortcut; the shortcut's (Arabic) name is read from the installer's own define, so this file stays ASCII
$cardName = [regex]::Match((Get-Content (Join-Path $PSScriptRoot '..\..\packaging\nsis\mithnah.nsi') -Raw -Encoding UTF8), '(?m)^!define TXT_CARD_SHORTCUT "([^"]+)"').Groups[1].Value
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
# One text block per rule: the part of netsh's listing after each "Rule Name:" line (the label is localized, the rule name is ours and is not).
function Get-RuleBlocks([string]$Text) {
  $parts = [regex]::Split($Text, '(?im)^.*' + [regex]::Escape($rule) + '.*$')
  return @($parts | Select-Object -Skip 1)
}
# Removes every rule of that name (the runner is an elevated admin; a rule that does not exist is not an error)
function Remove-FirewallRules { $null = (& "$env:SystemRoot\System32\netsh.exe" advfirewall firewall delete rule name="$rule" 2>&1 | Out-String) }
function Get-RuleCount([string]$Text) { return ([regex]::Matches($Text, [regex]::Escape($rule))).Count }
# Printed whenever the firewall outcome is not what an elevated runner must give: what the installer recorded, what netsh really holds, and the
# elevated command of the installer run by hand here (same text as AddFirewallRule in packaging/nsis/mithnah.nsi) with its exit code and output.
function Show-FirewallDiagnostics([string]$label) {
  Write-Host "----- firewall diagnostics ($label) -----"
  $ini = Join-Path $inst 'install-info.ini'
  if (Test-Path $ini) { Write-Host '[install-info.ini]'; Get-Content $ini | ForEach-Object { Write-Host "  $_" } } else { Write-Host '[install-info.ini] missing' }
  Write-Host "[netsh show rule name=""$rule"" verbose] BEFORE the manual run:"
  (Get-FirewallRules).Split("`n") | ForEach-Object { Write-Host "  $($_.TrimEnd())" }
  $sys = "$env:SystemRoot\System32"
  $param = 'advfirewall firewall add rule name="' + $rule + '" dir=in action=allow enable=yes profile=any protocol=TCP remoteip=LocalSubnet program="' + (Join-Path $inst 'app\mithnah.exe') + '" description="Mithnah phone remote on the local network only"'
  Write-Host "[elevated command, $($param.Length) chars; the installer passes exactly this to netsh.exe]"
  Write-Host "  netsh.exe $param"
  $p = Start-Process -FilePath "$sys\netsh.exe" -ArgumentList $param -Wait -PassThru -WindowStyle Hidden
  Write-Host "[manual run] exit code $($p.ExitCode)"
  Write-Host "[netsh show rule ...] AFTER the manual run:"
  (Get-FirewallRules).Split("`n") | ForEach-Object { Write-Host "  $($_.TrimEnd())" }
  # the installer's decision: an exit code only (findstr: 0 = a rule for app\mithnah.exe is listed)
  $confirm = '/c ""' + $sys + '\netsh.exe" advfirewall firewall show rule name="' + $rule + '" verbose | "' + $sys + '\findstr.exe" /i /e /l /c:"' + (Join-Path $inst 'app\mithnah.exe') + '""'
  $p = Start-Process -FilePath "$sys\cmd.exe" -ArgumentList $confirm -Wait -PassThru -WindowStyle Hidden -RedirectStandardOutput (Join-Path $OutDir 'fw-confirm.txt')
  Write-Host "[decision command, as the installer runs it] exit code $($p.ExitCode) (0 = the rule was found)"
  $count = '/c ""' + $sys + '\netsh.exe" advfirewall firewall show rule name="' + $rule + '" verbose | "' + $sys + '\find.exe" /c "' + $rule + '""'
  $of = Join-Path $OutDir 'fw-count.txt'
  $p = Start-Process -FilePath "$sys\cmd.exe" -ArgumentList $count -Wait -PassThru -WindowStyle Hidden -RedirectStandardOutput $of
  Write-Host "[count command] exit code $($p.ExitCode), output: '$((Get-Content $of -Raw) -replace "`r|`n", '<nl>')'"
  Write-Host "----- end of firewall diagnostics -----"
}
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
  Check "${label}: install marker .mithnah-install" (Test-Path (Join-Path $inst '.mithnah-install'))
  Check "${label}: content next to the exe (pack, data, time zones) and the licence notices are installed" ((@('app\content\content.pack', 'app\content\data\regions.json', 'app\content\data\cities.json', 'app\content\tz\manifest.json', 'app\content\tz\Asia\Baghdad', 'app\licenses\Qt-LGPL-3.0.txt', 'app\licenses\Source-offer.txt', 'app\licenses\NOTICES.txt') | Where-Object { -not ((Test-Path (Join-Path $inst $_)) -and ((Get-Item (Join-Path $inst $_)).Length -gt 0)) }).Count -eq 0)
  Check "${label}: stale file in app\ removed (no overlay)" (-not (Test-Path (Join-Path $inst 'app\stale-qt-plugin.dll')))
  Check "${label}: app.old, app.new, app.failed and update\ (stale journal) removed" (-not ((Test-Path (Join-Path $inst 'app.old')) -or (Test-Path (Join-Path $inst 'app.new')) -or (Test-Path (Join-Path $inst 'app.failed')) -or (Test-Path (Join-Path $inst 'update'))))
  $run = (Get-ItemProperty $runKey -ErrorAction SilentlyContinue).Mithnah
  Check "${label}: Run value is the quoted launcher path (got: $run)" ($run -eq ('"' + (Join-Path $inst 'launcher.exe') + '"'))
  $runNames = @((Get-Item $runKey).Property | Where-Object { $_ -ieq 'Mithnah' })
  Check "${label}: exactly one Run value named Mithnah" ($runNames.Count -eq 1)
  Check "${label}: uninstall key (InstallLocation, DisplayVersion)" ((Get-ItemProperty $unKey -ErrorAction SilentlyContinue).InstallLocation -eq $inst -and (Get-ItemProperty $unKey).DisplayVersion)
  Check "${label}: Start Menu shortcut" (Test-Path (Join-Path ([Environment]::GetFolderPath('Programs')) 'Mithnah.lnk'))
  Check "${label}: the card docs\card-ar.html (not empty) and its Start Menu shortcut (ruling 863)" ($cardName -and (Test-Path (Join-Path $inst 'docs\card-ar.html')) -and ((Get-Item (Join-Path $inst 'docs\card-ar.html')).Length -gt 0) -and (Test-Path (Join-Path ([Environment]::GetFolderPath('Programs')) "$cardName.lnk")))
  Check "${label}: user data untouched" ((Test-Path "$data\config.json") -and ((Get-Sha "$data\config.json") -eq $script:dataSha))
}
function Assert-Rule([string]$label) {
  $fw = Get-InstallInfo $inst 'firewall'
  Write-Host "INFO  ${label}: install-info.ini firewall=$fw (show exit $(Get-InstallInfo $inst 'firewall_show_exit'), rules counted $(Get-InstallInfo $inst 'firewall_rule_count'), elevated line $(Get-InstallInfo $inst 'firewall_cmd_len') chars)"
  if ($fw -ne 'ok' -and $RequireFirewall) { Show-FirewallDiagnostics $label }
  if ($fw -eq 'ok') {
    $t = Get-FirewallRules
    $blocks = @(Get-RuleBlocks $t)
    Check "${label}: exactly one firewall rule named '$rule' (for app\mithnah.exe; got $(Get-RuleCount $t))" ((Get-RuleCount $t) -eq 1 -and $blocks.Count -eq 1)
    if ((Get-RuleCount $t) -ne 1) { Show-FirewallDiagnostics $label }
    $wantPrograms = @((Join-Path $inst 'app\mithnah.exe'))
    foreach ($prog in $wantPrograms) {
      $b = @($blocks | Where-Object { $_ -match ('(?im)^\s*Program:\s+' + [regex]::Escape($prog) + '\s*$') })
      Check "${label}: a rule for $prog (exactly one)" ($b.Count -eq 1)
      if ($b.Count -eq 1) {
        $x = $b[0]
        $short = 'app\mithnah.exe'
        Check "${label}: rule for $short is inbound + allow + enabled + TCP" (($x -match '(?im)^\s*Enabled:\s+Yes') -and ($x -match '(?im)^\s*Direction:\s+In') -and ($x -match '(?im)^\s*Action:\s+Allow') -and ($x -match '(?im)^\s*Protocol:\s+TCP'))
        Check "${label}: rule for ${short}: remote address LocalSubnet" ($x -match '(?im)^\s*RemoteIP:\s+LocalSubnet')
        Check "${label}: rule for $short covers every profile" ($x -match '(?im)^\s*Profiles:\s+Domain,Private,Public')
      }
    }
    Check "${label}: no other program is named in a rule of that name" (@($blocks | ForEach-Object { if ($_ -match '(?im)^\s*Program:\s+(.+?)\s*$') { $Matches[1] } } | Where-Object { $wantPrograms -notcontains $_ }).Count -eq 0)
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
# 3b: a silent install WITHOUT /FIREWALL must not touch the firewall, and install-info.ini must say what is TRUE: the rules of the earlier run are still
# there, so "ok" (the installer looks at the rules; it never copies the old value of the ini), and a stale "ok" must not survive their removal.
Plant-Leftovers
$before = Get-RuleCount (Get-FirewallRules)
Check "silent install without /FIREWALL: the rule of the earlier run is there to be left alone (got $before; 0 would make the next check vacuous)" ($before -eq 1 -or -not $RequireFirewall)
$rc = Invoke-Setup $Installer '/S'
Check "silent install without /FIREWALL: exit code 0 (rc=$rc)" ($rc -eq 0)
$want = if ($before -eq 1) { 'ok' } else { 'skipped' }
Check "silent install without /FIREWALL, the rule exists: install-info.ini firewall=$want (the rule is confirmed by looking, got '$(Get-InstallInfo $inst 'firewall')', rules counted $(Get-InstallInfo $inst 'firewall_rule_count'))" ((Get-InstallInfo $inst 'firewall') -eq $want)
Check 'silent install without /FIREWALL: the existing rule is left as it was' ((Get-RuleCount (Get-FirewallRules)) -eq $before)
Assert-Installed 'upgrade-no-firewall'
# 3b1: the rules exist but are switched OFF (a user in Windows' firewall window): no phone gets in, so they count as missing. The netsh decision alone
# passes them (its exit code is printed); the installer also reads the rules' own strings in the registry, printed here as the machine holds them.
if ($before -eq 1) {
  $null = (& "$env:SystemRoot\System32\netsh.exe" advfirewall firewall set rule name="$rule" new enable=no 2>&1 | Out-String)
  Check '3b1: the rule disabled by hand' (@(Get-RuleBlocks (Get-FirewallRules) | Where-Object { $_ -match '(?im)^\s*Enabled:\s+No' }).Count -eq 1)
  $key = 'HKLM:\SYSTEM\CurrentControlSet\Services\SharedAccess\Parameters\FirewallPolicy\FirewallRules'
  (Get-ItemProperty $key).PSObject.Properties | Where-Object { [string]$_.Value -like "*|Name=$rule|*" } | ForEach-Object { Write-Host "INFO  3b1 registry: $($_.Value)" }
  $sys = "$env:SystemRoot\System32"
  $old = '/c ""' + $sys + '\netsh.exe" advfirewall firewall show rule name="' + $rule + '" verbose | "' + $sys + '\findstr.exe" /i /e /l /c:"' + (Join-Path $inst 'app\mithnah.exe') + '" >nul"'
  $p = Start-Process -FilePath "$sys\cmd.exe" -ArgumentList $old -Wait -PassThru -WindowStyle Hidden
  Write-Host "INFO  3b1: the netsh listing still names a disabled rule's program: findstr exit $($p.ExitCode) (0 = netsh alone would count it)"
  $rc = Invoke-Setup $Installer '/S'
  Check "3b1: silent install over disabled rules: exit code 0 (rc=$rc)" ($rc -eq 0)
  Check "3b1: disabled rules are not 'ok' (got '$(Get-InstallInfo $inst 'firewall')', show exit $(Get-InstallInfo $inst 'firewall_show_exit'))" ((Get-InstallInfo $inst 'firewall') -eq 'skipped')
  $rc = Invoke-Setup $Installer '/S /FIREWALL'
  Check "3b1: /S /FIREWALL adds an enabled rule: exit code 0 (rc=$rc)" ($rc -eq 0)
  # nothing is deleted: the switched-off rule stays beside the new one, and an enabled rule is enough
  Check "3b1: 'ok' again (got '$(Get-InstallInfo $inst 'firewall')')" ((Get-InstallInfo $inst 'firewall') -eq 'ok')
  Check '3b1: exactly one enabled rule' (@(Get-RuleBlocks (Get-FirewallRules) | Where-Object { $_ -match '(?im)^\s*Enabled:\s+Yes' }).Count -eq 1)
}
# 3b2: the rules are gone (a user or a firewall reset removed them) while install-info.ini still says ok: a plain /S must NOT keep that value
$null = Remove-FirewallRules
$left = Get-RuleCount (Get-FirewallRules)
Check "every rule of ours removed by hand (left: $left; otherwise the next check proves nothing)" ($left -eq 0)
Check "install-info.ini still holds the old value before the install (got '$(Get-InstallInfo $inst 'firewall')')" ((Get-InstallInfo $inst 'firewall') -eq $want)
Plant-Leftovers
$rc = Invoke-Setup $Installer '/S'
Check "silent install without /FIREWALL and without rules: exit code 0 (rc=$rc)" ($rc -eq 0)
Check "silent install without /FIREWALL and without rules: install-info.ini firewall=skipped (got '$(Get-InstallInfo $inst 'firewall')', rules counted $(Get-InstallInfo $inst 'firewall_rule_count'))" ((Get-InstallInfo $inst 'firewall') -eq 'skipped')
Check 'silent install without /FIREWALL and without rules: no rule was added' ((Get-RuleCount (Get-FirewallRules)) -eq 0)
Assert-Installed 'upgrade-no-firewall-no-rules'
# the next steps expect the rules of /S /FIREWALL to exist (the uninstall checks need them): put them back the supported way
$rc = Invoke-Setup $Installer '/S /FIREWALL'
Check "silent install with /FIREWALL again: exit code 0 (rc=$rc)" ($rc -eq 0)
Assert-Rule 'reinstall-with-firewall'

# ---- 3c ------------------------------------------------------------------------------------------------------------------------------
# Ruling 51: a leftover of an interrupted update that cannot be deleted (a file in it is held open) stops the install after 5 s of retries with exit code 4;
# nothing is installed over it and app\ is NOT touched (the old app must still be able to start). One case per folder, then the hold is released and the
# same installer succeeds.
$null = New-Item -ItemType Directory -Force (Join-Path $inst 'update\snapshot')
foreach ($c in @(
    @{ name = 'app.old'; file = 'app.old\x' }, @{ name = 'app.failed'; file = 'app.failed\x' }, @{ name = 'app.new'; file = 'app.new\x' },
    @{ name = 'update\ (journal)'; file = 'update\journal.txt' }, @{ name = 'update\ (snapshot)'; file = 'update\snapshot\x' })) {
  Plant-Leftovers
  $null = New-Item -ItemType Directory -Force (Join-Path $inst 'update\snapshot')
  'old' | Out-File (Join-Path $inst 'update\snapshot\x')
  $held = Join-Path $inst $c.file
  $fs = [IO.File]::Open($held, 'Open', 'ReadWrite', 'None')   # nobody else may open (or delete) it
  try {
    $sw = [Diagnostics.Stopwatch]::StartNew()
    $rc = Invoke-Setup $Installer '/S'
    $sec = $sw.Elapsed.TotalSeconds
  } finally { $fs.Dispose() }
  Check "$($c.name) held open: the installer stops with exit code 4 (rc=$rc)" ($rc -eq 4)
  Check "$($c.name) held open: it retried for about 5 s before giving up ($([math]::Round($sec, 1)) s, want 4.5 to 40)" ($sec -ge 4.5 -and $sec -le 40)
  Check "$($c.name) held open: app\ untouched (mithnah.exe and the stale file are still there), launcher.exe and uninstall.exe too" ((Test-Path (Join-Path $inst 'app\mithnah.exe')) -and (Test-Path (Join-Path $inst 'app\stale-qt-plugin.dll')) -and (Test-Path (Join-Path $inst 'launcher.exe')) -and (Test-Path (Join-Path $inst 'uninstall.exe')))
  Check "$($c.name) held open: the held file is still there (nothing was installed over it)" (Test-Path $held)
}
$rc = Invoke-Setup $Installer '/S'
Check "after the hold is released: the install succeeds (rc=$rc)" ($rc -eq 0)
Assert-Installed 'after-hold'

# ---- 4 -------------------------------------------------------------------------------------------------------------------------------
# The app runs in a throwaway data folder, NOT in %APPDATA%\Mithnah: since 7-INT commit 2 the real app finds the sentinel config.json (not a settings file)
# unreadable, replaces it with defaults and keeps the original as config.json.corrupt-1 (plus session.json and logs\), exactly as designed. That is the APP
# writing, not the installer, so the user-data promise (install, upgrade, uninstall leave %APPDATA%\Mithnah alone) is tested with the app away from it.
$appData = Join-Path $env:TEMP 'mithnah-lifecycle-appdata'
if ($appData -match '\s') { throw "the throwaway app data folder must not contain a space: $appData" }
Remove-Item -Recurse -Force $appData -ErrorAction SilentlyContinue
$lp = Start-Process -FilePath (Join-Path $inst 'launcher.exe') -ArgumentList "--size 800x600 --launcher-data-dir=$appData" -WorkingDirectory $inst -PassThru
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
Write-Host ('INFO  the app''s own throwaway data folder holds: ' + ((Get-ChildItem $appData -ErrorAction SilentlyContinue | ForEach-Object { $_.Name }) -join ', '))
Remove-Item -Recurse -Force $appData -ErrorAction SilentlyContinue

# ---- 5 -------------------------------------------------------------------------------------------------------------------------------
# 1.0.14: an install made before it has a second rule, for app.old\. An upgrade adds nothing, and the uninstaller removes this install's own rule only.
$oldRule = 'advfirewall firewall add rule name="' + $rule + '" dir=in action=allow enable=yes profile=any protocol=TCP remoteip=LocalSubnet program="' + (Join-Path $inst 'app.old\mithnah.exe') + '"'
$null = Start-Process -FilePath "$env:SystemRoot\System32\netsh.exe" -ArgumentList $oldRule -Wait -PassThru -WindowStyle Hidden
$rc = Invoke-Setup $Installer '/S /FIREWALL'
Check "upgrade over the two rules of an older install: ok and still two (rc=$rc, got $(Get-RuleCount (Get-FirewallRules)))" (($rc -eq 0 -and (Get-InstallInfo $inst 'firewall') -eq 'ok' -and (Get-RuleCount (Get-FirewallRules)) -eq 2) -or -not $RequireFirewall)
Check "before the uninstall: the firewall rule exists (got $(Get-RuleCount (Get-FirewallRules)); otherwise 'gone' proves nothing)" ((Get-RuleCount (Get-FirewallRules)) -eq 2 -or -not $RequireFirewall)
$rc = Invoke-Uninstall $inst '/FIREWALL'
Check "uninstall /S /FIREWALL: exit code 0 (rc=$rc)" ($rc -eq 0)
Check 'uninstall: app\ and launcher.exe gone' ((Wait-Gone (Join-Path $inst 'app') 20) -and -not (Test-Path (Join-Path $inst 'launcher.exe')))
Check 'uninstall: install marker gone' (-not (Test-Path (Join-Path $inst '.mithnah-install')))
Check 'uninstall: Run value gone' (-not ((Get-Item $runKey).Property -contains 'Mithnah'))
Check 'uninstall: uninstall key gone' (-not (Test-Path $unKey))
Check 'uninstall: Start Menu shortcut gone' (-not (Test-Path (Join-Path ([Environment]::GetFolderPath('Programs')) 'Mithnah.lnk')))
Check 'uninstall: the card, its docs\ folder and its Start Menu shortcut gone (ruling 863)' ($cardName -and -not ((Test-Path (Join-Path $inst 'docs')) -or (Test-Path (Join-Path ([Environment]::GetFolderPath('Programs')) "$cardName.lnk"))))
$left = Get-FirewallRules
Check "uninstall: this install's rule gone, only the planted app.old one is left" (((Get-RuleCount $left) -eq 1 -and $left.Contains('app.old\mithnah.exe')) -or -not $RequireFirewall)
Remove-FirewallRules
Check 'uninstall: %APPDATA%\Mithnah survives byte for byte' ((Test-Path "$data\config.json") -and ((Get-Sha "$data\config.json") -eq $script:dataSha))

# ---- 6 -------------------------------------------------------------------------------------------------------------------------------
# Custom folders (/D=, a space in the path). A non-empty folder that is not ours is refused with exit code 3 and nothing in it changes (the installer
# removes app\ and update\ of an install folder as a whole: in somebody else's folder that would be data loss); an empty, a new and an
# earlier-install-of-ours folder are accepted; the installer writes the marker .mithnah-install first.
$base = $env:RUNNER_TEMP
if (-not $base) { $base = [IO.Path]::GetTempPath() }
$custom = Join-Path $base 'Test Folder\Mithnah'
$foreign = Join-Path $base 'Somebody Else'
$runBefore = (Get-ItemProperty $runKey -ErrorAction SilentlyContinue).Mithnah
function Read-Text([string]$Path) { if (Test-Path $Path) { return ((Get-Content $Path -Raw) -replace "\s+$", '') } else { return $null } }
function Reset-Custom { Remove-Item -Recurse -Force (Split-Path $custom -Parent) -ErrorAction SilentlyContinue }

# 6a. a foreign file, no marker: refused, nothing changed
Reset-Custom; $null = New-Item -ItemType Directory -Force $custom
'mine' | Out-File -Encoding ascii (Join-Path $custom 'not-ours.txt')
$rc = Invoke-Setup $Installer "/S /D=$custom"
Check "custom folder with a foreign file: installer refuses (rc=$rc, want 3)" ($rc -eq 3)
Check 'custom folder refused: nothing installed (no launcher.exe, app\, uninstall.exe, marker, install-info.ini)' (-not ((Test-Path (Join-Path $custom 'launcher.exe')) -or (Test-Path (Join-Path $custom 'app')) -or (Test-Path (Join-Path $custom 'uninstall.exe')) -or (Test-Path (Join-Path $custom '.mithnah-install')) -or (Test-Path (Join-Path $custom 'install-info.ini'))))
Check 'custom folder refused: the foreign file is untouched' ((Read-Text (Join-Path $custom 'not-ours.txt')) -eq 'mine')
Check 'custom folder refused: Run value not changed' (((Get-ItemProperty $runKey -ErrorAction SilentlyContinue).Mithnah) -eq $runBefore)
Check 'custom folder refused: no uninstall key points into it' (-not ((Test-Path $unKey) -and ((Get-ItemProperty $unKey).InstallLocation -eq $custom)))

# 6b. the user's own app\ and update\ folders (the ones an upgrade removes): refused, the files survive
Reset-Custom; $null = New-Item -ItemType Directory -Force (Join-Path $custom 'app'), (Join-Path $custom 'update')
'precious' | Out-File -Encoding ascii (Join-Path $custom 'app\thesis.docx'); 'precious' | Out-File -Encoding ascii (Join-Path $custom 'update\notes.txt')
$rc = Invoke-Setup $Installer "/S /D=$custom"
Check "custom folder holding the user's own app\ and update\: refused (rc=$rc, want 3)" ($rc -eq 3)
Check 'custom folder refused: app\thesis.docx and update\notes.txt survive' (((Read-Text (Join-Path $custom 'app\thesis.docx')) -eq 'precious') -and ((Read-Text (Join-Path $custom 'update\notes.txt')) -eq 'precious'))

# 6c. an existing empty folder: installed, marker written
Reset-Custom; $null = New-Item -ItemType Directory -Force $custom
$rc = Invoke-Setup $Installer "/S /D=$custom"
Check "empty custom folder: install exit code 0 (rc=$rc)" ($rc -eq 0)
Check 'empty custom folder: launcher.exe and app\mithnah.exe there' ((Test-Path (Join-Path $custom 'launcher.exe')) -and (Test-Path (Join-Path $custom 'app\mithnah.exe')))
Check 'empty custom folder: marker .mithnah-install written' ((Read-Text (Join-Path $custom '.mithnah-install')) -match '^mithnah-install 1\s+version \S+$')
$run = (Get-ItemProperty $runKey -ErrorAction SilentlyContinue).Mithnah
Check "empty custom folder: Run value points into it (got: $run)" ($run -eq ('"' + (Join-Path $custom 'launcher.exe') + '"'))

# 6d. our folder (marker) with the user's files added: the upgrade works and the user's files stay
'mine' | Out-File -Encoding ascii (Join-Path $custom 'not-ours.txt')
$null = New-Item -ItemType Directory -Force (Join-Path $custom 'Documents'); 'precious' | Out-File -Encoding ascii (Join-Path $custom 'Documents\a.txt')
'old' | Out-File (Join-Path $custom 'app\stale-qt-plugin.dll')
$rc = Invoke-Setup $Installer "/S /D=$custom"
Check "our custom folder with foreign files: upgrade exit code 0 (rc=$rc)" ($rc -eq 0)
Check 'our custom folder: stale file in app\ removed, foreign files untouched' ((-not (Test-Path (Join-Path $custom 'app\stale-qt-plugin.dll'))) -and ((Read-Text (Join-Path $custom 'not-ours.txt')) -eq 'mine') -and ((Read-Text (Join-Path $custom 'Documents\a.txt')) -eq 'precious'))

# 6e. an earlier install of ours (before the marker existed: launcher.exe + app\mithnah.exe + uninstall.exe): accepted, marker written
Remove-Item -Force (Join-Path $custom '.mithnah-install')
Remove-Item -Path $unKey -Force -ErrorAction SilentlyContinue   # so the registry rule cannot be what accepts the folder: only the shape of the tree does
$rc = Invoke-Setup $Installer "/S /D=$custom"
Check "earlier install of ours without a marker: accepted (rc=$rc)" ($rc -eq 0)
Check 'earlier install of ours: the marker is written now' (Test-Path (Join-Path $custom '.mithnah-install'))

# 6f. uninstall: ours and the marker go, the user's files stay
$rc = Invoke-Uninstall $custom ''
$null = Wait-Gone (Join-Path $custom 'app') 20
$left = @('launcher.exe', 'app', '.mithnah-install', 'install-info.ini', 'uninstall.exe') | Where-Object { Test-Path (Join-Path $custom $_) }
Write-Host "INFO  custom folder after the uninstall holds: $(@(Get-ChildItem -Force $custom | ForEach-Object { $_.Name }) -join ', ')"
# uninstall.exe is the running program of an `_?=` run (Invoke-Uninstall): Windows cannot delete it while it runs, so it is expected to stay HERE
# (a normal uninstall copies itself to the temp folder and removes the original). Everything else we put down must be gone, and the check names what is left.
$expectedStay = @('uninstall.exe')
$unexpected = @($left | Where-Object { $expectedStay -notcontains $_ })
Check "custom folder uninstall: launcher.exe, app\, the marker and install-info.ini removed (left: $($unexpected -join ', '))" ($unexpected.Count -eq 0)
$stayed = (@($left | Where-Object { $_ -eq "uninstall.exe" }).Count -eq 1)
Write-Host "INFO  custom folder uninstall: uninstall.exe still there after the in-place (_?=) run: $stayed"
Remove-Item -Force (Join-Path $custom 'uninstall.exe') -ErrorAction SilentlyContinue
Check 'custom folder uninstall: the foreign files are still there' (((Read-Text (Join-Path $custom 'not-ours.txt')) -eq 'mine') -and ((Read-Text (Join-Path $custom 'Documents\a.txt')) -eq 'precious'))
Check 'custom folder uninstall: user data still intact' ((Get-Sha "$data\config.json") -eq $script:dataSha)

# 6g. a folder that does not exist yet: created; an empty folder is gone again after the uninstall
Reset-Custom
$rc = Invoke-Setup $Installer "/S /D=$custom"
Check "new custom folder: install exit code 0 (rc=$rc)" ($rc -eq 0)

# 6h. an uninstall.exe copied into somebody else's folder removes nothing there
Remove-Item -Recurse -Force $foreign -ErrorAction SilentlyContinue
$null = New-Item -ItemType Directory -Force (Join-Path $foreign 'app')
'precious' | Out-File -Encoding ascii (Join-Path $foreign 'app\keep.txt'); 'precious' | Out-File -Encoding ascii (Join-Path $foreign 'readme.txt')
Copy-Item (Join-Path $custom 'uninstall.exe') (Join-Path $foreign 'uninstall.exe')
$rc = Invoke-Uninstall $custom ''
Check 'new custom folder: uninstall removed our files' (Wait-Gone (Join-Path $custom 'launcher.exe') 20)
$rc = Invoke-Uninstall $foreign ''
Check "uninstall.exe in a foreign folder: the foreign app\keep.txt and readme.txt survive" (((Read-Text (Join-Path $foreign 'app\keep.txt')) -eq 'precious') -and ((Read-Text (Join-Path $foreign 'readme.txt')) -eq 'precious'))
Remove-Item -Recurse -Force $foreign -ErrorAction SilentlyContinue
Reset-Custom
Remove-Item -Force "$data\config.json" -ErrorAction SilentlyContinue

$results | ConvertTo-Json -Depth 3 | Out-File -Encoding utf8 (Join-Path $OutDir 'installer-lifecycle.json')
Write-Host ''
if ($script:fails) { Write-Host "RESULT: FAIL ($($script:fails) check(s) failed)"; exit 1 }
Write-Host 'RESULT: PASS (installer lifecycle on the runner)'
exit 0
