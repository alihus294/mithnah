# Test double for tools/ci/coldstart-win.ps1 (same function names). The scenario comes from $env:COLDSTART_STUB_SCENARIO: one token, or several
# separated by commas (e.g. 'purgefailed,splash-slow'); a token is tested with (Has 'name').
# Nothing here touches the OS: it only returns the numbers a given runner situation would produce.
$script:Scenario = $env:COLDSTART_STUB_SCENARIO
$script:Tokens = @(([string]$env:COLDSTART_STUB_SCENARIO) -split ',')
function Has([string]$t) { return ($script:Tokens -contains $t) }
$script:SbCall = 0
$script:ColdN = 0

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

function Invoke-AppLaunch([string]$Exe, [string]$LaunchArgs, [string]$Dir, [bool]$Capped, [uint32]$Rate, [string]$Startup, [int]$TimeoutMs) {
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
  $kv = $null
  if ($null -ne $ms) { $kv = [ordered]@{ first_paint_ms = ($ms - 20); shown_ms = ($ms - 40) } }
  return [ordered]@{ first_paint_ms_outside = $ms; exited = $true; startup = $kv }
}

# Launcher splash + control (ruling 3). Tags: launcher 'splash-cold<i>' / 'splash-warm<w>', control 'ctl-cold<i>' / 'ctl-warm<w>'.
# Default: launcher cold 900+10*i ms, control cold 700+10*i ms (delta 200 ms <= 300), launcher phases entry..window..painted = 90 ms apart.
# Tokens: splash-slow (launcher = control + 450 in every pair), splash-onepair (only pair 4 is +400, the others +200: the "noisy pair"),
# splash-none (the launcher never shows a window), control-none (the control never paints), phases-none (launcher writes no main_entry_ms /
# window_created_ms: today's launcher), phases-partial (only odd pairs write them), phase-slow (entry to painted 350 ms), method-mismatch (launcher
# polled, control hook).
function Invoke-SplashLaunch([string]$Exe, [string]$Dir, [string]$Tag, [int]$TimeoutMs) {
  if ($env:COLDSTART_STUB_ORDERLOG) { Add-Content -Path $env:COLDSTART_STUB_ORDERLOG -Value $Tag }   # launch order, for the alternation test
  $ctl = ($Tag -match '^ctl')
  $cold = ($Tag -match 'cold')
  $i = [int][regex]::Match($Tag, '\d+').Value
  $ctlMs = 700 + 10 * $i
  if ($ctl) { $ms = if ($cold) { $ctlMs } else { 250 } }
  else {
    $ms = if ($cold) { $ctlMs + 200 } else { 300 }
    if ($cold -and (Has 'splash-slow')) { $ms = $ctlMs + 450 }
    if ($cold -and (Has 'splash-onepair') -and $i -eq 4) { $ms = $ctlMs + 400 }
  }
  $phase = 90
  if ((Has 'phase-slow') -and -not $ctl) { $phase = 350 }
  $entry = $ms - $phase; $window = $ms - 40
  if (-not $ctl -and ((Has 'phases-none') -or ((Has 'phases-partial') -and ($i % 2 -eq 0)))) { $entry = $null; $window = $null }
  if (-not $ctl -and (Has 'splash-none')) { $ms = $null; $entry = $null; $window = $null }
  if ($ctl -and (Has 'control-none')) { $ms = $null; $entry = $null; $window = $null }
  $method = 'stub'
  if ((Has 'method-mismatch') -and -not $ctl) { $method = 'stub polled'; $entry = $null; $window = $null }
  return [ordered]@{ splash_ms_outside = $ms; method = $method; main_entry_ms = $entry; window_created_ms = $window; splash_painted_ms = $ms }
}
