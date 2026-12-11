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
    'fail'       { $coldMs = 7200 }
    'notslower'  { $coldMs = 640 }                 # purge "worked" on paper but cold == warm
    'notslower-slow' { $coldMs = 9000; $warmMs = 8900 }   # over the limit, but nothing proves it is cold
    'unpainted'  { }
  }
  $ms = $warmMs
  if ($cold) {
    $script:ColdN++
    $ms = $coldMs + 37 * ($script:ColdN % 5)
    if ($Capped) { $ms = $ms * 3 }
    if ($script:Scenario -eq 'unpainted' -and -not $Capped -and $script:ColdN -eq 3) { $ms = $null }
  } elseif ($Capped) { $ms = $warmMs * 3 }
  $kv = $null
  if ($null -ne $ms) { $kv = [ordered]@{ first_paint_ms = ($ms - 20); shown_ms = ($ms - 40) } }
  return [ordered]@{ first_paint_ms_outside = $ms; exited = $true; startup = $kv }
}
