# Test double for tools/ci/coldstart-win.ps1 (same function names). The scenario comes from $env:COLDSTART_STUB_SCENARIO: one token, or several
# separated by commas (e.g. 'purgefailed,splash-slow'); a token is tested with (Has 'name').
# Nothing here touches the OS: it only returns the numbers a given runner situation would produce.
$script:Scenario = $env:COLDSTART_STUB_SCENARIO
$script:Tokens = @(([string]$env:COLDSTART_STUB_SCENARIO) -split ',')
function Has([string]$t) { return ($script:Tokens -contains $t) }
$script:SbCall = 0
$script:ColdN = 0
$script:WarmN = 0

function Get-OsInfo { return [ordered]@{ os = 'stub OS'; build = '0'; logical_processors = 4 } }

# called twice per cold run: before the purge (odd calls) and after it (even calls)
function Get-StandbyMb {
  $script:SbCall++
  $before = ($script:SbCall % 2 -eq 1)
  if (Has 'nullcounters') { return $null }
  if (Has 'noshrink') { return 500.0 }
  if ($before) { return 800.0 } else { return 12.5 }
}

function Invoke-MemList([int]$Cmd) {
  if ($Cmd -eq 4 -and (Has 'purgefailed')) { return -1073741727 }   # 0xC0000061 STATUS_PRIVILEGE_NOT_HELD
  return 0
}

function Get-DefenderInfo { return [ordered]@{ available = $true; realtime_protection = $false } }
function Set-DefenderExclusion([string]$Path, [bool]$On) { return $true }

# Ruling 783: Windows' zone. The runner is on UTC. Tokens: special-zone-set-fails (the set to another zone is refused), special-zone-restore-fails (the set back
# to UTC is refused). COLDSTART_STUB_ZONELOG gets one line per set.
$script:StubZone = 'UTC'
function Get-WindowsZoneId { return $script:StubZone }
function Set-WindowsZoneId([string]$Id) {
  if ($env:COLDSTART_STUB_ZONELOG) { Add-Content -Path $env:COLDSTART_STUB_ZONELOG -Value ('set ' + $Id) }
  if ((Has 'special-zone-set-fails') -and $Id -ne 'UTC') { throw 'stub: Set-TimeZone was refused' }
  if ((Has 'special-zone-restore-fails') -and $Id -eq 'UTC') { throw 'stub: Set-TimeZone back was refused' }
  $script:StubZone = $Id
}

# Ruling 783: a start with a data folder of its own (--data-dir "<dir>": only the special starts pass it). The stub reads time.json there and does what the app does
# before its first frame, by the zone Windows is in: the app reads the wall in Baghdad's rules (+3), so the zone difference it learns is (offset - 3) h. The BUILD
# TIME RULE (core/time/time_source.cpp, trackZones): when that wall is before the build (the stub's build is an hour old) the app writes NOTHING; on UTC the wall is
# 3 h back, so a start that did not move the zone is not exercised. A file of 1.0.2 gets the difference and costs 40 ms, another difference is replaced by it for
# 60 ms, a file that is right costs nothing. The text of the file at the first frame is returned (the snapshot); the app's save on quit comes after it. The app logs
# the write (ruling 784) as a WARN line in <data>\logs\mithnah.log.
# Tokens: special-slow (both writes cost 700 ms), special-slow-zone (only the changed-difference write costs 700 ms), special-nowrite (the app writes nothing),
# special-nozone (it does not replace a changed zone difference), special-nopaint (it never paints with a data folder), special-throws (the launch throws),
# special-gone (it deletes time.json), special-ordinary-writes (a file that is right is rewritten with another zone difference), special-quitonly (the write is
# only made by the save on quit, after the first frame), special-nosnapshot (the file cannot be read at the first frame), special-nomark (the changed difference
# only gets the unconfirmed mark and keeps its value), special-wslow (the logged write takes 250 ms), special-wspike (the write of round 2 of the 1.0.2 kind takes
# 600 ms, the others 20), special-nowritelog (no write line: a build without the timing), special-writefailed (the line says failed), special-writetwice (two
# lines), special-ordinary-logs (an ordinary start logs a write line), special-wlog-elsewhere (the line goes to another start's folder).
# COLDSTART_STUB_FILESLOG gets, at every special start, whether coldstart.json and the verdict file exist and whether coldstart.json already has special_starts.
function Add-StubWriteLog([string]$Data, [string]$Text) {
  $dir = Join-Path $Data 'logs'
  if (Has 'special-wlog-elsewhere') { $dir = Join-Path (Split-Path $Data -Parent) 'special-elsewhere-data\logs' }
  $null = New-Item -ItemType Directory -Force -Path $dir
  Add-Content -Path (Join-Path $dir 'mithnah.log') -Value ('2026-12-20T10:00:00.000Z WARN  mithnah.time ' + $Text)
}
function Invoke-StubSpecialLaunch([string]$Data, [string]$Startup, [string]$SnapshotFile) {
  if (Has 'special-throws') { throw 'stub: the launch of a special start failed' }
  if ($env:COLDSTART_STUB_FILESLOG) {
    $od = Split-Path $Startup -Parent
    $cj = Join-Path $od 'coldstart.json'
    $has = (Test-Path $cj); $sp = $false; if ($has) { $sp = ((Get-Content $cj -Raw) -match 'special_starts') }
    Add-Content -Path $env:COLDSTART_STUB_FILESLOG -Value ('json=' + $has + ' verdict=' + (Test-Path (Join-Path $od 'start-gates-verdict.json')) + ' special_in_json=' + $sp)
  }
  $offsets = @{ 'UTC' = 0; 'Arabic Standard Time' = 3; 'Pakistan Standard Time' = 5 }
  $diff = ([int]$offsets[$script:StubZone] - 3) * 3600000
  $appWrites = ($diff -ge -3600000)   # the wall (UTC + diff) is not before the build, which is an hour old
  $round = [int][regex]::Match($Data, '(\d+)$').Groups[1].Value
  $kindOld = ($Data -match 'special-old_file-')
  $isOrdinary = ($Data -match 'special-ordinary-')
  $tf = Join-Path $Data 'time.json'
  $ms = 3500
  $o = $null
  if (Test-Path $tf) { try { $o = Get-Content $tf -Raw | ConvertFrom-Json } catch { $o = $null } }
  $write = $null
  if ($o -and $appWrites) {
    $names = @($o.PSObject.Properties | ForEach-Object { $_.Name })
    $cost = 0
    if (-not ($names -contains 'zoneDiffMs')) { $write = $diff; $cost = 40; if (Has 'special-slow') { $cost = 700 } }
    elseif ($o.zoneDiffMs -ne $diff) {
      $write = $diff; $cost = 60
      if (Has 'special-slow') { $cost = 700 }
      if (Has 'special-slow-zone') { $cost = 700 }
      if (Has 'special-nozone') { $write = $null; $cost = 0 }
      if ((Has 'special-nomark') -and $null -ne $write) { $write = [int64]$o.zoneDiffMs; $cost = 5 }   # a mark and nothing else: the planted value stays
    }
    elseif (Has 'special-ordinary-writes') { $write = -7200000; $cost = 5 }
    if ($null -ne $write -and (Has 'special-nowrite')) { $write = $null; $cost = 0 }
    if ($null -ne $write -and (Has 'special-quitonly')) { $cost = 0 }   # the write comes later: the first frame does not wait for it
    $ms += $cost
  }
  $text = $null
  if ($null -ne $write) { $text = '{"schema":1,"lastSeenUtcMs":1,"correctionMs":0,"utcOffsetMs":null,"zoneDiffMs":' + $write + '}' }
  if ($null -ne $text -and -not (Has 'special-quitonly')) { [IO.File]::WriteAllText($tf, $text, (New-Object System.Text.UTF8Encoding($false))) }
  $snapshot = $null
  if (Test-Path $tf) { $snapshot = Get-Content $tf -Raw }   # what is in the file when the first frame is drawn
  if (Has 'special-nosnapshot') { $snapshot = $null }
  if ($null -ne $text -and (Has 'special-quitonly')) { [IO.File]::WriteAllText($tf, $text, (New-Object System.Text.UTF8Encoding($false))) }   # the save on quit
  # the app's log of the write (ruling 784)
  $wms = 20; if (Has 'special-wslow') { $wms = 250 }
  if ((Has 'special-wspike') -and $kindOld -and $round -eq 2) { $wms = 600 }
  if ($null -ne $text -and -not (Has 'special-nowritelog')) {
    if (Has 'special-writefailed') { Add-StubWriteLog $Data 'event=time_store.write result=failed reason=storage.no_space ms=15' }
    else { Add-StubWriteLog $Data ('event=time_store.write result=ok ms=' + $wms) }
    if (Has 'special-writetwice') { Add-StubWriteLog $Data ('event=time_store.write result=ok ms=' + $wms) }
  }
  if ($isOrdinary -and (Has 'special-ordinary-logs')) { Add-StubWriteLog $Data 'event=time_store.write result=ok ms=3' }
  if (Has 'special-gone') { Remove-Item $tf -Force -ErrorAction SilentlyContinue }
  if (Has 'special-nopaint') { $ms = $null; $snapshot = $null }
  $kv = $null
  if ($null -ne $ms) { $kv = [ordered]@{ first_paint_ms = ($ms - 20); shown_ms = ($ms - 40) } }
  $res = [ordered]@{ first_paint_ms_outside = $ms; exited = $true; startup = $kv }
  if ($SnapshotFile) { $res.time_file_at_first_frame = $snapshot }
  return $res
}

function Invoke-AppLaunch([string]$Exe, [string]$LaunchArgs, [string]$Dir, [bool]$Capped, [uint32]$Rate, [string]$Startup, [int]$TimeoutMs, [string]$SnapshotFile = '') {
  if ($env:COLDSTART_STUB_ARGSLOG) { Add-Content -Path $env:COLDSTART_STUB_ARGSLOG -Value ($Startup + ' ' + $LaunchArgs) }   # the arguments of every app start, in order
  if ($LaunchArgs -match '--data-dir "([^"]+)"') { return (Invoke-StubSpecialLaunch $Matches[1] $Startup $SnapshotFile) }
  $cold = ($Startup -match '-cold\d+\.csv\.startup$')
  $warmMs = 600
  $coldMs = 3500
  if (Has 'fail') { $coldMs = 11500 }                  # median over the 10 s limit
  if (Has 'warmslow') { $warmMs = 1500 }               # warm first paint over the 1 s limit, cold fine
  if (Has 'notslower') { $coldMs = 640 }               # purge "worked" on paper but cold == warm
  if (Has 'notslower-slow') { $coldMs = 12000; $warmMs = 11900 }   # over the limit, but nothing proves it is cold (and warm is over its limit too)
  $ms = $warmMs
  if ($cold) {
    $script:ColdN++
    $ms = $coldMs + 37 * ($script:ColdN % 5)
    if ((Has 'maxover') -and -not $Capped -and ($script:ColdN % 5) -eq 3) { $ms = 12000 }   # one slow cold run: the max is reported, the median gates
    if ($Capped) { $ms = $ms * 3 }
    if ((Has 'unpainted') -and -not $Capped -and $script:ColdN -eq 3) { $ms = $null }
  } elseif ($Capped) { $ms = $warmMs * 3 }
  elseif (Has 'warmnopaint') {   # the uncapped warm runs: only every third one paints (a crashed warm run has no reading)
    $script:WarmN++
    if (($script:WarmN % 3) -ne 0) { $ms = $null } else { $ms = 290 }
  }
  $kv = $null
  if ($null -ne $ms) { $kv = [ordered]@{ first_paint_ms = ($ms - 20); shown_ms = ($ms - 40) } }
  return [ordered]@{ first_paint_ms_outside = $ms; exited = $true; startup = $kv }
}

# Launcher splash + control (rulings 3, 38-41). Tags: launcher 'splash-cold<i>' / 'splash-warm<w>', control 'ctl-cold<i>' / 'ctl-warm<w>'.
# Default: launcher cold 900+10*i ms, control cold 700+10*i ms (difference 200 ms, alarm limit 1000), launcher warm 60 ms (limit 100), launcher phases
# entry..window..painted: cold 90 ms from entry to paint, warm 40 ms (limit 200).
# Tokens: splash-slow (launcher = control + 1500 in every pair: the median alarm), splash-onepair (only pair 4 is +5000, the others +200: one noisy pair
# must NOT trip the alarm), splash-majority (pairs 1-11 of 20 are +1500: the median is 1500), splash-none (the launcher never shows a window), control-none
# (the control never paints), phases-none (launcher writes no main_entry_ms / window_created_ms: today's launcher), phases-partial (only odd pairs write
# them), phase-slow (launcher cold entry to painted 350 ms, control 90: difference 260), phase-slow-warm (warm entry to painted 350 ms), phase-onepair (only
# launcher pair 4 is 350 ms: the median holds), phase-both-slow (launcher AND control 350 ms cold: absolute is not gated), phase-majority (launcher pairs 1-11
# of 20 are 250 ms: difference 160), ctl-phases-none (the control writes no main_entry_ms / window_created_ms), warmsplash-slow (warm launcher 150 ms),
# warmsplash-onerun (only warm run 2 is 150 ms: the SLOWEST run counts), warmnopaint (the app's uncapped warm runs: two of every three never paint),
# phase-negspan (launcher pair 5 reports splash_painted_ms before main_entry_ms), method-mismatch (launcher polled, control hook).
function Invoke-SplashLaunch([string]$Exe, [string]$Dir, [string]$Tag, [int]$TimeoutMs) {
  if ($env:COLDSTART_STUB_ORDERLOG) { Add-Content -Path $env:COLDSTART_STUB_ORDERLOG -Value $Tag }   # launch order, for the alternation test
  $ctl = ($Tag -match '^ctl')
  $cold = ($Tag -match 'cold')
  $i = [int][regex]::Match($Tag, '\d+').Value
  $ctlMs = 700 + 10 * $i
  if ($ctl) { $ms = if ($cold) { $ctlMs } else { 250 } }
  else {
    $ms = if ($cold) { $ctlMs + 200 } else { 60 }
    if ($cold -and (Has 'splash-slow')) { $ms = $ctlMs + 1500 }
    if ($cold -and (Has 'splash-onepair') -and $i -eq 4) { $ms = $ctlMs + 5000 }
    if ($cold -and (Has 'splash-majority') -and $i -le 11) { $ms = $ctlMs + 1500 }
    if (-not $cold -and (Has 'warmsplash-slow')) { $ms = 150 }
    if (-not $cold -and (Has 'warmsplash-onerun') -and $i -eq 2) { $ms = 150 }
    if (-not $cold -and (Has 'phase-slow-warm')) { $ms = 400 }
  }
  $phase = if ($cold) { 90 } else { 40 }
  if ((Has 'phase-slow') -and $cold -and -not $ctl) { $phase = 350 }
  if ((Has 'phase-onepair') -and $cold -and -not $ctl -and $i -eq 4) { $phase = 350 }
  if ((Has 'phase-both-slow') -and $cold) { $phase = 350 }
  if ((Has 'phase-majority') -and $cold -and -not $ctl -and $i -le 11) { $phase = 250 }
  if ((Has 'phase-slow-warm') -and -not $cold -and -not $ctl) { $phase = 350 }
  # noisy runners (ruling 72): nz<C>s<K> = the control takes C ms entry to paint cold; the launcher is 150 ms slower than it in pairs 1..K and 50 ms faster in the rest.
  # sp<K> = the launcher's process-start-to-paint is 1700 ms slower than the control's in pairs 1..K and equal to it in the rest (the ruling-40 alarm).
  foreach ($t in $script:Tokens) {
    if ($cold -and $t -match '^nz(\d+)s(\d+)$') {
      $c = [int]$Matches[1]; $k = [int]$Matches[2]
      $phase = $c; $ms = $ms + $c
      if (-not $ctl) { $d = if ($i -le $k) { 150 } else { -50 }; $phase = $c + $d; $ms = $ms + $d }
    }
    if ($cold -and -not $ctl -and $t -match '^sp(\d+)$') { if ($i -le [int]$Matches[1]) { $ms = $ms + 1500 } else { $ms = $ms - 200 } }
  }
  $entry = $ms - $phase; $window = $ms - 20
  if ((Has 'phase-negspan') -and $cold -and -not $ctl -and $i -eq 5) { $entry = $ms + 50 }   # the launcher says it painted 50 ms BEFORE its entry: wrong keys
  if (-not $ctl -and ((Has 'phases-none') -or ((Has 'phases-partial') -and ($i % 2 -eq 0)))) { $entry = $null; $window = $null }
  if (-not $ctl -and (Has 'splash-none')) { $ms = $null; $entry = $null; $window = $null }
  if ($ctl -and (Has 'ctl-phases-none')) { $entry = $null; $window = $null }
  if ($ctl -and (Has 'control-none')) { $ms = $null; $entry = $null; $window = $null }
  $method = 'stub'
  if ((Has 'method-mismatch') -and -not $ctl) { $method = 'stub polled'; $entry = $null; $window = $null }
  return [ordered]@{ splash_ms_outside = $ms; method = $method; main_entry_ms = $entry; window_created_ms = $window; splash_painted_ms = $ms }
}

# Static launcher facts (ruling 39). Default: 460,800 bytes (the baseline), load-time imports kernel32 / user32 / gdi32 / msvcrt (+ advapi32).
# Tokens: launcher-shell32 (also imports shell32.dll at load time), launcher-big (600,000 bytes, over the cap 576,000), launcher-unreadable (error),
# launcher-delay (shell32 only through the delay-load table: allowed).
function Get-LauncherStatic([string]$Exe) {
  if (Has 'launcher-unreadable') { return [ordered]@{ error = 'cannot read launcher.exe: stub'; size_bytes = $null } }
  $imp = @('advapi32.dll', 'gdi32.dll', 'kernel32.dll', 'msvcrt.dll', 'user32.dll')
  $delay = @()
  if (Has 'launcher-shell32') { $imp += 'shell32.dll' }
  if (Has 'launcher-delay') { $delay += 'shell32.dll' }
  $size = 460800
  if (Has 'launcher-big') { $size = 600000 }
  return [ordered]@{ size_bytes = $size; imports = @($imp | Sort-Object); delay_imports = $delay; error = $null }
}
