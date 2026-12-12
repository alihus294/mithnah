# Test double for tools/ci/coldstart-win.ps1 (same function names). The scenario comes from $env:COLDSTART_STUB_SCENARIO.
# Nothing here touches the OS: it only returns the numbers a given runner situation would produce.
$script:Scenario = $env:COLDSTART_STUB_SCENARIO
$script:SbCall = 0
$script:ColdN = 0

function Get-OsInfo { return [ordered]@{ os = 'stub OS'; build = '0'; logical_processors = 4 } }

# called twice per cold run: before the purge (odd calls) and after it (even calls)
function Get-StandbyMb {
  $script:SbCall++
  $before = ($script:SbCall % 2 -eq 1)
  switch ($script:Scenario) {
    'nullcounters' { return $null }
    'noshrink'     { return 500.0 }
    default        { if ($before) { return 800.0 } else { return 12.5 } }
  }
}

function Invoke-MemList([int]$Cmd) {
  if ($Cmd -eq 4 -and $script:Scenario -eq 'purgefailed') { return -1073741727 }   # 0xC0000061 STATUS_PRIVILEGE_NOT_HELD
  return 0
}

function Get-DefenderInfo { return [ordered]@{ available = $true; realtime_protection = $false } }
function Set-DefenderExclusion([string]$Path, [bool]$On) { return $true }

function Invoke-AppLaunch([string]$Exe, [string]$LaunchArgs, [string]$Dir, [bool]$Capped, [uint32]$Rate, [string]$Startup, [int]$TimeoutMs) {
  $cold = ($Startup -match '-cold\d+\.csv\.startup$')
  $warmMs = 600
  $coldMs = 3500
  switch ($script:Scenario) {
    'fail'       { $coldMs = 11500 }               # median over the 10 s limit
    'warmslow'   { $warmMs = 1500 }                # warm first paint over the 1 s limit, cold fine
    'notslower'  { $coldMs = 640 }                 # purge "worked" on paper but cold == warm
    'notslower-slow' { $coldMs = 12000; $warmMs = 11900 }   # over the limit, but nothing proves it is cold (and warm is over its limit too)
    'unpainted'  { }
  }
  $ms = $warmMs
  if ($cold) {
    $script:ColdN++
    $ms = $coldMs + 37 * ($script:ColdN % 5)
    if ($script:Scenario -eq 'maxover' -and -not $Capped -and ($script:ColdN % 5) -eq 3) { $ms = 12000 }   # one slow cold run: the max is reported, the median gates
    if ($Capped) { $ms = $ms * 3 }
    if ($script:Scenario -eq 'unpainted' -and -not $Capped -and $script:ColdN -eq 3) { $ms = $null }
  } elseif ($Capped) { $ms = $warmMs * 3 }
  $kv = $null
  if ($null -ne $ms) { $kv = [ordered]@{ first_paint_ms = ($ms - 20); shown_ms = ($ms - 40) } }
  return [ordered]@{ first_paint_ms_outside = $ms; exited = $true; startup = $kv }
}

# Launcher splash (ruling 1). Scenarios: 'splash-slow' (cold 2.4 s), 'splash-none' (no window ever: the stub launcher of Phase 1),
# 'splash-notslower' (cold == warm, fast), 'splash-slow-notslower' (cold == warm == 2 s), anything else: cold 900 ms, warm 300 ms.
$script:SplashN = 0
function Invoke-SplashLaunch([string]$LauncherExe, [string]$Dir, [string]$Tag, [int]$TimeoutMs) {
  $cold = ($Tag -match 'cold')
  $ms = 300
  if ($cold) { $script:SplashN++; $ms = 900 + 20 * ($script:SplashN % 5) }
  switch ($script:Scenario) {
    'splash-slow'      { if ($cold) { $ms = 2400 + 20 * ($script:SplashN % 5) } }
    'splash-notslower' { $ms = 320 }
    'splash-slow-notslower' { $ms = 2000 }   # slow AND cold == warm: over the limit fails without any purge proof
    'splash-none'      { $ms = $null }
  }
  return [ordered]@{ splash_ms_outside = $ms; method = 'stub' }
}
