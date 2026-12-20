<#
 Cold / warm start measurement and the ruling-1 / ruling-3 gates (Phase 2 ruling 8, work order F-A; PHASE4-6-ORDERS ruling 1 + 15, work order 6C;
 PHASE7-RULINGS-1 ruling 3, wave 1b).
 Windows PowerShell 5.1 compatible (CI: shell: powershell, as admin).
 Usage: powershell -File coldstart.ps1 -AppDir stage\app -OutDir out-ci\coldstart -ControlExe ci-control\splash_control.exe [-Runs 5] [-SplashRuns 20] [-RequireSplash]
                                        [-RequireLauncherPhases]
        powershell -File coldstart.ps1 -Gate -OutDir out-ci\coldstart          (re-evaluate an existing coldstart.json)
 Measures process creation -> first paint (outside the app, like footprint.ps1) of the staged mithnah.exe in four legs, -Runs cold runs each
 (+ -WarmRuns deliberately warm runs per leg as a control):
     defender exclusion OFF | ON   x   uncapped | capped (Job Object: 1 core, 10% of one core, 512 MB, as the wall PC is simulated)
 and, when the staged tree has a launcher.exe next to app\ (-StageDir, default: the parent of -AppDir), the launcher's SPLASH, measured in
 PAIRS with a CONTROL program (see below).
 "Cold" means: a fresh copy of the tree in a NEW directory (no path-keyed scan result or cache) AND the OS standby (file cache) list purged
 right before the launch (NtSetSystemInformation SystemMemoryListInformation, documented behaviour used by RAMMap/EmptyStandbyList; no download).
 Qt's own font database reads C:\Windows\Fonts on the first text draw; that folder is NOT copied and NOT excluded, so it is cold only through the purge.
 Defender legs: real-time protection state and the exclusion list are recorded; if real-time protection is off, the legs are reported as
 "not distinguishable" instead of claiming a difference. Exclusion = the directory holding the app copies (what an operator could set).

 TIMING-FILE CONTRACT (launcher.exe and the control program implement the same file; the launcher side is wave 1b's launcher commit):
   Started as   <exe> --launcher-splash-only "--launcher-splash-timing=<file>"      (env MITHNAH_SPLASH_TIMING=<file> does the same)
   the program paints its splash/window, appends to <file>, and exits 0 right after the first paint (2 when it never painted).
   The file has ONE `key=value` per line (CRLF or LF), every value a whole number of milliseconds FROM THE CREATION OF THE PROCESS
   (GetProcessTimes, so loader time counts):
     main_entry_ms=         the first statement of wWinMain
     window_created_ms=     CreateWindowExW returned
     splash_painted_ms=     the first paint finished and GDI flushed          (exists in the launcher today; the other two do not yet)
   A key may be missing (phase not reached); never write a placeholder such as 0. When a key appears twice, the LAST
   one wins. Unknown keys are ignored. The measurement reads exactly these three names (tools/ci/coldstart-win.ps1, Invoke-SplashLaunch).

 THE CONTROL (ruling 3): tools/ci/control/splash_control.c, a minimal static Win32 exe (one window, solid fill, no Qt, no C++ runtime), built in CI with
 the same MinGW 8.1 and static flags as launcher.exe (tools/ci/build_control.ps1) and NEVER staged or shipped (a -ControlExe inside the staged tree is
 refused). It writes the same three keys. Each splash leg run is a PAIR: one cold launcher run and one cold control run, each from a fresh copy in a new
 directory with its own purge right before the launch; which of the two goes first alternates (pair 1 launcher first, pair 2 control first, ...), so the
 order cannot favour one side. Warm runs of both are measured as references only.

 GATES (rulings 1, 3, 38-41). Six independent gates, each with its own state in coldstart.json:
   gate         COLD app first paint: the MEDIAN of the runs of every proven uncapped leg must be <= -GateMs (10 s). The cold max is REPORTED, not gated.
   gate_warm    WARM app first paint: the median of the warm controls of every uncapped leg must be <= -WarmGateMs (1 s). Needs no purge.
   gate_launcher (ruling 39) STATIC, on the built launcher.exe: (1) size <= baseline + 25% (-LauncherSizeBaselineBytes = 460,800 -> cap 576,000, a fixed number
                written in this script, never taken from the build under test; 0 = "NOT SET": reported loudly with the measured size, a warning, never a pass); (2) the load-time imports (everything needed before the
                first paint) may only be kernel32, user32, gdi32, advapi32, msvcrt ($LauncherImportAllow); delay-loaded and runtime-loaded DLLs are allowed.
                Anything else is a FAIL and is listed. msvcrt.dll is the C runtime MinGW 8.1 always links, a system DLL on Windows 7-11 (ruling 42).
   gate_phase   (ruling 55, replaces the absolute 200 ms of ruling 39) a DIFFERENTIAL on the launcher's own phases (splash_painted_ms - main_entry_ms):
                COLD: the median over the cold pairs of (launcher - control) <= -PhaseGateMs (100 ms); the absolute cold numbers (the smallest program takes ~480 ms
                after the purge, which is Windows paging in its own window code) are PRINTED, not gated. WARM: the launcher's own entry to first paint <= 100 ms,
                slowest run. Needs main_entry_ms from the launcher AND the control; until the launcher writes it the state is not_measured (a warning, not a pass,
                not a crash). -RequireLauncherPhases turns not_measured into a FAIL, and then missing keys on either side or fewer complete pairs than pairs
                measured also fail (without it a mix of complete and incomplete pairs is still a fail). window_created_ms is reported (entry -> window, window ->
                paint, launcher and control), not gated. Ruling 41: if the cold differential exceeds the limit, the per-phase split goes to the director.
   gate_splash_warm (ruling 39) WARM launcher splash (process creation -> first paint, hook value): the SLOWEST warm run <= -WarmSplashGateMs (100 ms). No purge needed.
   gate_splash  (ruling 40) the differential is an ALARM, not a precision gate: -SplashRuns (20) cold PAIRS of launcher and control, alternating order, EVERY pair
                printed; it fails only when the MEDIAN of the per-pair differences (launcher - control; the lower middle value for an even count, as everywhere in this script) exceeds -SplashMedianAlarmMs (1000 ms). The 300 ms
                per-pair limit of ruling 3 is withdrawn. A control that is missing or never painted still fails (no differential, no alarm). The ABSOLUTE cold
                splash figures (launcher and control) are REPORTED, not gated.
 RULING 72, AS AMENDED BY RULINGS 575/576 (noisy runners) for BOTH cold differentials (gate_phase and gate_splash): a runner is NOISY when the control's cold median
 entry-to-first-paint is above -NoisyControlMs (1000 ms; exactly 1000 is quiet). Quiet: a median over the limit fails (unchanged). Noisy: it fails only when the launcher is
 also slower in at least ceil(-NoisySlowerPairs x pairs / -NoisySlowerOf) pairs (8 of 10, so 16 of 20); otherwise, and for a median within the limit, the state is
 "not_measured" (a ::warning::, all pairs printed, exit 0): a disturbed machine measures nothing about the launcher, so a noisy "pass" no longer exists.
 Warm limits and the cold app limit are absolute on every runner but read the same noise state: over the limit on a noisy runner is "over_limit_noisy" (below).
 Splash states: pass | fail | over_limit_noisy | cold_not_achieved | not_measured (| not_set for the size cap).
   not_measured   no splash window was seen at all (a warning; -RequireSplash turns it into a fail), or for gate_phase the launcher wrote no phases, or the runner is noisy
                  (a differential then proves nothing: see RULING 72 above).
   over_limit_noisy   an ABSOLUTE value (cold app, warm app, warm splash, warm launcher phase) is over its limit while the control says the runner is noisy: not a pass, not a
                  fail, and the one NOT MEASURED that may hide a real slowdown (ruling 576), so it is printed and stored apart.
   fail           a launcher or control run never painted; the control is missing (-ControlExe absent); a limit is exceeded. Over-limit fails WITHOUT purge
                  proof (a launch that was not cold cannot be slower than a true cold one).
   cold_not_achieved   nothing is over a limit but the purge was not proven for the cold runs involved: numbers reported, neither pass nor fail.
 The purge of the SPLASH runs is proven when, for EVERY cold run of launcher and control: purge_standby_status == 0 and the standby size before AND
 after both read and after < before. (The app gates additionally require cold to be measurably slower than warm, criterion 3 below; the splash pairs do
 not: a ~1 MB exe may never be that much slower cold, and the control is the cold reference. The cold/warm figures are printed for information.)
 When the purge is not proven the output says so in words (COLD NOT ACHIEVED + the reason per run + a ::warning::); a pass is never printed then.
 A leg's purge for the APP gates is proven when ALL hold:
   (1) every cold run: purge_standby_status == 0 (NTSTATUS success),
   (2) every cold run: standby size before AND after both read (not null) and after < before (the standby list really shrank),
   (3) cold is measurably slower than the warm control: cold median >= warm median x MinColdOverWarmRatio AND cold median - warm median >= MinColdOverWarmMs.
 States of the app gates: pass | fail | cold_not_achieved (cold gate only: no leg has a proven purge: numbers reported, neither pass nor fail).
 A cold leg in which some run never painted is a fail (the app is broken; independent of the purge).
 Ruling 648: a leg whose purge is NOT proven but whose median is over the limit is not set aside: fail (quiet runner) or over_limit_noisy (noisy runner). Both legs
 unproven and nothing over the limit stays cold_not_achieved.
 Measuring always exits 0 after writing coldstart.json; -Gate exits 1 only when some gate state is fail, prints every state, and emits ::warning::
 for cold_not_achieved and not_measured (never the word PASS for them). The CI step runs LAST in the windows job, so none of the other evidence is skipped.
 Platform access (memory lists, Defender, process launch) lives in coldstart-win.ps1; -StubScript replaces it for tools/ci/test/coldstart.tests.ps1.
 START-GATE RULE OF 1.0.3 (rulings 574-580; plan: the control decides whether a result MEASURES the product):
   RUNNER STATE comes only from the control's cold median (-NoisyControlMs, ruling 72's own 1000 ms line), never from the launcher or app numbers. The purge proof is a
   separate condition: it matters only for the cold gates, and only when nothing is over a limit (an over-limit differential still fails without purge proof).
   ABSOLUTE gates (cold app, warm app, warm splash, warm launcher entry to paint): within the limit = pass on any runner (an upper bound for that VM); over the limit =
   fail on a quiet runner and "over_limit_noisy" on a noisy one (its own state: it may be a real slowdown; not a pass, not a fail). Statistic and limit unchanged.
   DIFFERENTIAL gates (cold phase, splash alarm), -SplashRuns (20) cold pairs: over the limit = fail on a quiet runner; on a noisy runner fail only when the launcher is
   slower in at least ceil(NoisySlowerPairs x pairs / NoisySlowerOf) pairs (8 of 10 = ruling 72's share, so 16 of 20), else not_measured. Within the limit: pass only on
   a quiet runner with the purge proven; noisy = not_measured (a noisy "pass" proves nothing), purge not proven = cold_not_achieved.
   A VERDICT FILE (start-gates-verdict.json, next to coldstart.json) records every gate state, the runner state, the pair count and the SHA/run/attempt of the job;
   "measured" is true only when every gate is pass or fail. -RequireMeasured makes anything else exit 1; without it the result stays green with a warning.
   Quiet-runner failures are never remeasured by this script.
 SPECIAL STARTS (rulings 783, 784; information only: no limit on the gates, never part of a verdict, never a failure). After every measurement above, and after
   the gates' own result is on disk (coldstart.json and the verdict file are written before them and coldstart.json again after them), the same step times
   two starts the gates do not: (1) the FIRST start after an update, where time.json is as 1.0.2 writes it and the app writes it once, in the new form,
   before the first frame; (2) a start that finds another zone difference in the file than the runner's present one (one write again). Beside them the
   same number of ORDINARY starts (the file as the app writes it: nothing to write), taken in the same stretch.
   THE ZONE (review B1): a new install reads Windows' wall in Asia/Baghdad; on a UTC runner that is three hours ago, before the build, and the app then
   writes nothing (time_source.cpp, trackZones). So for this section only, Windows' zone is set to -SpecialZoneId ('Pakistan Standard Time', +5, ahead
   of Baghdad: the app learns +2 h and writes it) and put back in a finally; a zone that cannot be set is NOT MEASURED with the reason, one that cannot be
   put back is said loudly (a ::error line and the first line of the printout). '' leaves the zone alone.
   THE NUMBER (ruling 784): the app logs the duration of the write (mithnah.log in the start's own data folder, a warning line `event=time_store.write
   result=ok ms=<n>`, or `result=failed reason=<code> ms=<n>`). The step reads it after the app has quit, for each start of the two kinds, and prints the
   three numbers and their median; no line, a failed write or more than one line is NOT MEASURED for that start with the reason, never a number. An
   ordinary start must log none (one that does is not counted). The director's line: the median of the three writes of either kind above
   -WriteMedianAboveMs (200), or any single write above -WriteSingleAboveMs (500), prints "ABOVE THE LINE OF RULING 784 (...): repeat once on a quiet runner;
   if it repeats, the director". The whole start beside it is information only. The runner's state (quiet or noisy, the control's cold median) is on every line.
   Each kind runs -SpecialRuns (3) times, in rounds that turn the order of the three kinds, on its own copy of the tree (made once), the standby list purged
   before each start (judged as the gates judge it: a start not proved cold is said so), on a new data folder (--data-dir) holding only time.json as it was
   put. The first frame is timed as in the legs above (Measure-Launch). time.json is read at the moment the first paint is seen (within one 20 ms poll),
   NOT after the quit: the app saves on quit too. At that moment the 1.0.2 form must be the new form with the runner's zone difference, the other kind's
   file must hold the runner's difference instead of the planted one, and an ordinary start's file must be, text for text, what was put. A start that did
   not show its write then does not count; a kind whose starts did not all count prints NOT EXERCISED and no number. The runner's present zone difference
   is the one the app itself wrote at the first 1.0.2 start. A start in which the app does not paint ends the section, and so does -SpecialBudgetSeconds
   (100), checked before every start. All numbers are the runner's disk, not a mosque's. A failure of these starts is printed and changes no gate and no
   verdict. They are the key special_starts of coldstart.json (with the seconds they took) and a line of coldstart.md.
#>
param(
  [string]$AppDir = 'stage\app',
  [string]$OutDir = 'out-ci\coldstart',
  [int]$Runs = 5,
  [int]$WarmRuns = 3,
  [int]$GateMs = 10000,
  [int]$WarmGateMs = 1000,
  [int]$SplashMedianAlarmMs = 1000,
  [int]$PhaseGateMs = 100,
  [int]$WarmSplashGateMs = 100,
  [int]$NoisyControlMs = 1000,
  [int]$NoisySlowerPairs = 8,
  [int]$NoisySlowerOf = 10,
  [int64]$LauncherSizeBaselineBytes = 460800,
  [double]$LauncherSizeGrowth = 1.25,
  [int]$SplashRuns = 20,
  [int]$SpecialRuns = 3,
  [int]$WriteMedianAboveMs = 200,
  [int]$WriteSingleAboveMs = 500,
  [int]$SpecialTimeoutMs = 30000,
  [int]$SpecialBudgetSeconds = 100,
  [string]$SpecialZoneId = 'Pakistan Standard Time',
  [string]$StageDir = '',
  [string]$ControlExe = '',
  [switch]$RequireSplash,
  [switch]$RequireLauncherPhases,
  [switch]$RequireMeasured,
  [double]$MinColdOverWarmRatio = 1.25,
  [int]$MinColdOverWarmMs = 150,
  [int]$SettleMs = 300,
  [string]$StubScript = '',
  [switch]$Gate
)
$ErrorActionPreference = 'Stop'
$UncappedLegs = @('noexcl-uncapped', 'excl-uncapped')
# Ruling 39: launcher.exe may not exceed its CURRENT size plus 25% (a fixed number, edited here, never taken from the build under test). The
# baseline is the size of the launcher.exe of the real CI build (460,800 bytes, the stage listing of CI run 49025805209, commit ab5a999); every run prints
# "launcher.exe is N bytes". 0 = NOT SET: the size cap is then reported loudly as not set (a warning, never a pass) until a number is written into the
# default of -LauncherSizeBaselineBytes.
# Ruling 39: the DLLs launcher.exe may import (load-time, i.e. needed before the first paint). Delay-loaded or runtime-loaded DLLs are not listed.
$LauncherImportAllow = @('kernel32.dll', 'user32.dll', 'gdi32.dll', 'advapi32.dll', 'msvcrt.dll')   # msvcrt: ruling 42, MinGW's C runtime

function Get-Median($Values) {
  $v = @($Values | Where-Object { $_ -ne $null } | Sort-Object)
  if ($v.Count -eq 0) { return $null }
  return $v[[math]::Floor(($v.Count - 1) / 2)]
}

# One cold run's purge proof (criteria 1 and 2). $null standby readings are NOT numbers ($null -lt 5 is true in PowerShell).
function Test-RunPurge($Run) {
  $c = $Run.cache_purge
  if ($null -eq $c) { return 'no cache_purge record' }
  if ($null -eq $c.purge_standby_status) { return 'purge status missing' }
  if ([int64]$c.purge_standby_status -ne 0) { return ('purge status 0x{0:X} (not success)' -f [int64]$c.purge_standby_status) }
  if ($null -eq $c.standby_mb_before -or $null -eq $c.standby_mb_after) { return 'standby size not readable (performance counters)' }
  if (-not ([double]$c.standby_mb_after -lt [double]$c.standby_mb_before)) { return ('standby did not shrink ({0} -> {1} MB)' -f $c.standby_mb_before, $c.standby_mb_after) }
  return $null
}

# One leg's proof that its cold runs were really cold (criteria 1-3). $Leg: an ordered hashtable of the measurement or the PSCustomObject read back
# from coldstart.json. $Leg.runs[].cache_purge, $Leg.cold_ms_outside_sorted, $Leg.warm_ms_outside_sorted, $Leg.all_runs_painted.
function Get-LegEval($Leg, [double]$Ratio, [int]$MinDiff) {
  $why = @()
  $cold = @($Leg.runs | Where-Object { $_ -ne $null })
  foreach ($r in $cold) {
    $p = Test-RunPurge $r
    if ($p) { $why += ('{0}: {1}' -f $r.tag, $p) }
  }
  $coldMs = @($Leg.cold_ms_outside_sorted | Where-Object { $_ -ne $null })
  $warmMs = @($Leg.warm_ms_outside_sorted | Where-Object { $_ -ne $null })
  $coldMedian = Get-Median $coldMs
  $warmMedian = Get-Median $warmMs
  if ($null -eq $coldMedian -or $null -eq $warmMedian) { $why += 'no cold or no warm first-paint reading to compare' }
  elseif (-not ($coldMedian -ge ($warmMedian * $Ratio) -and ($coldMedian - $warmMedian) -ge $MinDiff)) {
    $why += ('cold not measurably slower than warm (cold median {0} ms, warm median {1} ms; needs >= x{2} and >= +{3} ms)' -f $coldMedian, $warmMedian, $Ratio, $MinDiff)
  }
  $max = $null
  if ($coldMs.Count) { $max = ($coldMs | Measure-Object -Maximum).Maximum }
  return [ordered]@{ purge_proven = ($why.Count -eq 0); not_proven_because = $why; all_runs_painted = [bool]$Leg.all_runs_painted
    cold_median_ms = $coldMedian; cold_max_ms = $max; warm_median_ms = $warmMedian }
}

# COLD app first paint (ruling 1): median over the runs of every proven uncapped leg <= Limit; the max is reported only.
function Get-ColdGate($Legs, [int]$Limit, [double]$Ratio, [int]$MinDiff, [bool]$Noisy = $false) {
  $eval = [ordered]@{}
  $unpainted = @(); $gated = @(); $medians = @(); $maxes = @(); $overLegs = @(); $overUnproven = @(); $overMedians = @()
  foreach ($name in $UncappedLegs) {
    $e = Get-LegEval $Legs.$name $Ratio $MinDiff
    if (-not $e.all_runs_painted) { $unpainted += $name }
    $eval[$name] = $e
    if ($e.purge_proven) { $gated += $name; if ($null -ne $e.cold_median_ms) { $medians += $e.cold_median_ms }; if ($null -ne $e.cold_max_ms) { $maxes += $e.cold_max_ms } }
    # ruling 648: a leg whose purge is NOT proven is not set aside when its median is OVER the limit: an unproven purge can only make a start look faster,
    # so "over the limit" needs no proof (the same principle as the splash gate). Within the limit it stays unproven.
    if ($null -ne $e.cold_median_ms -and $e.cold_median_ms -gt $Limit) {
      $overLegs += $name; $overMedians += $e.cold_median_ms
      if (-not $e.purge_proven) { $overUnproven += $name }
    }
  }
  $worstMedian = $null; if ($medians.Count) { $worstMedian = ($medians | Measure-Object -Maximum).Maximum }
  if ($overMedians.Count) { $worstMedian = ($overMedians | Measure-Object -Maximum).Maximum }
  $maxAll = $null; if ($maxes.Count) { $maxAll = ($maxes | Measure-Object -Maximum).Maximum }
  if ($unpainted.Count) { $state = 'fail' }
  elseif ($overLegs.Count) { $state = $(if ($Noisy) { 'over_limit_noisy' } else { 'fail' }) }   # ruling 576 for a noisy runner
  elseif ($gated.Count -eq 0) { $state = 'cold_not_achieved' }
  elseif ($null -ne $worstMedian -and $worstMedian -le $Limit) { $state = 'pass' }
  elseif ($Noisy -and $null -ne $worstMedian) { $state = 'over_limit_noisy' }   # ruling 576: over the limit on a runner whose own control is disturbed
  else { $state = 'fail' }
  return [ordered]@{ state = $state; pass = ($state -eq 'pass'); limit_ms = $Limit; noisy_runner = $Noisy
    metric = 'uncapped cold first paint, process creation to first paint: MEDIAN of the runs, worst over the uncapped legs whose purge is proven; a leg whose purge is not proven still fails (or is over_limit_noisy) when its median is over the limit (the max is reported, not gated)'
    gated_legs = $gated; unpainted_legs = $unpainted; over_limit_legs = $overLegs; over_limit_unproven_legs = $overUnproven; uncapped_cold_median_ms = $worstMedian; uncapped_cold_max_ms = $maxAll; legs = $eval
    criteria = [ordered]@{ min_cold_over_warm_ratio = $Ratio; min_cold_over_warm_ms = $MinDiff } }
}

# WARM app first paint (ruling 1): the warm controls of every uncapped leg, median per leg, worst leg <= Limit. No purge involved.
function Get-WarmGate($Legs, [int]$Limit, [bool]$Noisy = $false) {
  $perLeg = [ordered]@{}
  $worst = $null; $missing = @()
  foreach ($name in $UncappedLegs) {
    $leg = $Legs.$name
    $readings = @(@($leg.warm_ms_outside_sorted) | Where-Object { $_ -ne $null })
    # a warm run that never painted has no reading and must not be dropped silently: the readings must be as many as the warm runs launched
    # (no record of the runs at all counts as a leg without a full set of readings)
    $launched = $null; if ($null -ne $leg.warm_controls) { $launched = @(@($leg.warm_controls) | Where-Object { $_ -ne $null }).Count }
    $m = Get-Median $readings
    $perLeg[$name] = $m
    if ($null -eq $m -or $null -eq $launched -or $readings.Count -ne $launched) { $missing += $name }
    elseif ($null -eq $worst -or $m -gt $worst) { $worst = $m }
  }
  $state = 'pass'
  if ($missing.Count -or $null -eq $worst) { $state = 'fail' } elseif ($worst -gt $Limit) { $state = $(if ($Noisy) { 'over_limit_noisy' } else { 'fail' }) }
  return [ordered]@{ state = $state; pass = ($state -eq 'pass'); limit_ms = $Limit; noisy_runner = $Noisy
    metric = 'uncapped WARM first paint, median of the warm controls per leg, worst leg'
    warm_median_ms_per_leg = $perLeg; worst_warm_median_ms = $worst; legs_without_a_reading = $missing }
}

# ---- launcher gates (rulings 3, 38-41) -------------------------------------------------------------------------------
# The splash data (coldstart.json "splash"): measured, control_measured, pairs[] = { index, order, launcher = run, control = run or $null },
# warm_controls (launcher), control_warm_controls. A run = { tag, kind, first_paint_ms_outside (the number the gates use), method, main_entry_ms,
# window_created_ms, splash_painted_ms (the timing-file keys, $null when missing), cache_purge }.

# Purge proof of the splash runs: criteria 1 and 2 of Test-RunPurge on every cold run given. Returns the list of problems (empty = proven).
function Get-PurgeProblems($Runs, [string]$Who) {
  $why = @()
  foreach ($r in @($Runs | Where-Object { $_ -ne $null })) {
    $p = Test-RunPurge $r
    if ($p) { $why += ('{0} {1}: {2}' -f $Who, $r.tag, $p) }
  }
  return $why
}

function Test-NoSplashSeen($Splash) {
  if ($null -eq $Splash -or -not $Splash.measured) { return $true }
  $seen = @(@($Splash.pairs) | Where-Object { $_ -and $_.launcher -and $null -ne $_.launcher.first_paint_ms_outside })
  return ($seen.Count -eq 0)
}

# Ruling 39: the static launcher gate. $Static = { size_bytes; imports (load-time DLL names); delay_imports } or $null / { error } when it could not be read.
function Get-LauncherGate($Static, [int64]$Baseline, [double]$Growth, $Allow, [bool]$Require) {
  $metric = 'launcher.exe: size <= baseline + 25% (fixed number in coldstart.ps1); load-time imports only kernel32, user32, gdi32, advapi32, msvcrt (delay-loaded and runtime-loaded DLLs allowed)'
  if ($null -eq $Static -or $Static.error) {
    $state = if ($Require) { 'fail' } else { 'not_measured' }
    $why = if ($Static -and $Static.error) { [string]$Static.error } else { 'no launcher.exe in the staged tree' }
    return [ordered]@{ state = $state; pass = $false; require = $Require; metric = $metric; reason = $why }
  }
  $size = [int64]$Static.size_bytes
  $limit = $null; if ($Baseline -gt 0) { $limit = [int64][math]::Floor($Baseline * $Growth) }
  $allowed = @($Allow | ForEach-Object { ([string]$_).ToLowerInvariant() })
  $bad = @(@($Static.imports) | Where-Object { $_ -and ($allowed -notcontains ([string]$_).ToLowerInvariant()) } | ForEach-Object { ([string]$_).ToLowerInvariant() })
  $why = @()
  if ($bad.Count) { $why += ('load-time imports beyond the allowlist: {0}' -f ($bad -join ', ')) }
  $sizeState = 'not_set'
  if ($null -ne $limit) {
    if ($size -gt $limit) { $sizeState = 'fail'; $why += ('launcher.exe is {0} bytes, over the cap {1} (baseline {2} + 25%)' -f $size, $limit, $Baseline) } else { $sizeState = 'pass' }
  }
  if ($why.Count) { $state = 'fail' } elseif ($sizeState -eq 'not_set') { $state = 'not_set' } else { $state = 'pass' }
  return [ordered]@{ state = $state; pass = ($state -eq 'pass'); require = $Require; metric = $metric; reason = ($why -join '; ')
    size_bytes = $size; size_baseline_bytes = $Baseline; size_limit_bytes = $limit; size_state = $sizeState
    imports = @($Static.imports); delay_imports = @($Static.delay_imports); imports_beyond_allowlist = $bad; allowlist = $allowed }
}

# Ruling 72: a NOISY runner is one where the control program itself (the smallest possible program) takes more than $NoisyControlMs ms cold, wWinMain entry to first
# paint (its splash_painted_ms - main_entry_ms; when the control wrote no phases, process start to first paint). There the two cold differentials (the phase gate
# of ruling 55 and the alarm of ruling 40) fail only when the median is over the limit AND the launcher is slower in at least Get-SlowerNeeded pairs (8 of 10, 16 of 20);
# otherwise they are "not_measured" (a warning, all pairs printed, exit 0). Rulings 575/576 replaced the "inconclusive" state and the noisy "pass".
function Get-NoisyRunner($Splash) {
  $cs = @(); $abs = @()
  foreach ($pr in @($Splash.pairs)) {
    if ($pr -and $pr.control) {
      $sp = Get-PhaseSpan $pr.control; if ($null -ne $sp) { $cs += $sp }
      if ($null -ne $pr.control.first_paint_ms_outside) { $abs += [int]$pr.control.first_paint_ms_outside }
    }
  }
  if ($cs.Count) { $m = Get-Median $cs; $basis = 'entry to first paint' } else { $m = Get-Median $abs; $basis = 'process start to first paint' }
  # no control reading at all = "unknown", which is NOT noisy: nothing then softens a fail (a missing control fails the differentials by itself)
  $st = 'unknown'; if ($null -ne $m) { $st = if ($m -gt $NoisyControlMs) { 'noisy' } else { 'quiet' } }
  return [ordered]@{ noisy = ($st -eq 'noisy'); state = $st; control_cold_median_ms = $m; basis = $basis; floor_ms = $NoisyControlMs; min_slower_pairs = $NoisySlowerPairs }
}
# Ruling 575 (Q8): ruling 72's share of slower pairs (8 of 10) follows the pair count: ceil(NoisySlowerPairs * N / NoisySlowerOf), integer arithmetic (16 of 20; 8 of 10).
function Get-SlowerNeeded([int]$N) {
  if ($N -lt 1) { return 1 }
  return [int][math]::Floor(($NoisySlowerPairs * $N + $NoisySlowerOf - 1) / $NoisySlowerOf)
}
# Ruling 40: the differential is an alarm. -SplashRuns (20) cold pairs (launcher, control), every pair listed; fails only when the MEDIAN difference exceeds Limit.
function Get-SplashGate($Splash, [int]$Limit, [bool]$Require) {
  $metric = ('alarm: median over the cold pairs of (launcher splash - control splash) <= {0} ms; every pair printed; absolute figures reported, not gated' -f $Limit)
  if (Test-NoSplashSeen $Splash) {
    $state = if ($Require) { 'fail' } else { 'not_measured' }
    return [ordered]@{ state = $state; pass = $false; limit_ms = $Limit; require = $Require; metric = $metric
      reason = 'no splash window was seen (no launcher.exe in the staged tree, or the launcher shows no window yet)' }
  }
  $pairs = @($Splash.pairs | Where-Object { $_ -ne $null })
  $detail = @(); $ctlUnpainted = @(); $launcherUnpainted = @(); $deltas = @(); $lms = @(); $cms = @(); $ctlRuns = @(); $launcherRuns = @(); $mismatch = @()
  foreach ($pr in $pairs) {
    $l = $pr.launcher; $c = $pr.control
    $lm = if ($l) { $l.first_paint_ms_outside } else { $null }
    $cm = if ($c) { $c.first_paint_ms_outside } else { $null }
    if ($l) { $launcherRuns += $l }
    if ($c) { $ctlRuns += $c }
    $delta = $null
    if ($null -ne $lm) { $lms += $lm } else { $launcherUnpainted += $pr.index }
    if ($null -ne $cm) { $cms += $cm } else { $ctlUnpainted += $pr.index }
    if ($null -ne $lm -and $null -ne $cm) {
      $delta = [int]$lm - [int]$cm
      $deltas += $delta
      if ($l.method -ne $c.method) { $mismatch += $pr.index }
    }
    $detail += [ordered]@{ index = $pr.index; order = $pr.order; launcher_ms = $lm; control_ms = $cm; delta_ms = $delta }
  }
  $why = @()
  $why += @(Get-PurgeProblems $launcherRuns 'launcher')
  $why += @(Get-PurgeProblems $ctlRuns 'control')
  $why = @($why | Where-Object { $_ })
  $controlMeasured = [bool]$Splash.control_measured
  $medDelta = Get-Median $deltas
  $noisy = Get-NoisyRunner $Splash
  $slowerPairs = @($deltas | Where-Object { $_ -gt 0 }).Count
  $needed = Get-SlowerNeeded $deltas.Count
  $reason = $null
  if (-not $controlMeasured) {
    $state = 'fail'
    $reason = 'there is no control program (-ControlExe missing or not found): the launcher cannot be compared with anything, so this is not a pass'
  }
  elseif ($ctlUnpainted.Count) { $state = 'fail'; $reason = ('the control never painted in pair(s) {0}: the differential cannot be computed, so this is not a pass' -f ($ctlUnpainted -join ', ')) }
  elseif ($launcherUnpainted.Count) { $state = 'fail'; $reason = ('the launcher splash never painted in pair(s) {0}' -f ($launcherUnpainted -join ', ')) }
  elseif ($null -eq $medDelta) { $state = 'fail'; $reason = 'no pair gave a difference' }
  elseif ($medDelta -gt $Limit -and (-not $noisy.noisy -or $slowerPairs -ge $needed)) {
    $state = 'fail'; $reason = ('the median difference launcher - control is {0} ms over {1} pairs, above the alarm limit {2} ms{3}' -f $medDelta, $deltas.Count, $Limit, $(if ($noisy.noisy) { (' (noisy runner: the launcher is slower in {0} of {1} pairs, at least {2} needed to fail)' -f $slowerPairs, $deltas.Count, $needed) } else { '' }))
  }
  elseif ($medDelta -gt $Limit) {
    $state = 'not_measured'; $reason = ('NOISY runner (the control takes a median {0} ms {1}, over {2} ms): the median difference is {3} ms, above the alarm limit {4} ms, but the launcher is slower in only {5} of {6} pairs (at least {7} needed to fail), so this proves nothing either way' -f $noisy.control_cold_median_ms, $noisy.basis, $noisy.floor_ms, $medDelta, $Limit, $slowerPairs, $deltas.Count, $needed)
  }
  elseif ($noisy.noisy) {
    $state = 'not_measured'; $reason = ('NOISY runner (the control takes a median {0} ms {1}, over {2} ms): the median difference is {3} ms, within the alarm limit {4} ms, but on a disturbed machine that is not a measurement of the launcher' -f $noisy.control_cold_median_ms, $noisy.basis, $noisy.floor_ms, $medDelta, $Limit)
  }
  elseif ($why.Count) { $state = 'cold_not_achieved' }
  else { $state = 'pass' }
  $maxDelta = $null; if ($deltas.Count) { $maxDelta = ($deltas | Measure-Object -Maximum).Maximum }
  $lmax = $null; if ($lms.Count) { $lmax = ($lms | Measure-Object -Maximum).Maximum }
  $cmax = $null; if ($cms.Count) { $cmax = ($cms | Measure-Object -Maximum).Maximum }
  return [ordered]@{ state = $state; pass = ($state -eq 'pass'); limit_ms = $Limit; require = $Require; metric = $metric; reason = $reason
    control_measured = $controlMeasured; pairs = $detail; pair_count = $deltas.Count; median_delta_ms = $medDelta; max_delta_ms = $maxDelta
    launcher_cold_median_ms = (Get-Median $lms); launcher_cold_max_ms = $lmax; control_cold_median_ms = (Get-Median $cms); control_cold_max_ms = $cmax
    pairs_with_different_methods = $mismatch; noisy_runner = $noisy.noisy; control_cold_median_for_noise_ms = $noisy.control_cold_median_ms; slower_pairs = $slowerPairs
    conclusive = ($state -eq 'pass' -or $state -eq 'fail'); slower_pairs_needed = $needed
    purge_proven = ($why.Count -eq 0); not_proven_because = $why }
}

# Ruling 39: warm launcher splash <= Limit ms, the slowest warm run. No purge needed.
function Get-WarmSplashGate($Splash, [int]$Limit, [bool]$Require, [bool]$Noisy = $false) {
  $metric = ('warm launcher splash (process creation to first paint), slowest warm run <= {0} ms' -f $Limit)
  if (Test-NoSplashSeen $Splash) {
    $state = if ($Require) { 'fail' } else { 'not_measured' }
    return [ordered]@{ state = $state; pass = $false; limit_ms = $Limit; require = $Require; metric = $metric; reason = 'no splash window was seen' }
  }
  $w = @(@($Splash.warm_controls) | ForEach-Object { if ($_) { $_.first_paint_ms_outside } } | Where-Object { $_ -ne $null })
  $n = @($Splash.warm_controls | Where-Object { $_ -ne $null }).Count
  if ($w.Count -eq 0 -or $w.Count -ne $n) {
    return [ordered]@{ state = 'fail'; pass = $false; limit_ms = $Limit; require = $Require; metric = $metric; reason = 'a warm launcher run never painted (or there was none)' }
  }
  $max = ($w | Measure-Object -Maximum).Maximum
  $state = if ($max -le $Limit) { 'pass' } elseif ($Noisy) { 'over_limit_noisy' } else { 'fail' }
  return [ordered]@{ state = $state; pass = ($state -eq 'pass'); limit_ms = $Limit; require = $Require; noisy_runner = $Noisy; metric = $metric; reason = $null
    warm_max_ms = $max; warm_median_ms = (Get-Median $w); warm_runs_ms = $w }
}

# Ruling 55 (replaces the absolute 200 ms of ruling 39): the phase gate is a DIFFERENTIAL.
#   Cold: the median over the cold pairs of (launcher - control), each side's entry to first paint (splash_painted_ms - main_entry_ms), <= Limit (100 ms).
#         The smallest possible program takes ~480 ms in the same phases after the purge (Windows paging in its own window code), so the absolute cold
#         numbers are PRINTED, not gated.
#   Warm: the launcher's own entry to first paint <= Limit (100 ms), slowest warm run (absolute).
# Missing keys on either side of a pair, a warm run without keys, or fewer complete pairs than pairs measured: a FAIL when -RequireLauncherPhases is set;
# without it, a launcher that wrote no phase keys at all is "not_measured" (a warning) and a control without keys is "not_measured" too. A mix (some pairs
# complete, some not) is inconsistent and always a fail.
function Get-PhaseSpan($Run) {
  if ($Run -and $null -ne $Run.main_entry_ms -and $null -ne $Run.splash_painted_ms) {
    $span = [int]$Run.splash_painted_ms - [int]$Run.main_entry_ms
    if ($span -ge 0) { return $span }   # painted before entry cannot happen: the keys are wrong, which counts as a missing key, never as a fast run
  }
  return $null
}
function Get-PhaseGate($Splash, [int]$Limit, [bool]$Require, [bool]$RequirePhases) {
  $metric = ('launcher phases (timing file, wWinMain entry to first paint): COLD median over the pairs of (launcher - control) <= {0} ms (absolute cold numbers reported, not gated); WARM launcher <= {0} ms, slowest run' -f $Limit)
  if (Test-NoSplashSeen $Splash) {
    $state = if ($Require -or $RequirePhases) { 'fail' } else { 'not_measured' }
    return [ordered]@{ state = $state; pass = $false; limit_ms = $Limit; require = $RequirePhases; metric = $metric
      reason = 'no splash window was seen, so there are no launcher phases' }
  }
  $pairs = @($Splash.pairs | Where-Object { $_ -ne $null })
  $warm = @(@($Splash.warm_controls) | Where-Object { $_ -ne $null })
  $diffs = @(); $lSpan = @(); $cSpan = @(); $toWindowL = @(); $toPaintL = @(); $toWindowC = @(); $toPaintC = @()
  $missL = @(); $missC = @(); $coldRuns = @(); $ctlRuns = @(); $pairDetail = @()
  foreach ($pr in $pairs) {
    $l = $pr.launcher; $c = $pr.control
    if ($l) { $coldRuns += $l }
    if ($c) { $ctlRuns += $c }
    $ls = Get-PhaseSpan $l; $cs = Get-PhaseSpan $c
    if ($null -ne $ls) { $lSpan += $ls; if ($null -ne $l.window_created_ms) { $toWindowL += ([int]$l.window_created_ms - [int]$l.main_entry_ms); $toPaintL += ([int]$l.splash_painted_ms - [int]$l.window_created_ms) } } else { $missL += $pr.index }
    if ($null -ne $cs) { $cSpan += $cs; if ($null -ne $c.window_created_ms) { $toWindowC += ([int]$c.window_created_ms - [int]$c.main_entry_ms); $toPaintC += ([int]$c.splash_painted_ms - [int]$c.window_created_ms) } } else { $missC += $pr.index }
    if ($null -ne $ls -and $null -ne $cs) { $diffs += ($ls - $cs) }
    $pairDetail += [ordered]@{ index = $pr.index; order = $pr.order; launcher_ms = $ls; control_ms = $cs; delta_ms = $(if ($null -ne $ls -and $null -ne $cs) { $ls - $cs } else { $null }) }
  }
  $warmSpan = @(); $missW = @()
  foreach ($r in $warm) { $ph = Get-PhaseSpan $r; if ($null -ne $ph) { $warmSpan += $ph } else { $missW += $r.tag } }
  $expected = $pairs.Count
  $noisy = Get-NoisyRunner $Splash
  $complete = $diffs.Count
  $got = ('{0} of {1} cold pairs complete (launcher keys missing in pair(s) [{2}], control keys missing in pair(s) [{3}]); warm runs without keys [{4}]' -f $complete, $expected, ($missL -join ', '), ($missC -join ', '), ($missW -join ', '))
  if ($complete -eq 0 -and $warmSpan.Count -eq 0) {
    $state = if ($RequirePhases) { 'fail' } else { 'not_measured' }
    $why = if ($lSpan.Count -eq 0) { 'the launcher wrote no main_entry_ms / splash_painted_ms pair to its timing file (the launcher side of the timing-file contract is not implemented yet)' } else { 'the control wrote no main_entry_ms / splash_painted_ms pair, so there is no cold differential' }
    return [ordered]@{ state = $state; pass = $false; limit_ms = $Limit; require = $RequirePhases; metric = $metric; reason = ($why + ' - ' + $got) }
  }
  $why = @(Get-PurgeProblems $coldRuns 'launcher') + @(Get-PurgeProblems $ctlRuns 'control')
  $why = @($why | Where-Object { $_ })
  $medDiff = Get-Median $diffs
  $slower = @($diffs | Where-Object { $_ -gt 0 }).Count
  $wmax = $null; if ($warmSpan.Count) { $wmax = ($warmSpan | Measure-Object -Maximum).Maximum }
  $needed = Get-SlowerNeeded $complete
  # the two halves are decided apart and then combined: fail > over_limit_noisy > not_measured > cold_not_achieved > pass (a warm half that is only over its limit
  # on a noisy runner must never hide a cold differential that fails)
  $warmOver = ($null -ne $wmax -and $wmax -gt $Limit)
  $warmReason = ('the slowest warm launcher run takes {0} ms from wWinMain entry to the first paint, above {1} ms (runs: {2})' -f $wmax, $Limit, ($warmSpan -join ', '))
  $coldFail = ($null -ne $medDiff -and $medDiff -gt $Limit -and (-not $noisy.noisy -or $slower -ge $needed))
  $reason = $null
  if ($complete -lt $expected -or $missW.Count) {
    $state = 'fail'; $reason = ('phase keys missing: ' + $got + ' - the launcher and the control write them on every run')
  }
  elseif ($warmOver -and -not $noisy.noisy) { $state = 'fail'; $reason = $warmReason }
  elseif ($coldFail) {
    $state = 'fail'; $reason = ('the cold median of (launcher - control) from wWinMain entry to the first paint is {0} ms over {1} pairs, above {2} ms{3}' -f $medDiff, $complete, $Limit, $(if ($noisy.noisy) { (' (noisy runner: the launcher is slower in {0} of {1} pairs, at least {2} needed to fail)' -f $slower, $complete, $needed) } else { '' }))
  }
  elseif ($warmOver) {   # noisy: ruling 576, the warm half is over its limit on a runner whose own control is disturbed (a real fail in the cold half would have won above)
    $state = 'over_limit_noisy'; $reason = ('NOISY runner (the control takes a median {0} ms {1}, over {2} ms): ' -f $noisy.control_cold_median_ms, $noisy.basis, $noisy.floor_ms) + $warmReason
  }
  elseif ($medDiff -gt $Limit) {
    $state = 'not_measured'; $reason = ('NOISY runner (the control takes a median {0} ms {1}, over {2} ms): the cold median of (launcher - control) is {3} ms, above {4} ms, but the launcher is slower in only {5} of {6} pairs (at least {7} needed to fail), so the cold phase gate proves nothing either way' -f $noisy.control_cold_median_ms, $noisy.basis, $noisy.floor_ms, $medDiff, $Limit, $slower, $complete, $needed)
  }
  elseif ($noisy.noisy) {
    $state = 'not_measured'; $reason = ('NOISY runner (the control takes a median {0} ms {1}, over {2} ms): the cold median of (launcher - control) is {3} ms, within {4} ms, but on a disturbed machine that is not a measurement of the launcher' -f $noisy.control_cold_median_ms, $noisy.basis, $noisy.floor_ms, $medDiff, $Limit)
  }
  elseif ($why.Count) { $state = 'cold_not_achieved' }
  else { $state = 'pass' }
  $lmax = $null; if ($lSpan.Count) { $lmax = ($lSpan | Measure-Object -Maximum).Maximum }
  $cmax = $null; if ($cSpan.Count) { $cmax = ($cSpan | Measure-Object -Maximum).Maximum }
  $dmax = $null; if ($diffs.Count) { $dmax = ($diffs | Measure-Object -Maximum).Maximum }
  return [ordered]@{ state = $state; pass = ($state -eq 'pass'); limit_ms = $Limit; require = $RequirePhases; metric = $metric; reason = $reason
    noisy_runner = $noisy.noisy; control_cold_median_for_noise_ms = $noisy.control_cold_median_ms; slower_pairs = $slower; slower_pairs_needed = $needed; conclusive = ($state -eq 'pass' -or $state -eq 'fail'); pairs = $pairDetail
    cold_pairs_complete = $complete; cold_pairs_measured = $expected; cold_median_diff_ms = $medDiff; cold_max_diff_ms = $dmax
    launcher_cold_median_ms = (Get-Median $lSpan); launcher_cold_max_ms = $lmax; control_cold_median_ms = (Get-Median $cSpan); control_cold_max_ms = $cmax
    warm_max_ms = $wmax; warm_median_ms = (Get-Median $warmSpan); warm_runs_ms = $warmSpan
    launcher_entry_to_window_median_ms = (Get-Median $toWindowL); launcher_window_to_paint_median_ms = (Get-Median $toPaintL)
    control_entry_to_window_median_ms = (Get-Median $toWindowC); control_window_to_paint_median_ms = (Get-Median $toPaintC)
    launcher_pairs_without_keys = $missL; control_pairs_without_keys = $missC; warm_runs_without_keys = $missW
    purge_proven = ($why.Count -eq 0); not_proven_because = $why }
}

# Every line of the gate report goes through here. Windows PowerShell 5.1 hard-wraps captured host output at the host width (120 in CI) in the middle of a phrase
# (CI 49039723796: three self-test assertions that look for text past column 120 failed under 5.1 and passed under pwsh 7). Lines are therefore cut at
# 100 characters on a space, deterministically and identically in both shells, the continuation indented by 4; a phrase that must stay whole is kept in one short line.
function Write-Line([string]$Text) {
  foreach ($raw in ($Text -split "`r?`n")) {
    $line = $raw
    $indent = ''
    # a workflow command (::warning ...) must stay ONE line; its texts are kept under 118 characters
    while ($line.Length -gt 100 -and -not $line.StartsWith('::')) {
      $cut = $line.LastIndexOf(' ', 100)
      if ($cut -lt 20) { $cut = 100 }
      Write-Host ($indent + $line.Substring(0, $cut).TrimEnd())
      $line = $line.Substring($cut).TrimStart()
      $indent = '    '
    }
    Write-Host ($indent + $line)
  }
}
function Write-GateResult($g, $gw, $gs, $gp, $gl, $gsw) {
  switch ($g.state) {
    'pass' {
      Write-Line ("COLD APP GATE: PASS - uncapped cold first paint median = {0} ms (limit {1} ms)" -f $g.uncapped_cold_median_ms, $g.limit_ms)
      Write-Line ("  cold max {0} ms reported (not gated); purge proven on: {1}" -f $g.uncapped_cold_max_ms, ($g.gated_legs -join ', '))
    }
    'fail' {
      if (@($g.unpainted_legs).Count) { Write-Line ("COLD APP GATE: FAIL - the app never painted in some cold runs of: {0}" -f (@($g.unpainted_legs) -join ', ')) }
      else {
        Write-Line ("COLD APP GATE: FAIL - uncapped cold first paint median = {0} ms (limit {1} ms)" -f $g.uncapped_cold_median_ms, $g.limit_ms)
        Write-Line ("  cold max {0} ms reported (not gated); purge proven on: {1}" -f $g.uncapped_cold_max_ms, (@($g.gated_legs) -join ', '))
        if (@($g.over_limit_unproven_legs).Count) { Write-Line ("  over the limit in leg(s) whose purge is NOT proven: {0} (an unproven purge can only make a start look faster)" -f (@($g.over_limit_unproven_legs) -join ', ')) }
      }
    }
    'over_limit_noisy' {
      Write-Line ("COLD APP GATE: OVER THE LIMIT ON A NOISY RUNNER - uncapped cold first paint median = {0} ms (limit {1} ms)" -f $g.uncapped_cold_median_ms, $g.limit_ms)
      if (@($g.over_limit_unproven_legs).Count) { Write-Line ("  over the limit in leg(s) whose purge is NOT proven: {0}" -f (@($g.over_limit_unproven_legs) -join ', ')) }
      Write-Line "  not a pass and not a fail: the control program is disturbed on this machine, so this may or may not be a real slowdown"
      Write-Line "::warning title=cold start gate::over the limit on a noisy runner: NOT MEASURED, may be a real slowdown, re-run"
    }
    default {
      Write-Line "COLD APP GATE: COLD NOT ACHIEVED - the file-cache purge could not be proven, so this is not a pass and not a fail."
      foreach ($k in $UncappedLegs) { $l = $g.legs.$k; foreach ($w in @($l.not_proven_because)) { Write-Line ("  {0}: {1}" -f $k, $w) } }
      Write-Line "::warning title=cold start gate::cold not achieved - the cold first paint was NOT verified (see coldstart.json)"
    }
  }
  if ($gw.state -eq 'pass') { Write-Line ("WARM APP GATE: PASS - warm first paint median = {0} ms (limit {1} ms)" -f $gw.worst_warm_median_ms, $gw.limit_ms) }
  elseif ($gw.state -eq 'over_limit_noisy') {
    Write-Line ("WARM APP GATE: OVER THE LIMIT ON A NOISY RUNNER - warm first paint median = {0} ms (limit {1} ms); not a pass, not a fail" -f $gw.worst_warm_median_ms, $gw.limit_ms)
    Write-Line "::warning title=warm app gate::over the limit on a noisy runner: NOT MEASURED, may be a real slowdown, re-run"
  }
  else { Write-Line ("WARM APP GATE: FAIL - warm first paint median = {0} ms (limit {1} ms; legs without a reading for every warm run: {2})" -f $gw.worst_warm_median_ms, $gw.limit_ms, (@($gw.legs_without_a_reading) -join ', ')) }

  # launcher.exe, static
  if ($gl.Contains('size_bytes')) {
    Write-Line ("LAUNCHER SIZE: launcher.exe is {0} bytes (baseline {1}, cap {2})" -f $gl.size_bytes, $(if ($gl.size_baseline_bytes) { $gl.size_baseline_bytes } else { 'NOT SET' }), $(if ($null -ne $gl.size_limit_bytes) { $gl.size_limit_bytes } else { 'none' }))
    Write-Line ("LAUNCHER IMPORTS (load-time): {0}; delay-loaded: {1}" -f (@($gl.imports) -join ', '), $(if (@($gl.delay_imports).Count) { @($gl.delay_imports) -join ', ' } else { 'none' }))
  }
  switch ($gl.state) {
    'pass' { Write-Line "LAUNCHER STATIC GATE: PASS - size within baseline + 25%, load-time imports only kernel32/user32/gdi32/advapi32/msvcrt" }
    'fail' {
      $parts = @(([string]$gl.reason) -split '; ')
      Write-Line "LAUNCHER STATIC GATE: FAIL"
      foreach ($x in $parts) { Write-Line ("  - {0}" -f $x) }
    }
    'not_set' {
      Write-Line ("LAUNCHER STATIC GATE: SIZE CAP NOT SET - imports are within the allowlist, but no baseline size is written into coldstart.ps1 yet. launcher.exe is {0} bytes in THIS build: put that number into the default of -LauncherSizeBaselineBytes (the cap becomes baseline x 1.25)." -f $gl.size_bytes)
      Write-Line ("::warning title=launcher size cap::NOT SET - launcher.exe is {0} bytes; set LauncherSizeBaselineBytes" -f $gl.size_bytes)
    }
    default {
      Write-Line ("LAUNCHER STATIC GATE: NOT MEASURED - {0}" -f $gl.reason)
      Write-Line "::warning title=launcher static gate::launcher.exe could not be read (size cap and imports not checked)"
    }
  }

  # absolute cold figures and every pair: reported, never gated
  if ($gs.Contains('launcher_cold_max_ms')) {
    Write-Line "SPLASH (reported, not gated), cold, process start to first paint:"
    Write-Line ("  launcher cold median {0} / max {1} ms, control cold median {2} / max {3} ms" -f $gs.launcher_cold_median_ms, $gs.launcher_cold_max_ms, $gs.control_cold_median_ms, $gs.control_cold_max_ms)
    foreach ($d in @($gs.pairs)) { Write-Line ("  pair {0} ({1}): launcher {2} ms, control {3} ms, difference {4} ms" -f $d.index, $d.order, $d.launcher_ms, $d.control_ms, $d.delta_ms) }
    if (@($gs.pairs_with_different_methods).Count) { Write-Line ("  note: pair(s) {0} compared two different measurement methods (hook vs polled window)" -f (@($gs.pairs_with_different_methods) -join ', ')) }
  }
  switch ($gs.state) {
    'pass' { Write-Line ("SPLASH ALARM: PASS - median difference launcher - control = {0} ms over {1} pairs (alarm above {2} ms; slowest pair {3} ms); purge proven for all cold runs" -f $gs.median_delta_ms, $gs.pair_count, $gs.limit_ms, $gs.max_delta_ms) }
    'fail' {
      if ($gs.reason -and $gs.Contains('control_measured')) { Write-Line ("SPLASH ALARM: FAIL - {0}" -f $gs.reason) }
      else { Write-Line ("SPLASH ALARM: FAIL - {0} (-RequireSplash is set)" -f $gs.reason) }
    }
    'cold_not_achieved' {
      Write-Line ("SPLASH ALARM: COLD NOT ACHIEVED - median difference {0} ms is within {1} ms, but the file-cache purge was NOT proven for the splash runs (not a pass, not a fail)" -f $gs.median_delta_ms, $gs.limit_ms)
      foreach ($w in @($gs.not_proven_because)) { Write-Line ("  splash: {0}" -f $w) }
      Write-Line "::warning title=splash alarm::cold not achieved - the cold splash was NOT verified (purge not proven)"
    }
    default {
      Write-Line ("SPLASH ALARM: NOT MEASURED - {0}" -f $gs.reason)
      if ($gs.Contains('noisy_runner') -and $gs.noisy_runner) { Write-Line "::warning title=splash alarm::not measured on a noisy runner (the control is disturbed), re-run" }
      else { Write-Line "::warning title=splash alarm::the launcher splash was not measured (no window); -RequireSplash fails it" }
    }
  }
  switch ($gsw.state) {
    'pass' { Write-Line ("WARM SPLASH GATE: PASS - slowest warm launcher splash {0} ms (limit {1} ms)" -f $gsw.warm_max_ms, $gsw.limit_ms) }
    'fail' { Write-Line ("WARM SPLASH GATE: FAIL - {0}" -f $(if ($gsw.reason) { $gsw.reason } else { ('slowest warm launcher splash {0} ms, limit {1} ms (runs: {2})' -f $gsw.warm_max_ms, $gsw.limit_ms, (@($gsw.warm_runs_ms) -join ', ')) })) }
    'over_limit_noisy' {
      Write-Line ("WARM SPLASH GATE: OVER THE LIMIT ON A NOISY RUNNER - slowest warm launcher splash {0} ms (limit {1} ms; runs: {2}); not a pass, not a fail" -f $gsw.warm_max_ms, $gsw.limit_ms, (@($gsw.warm_runs_ms) -join ', '))
      Write-Line "::warning title=warm splash gate::over the limit on a noisy runner: NOT MEASURED, may be a real slowdown, re-run"
    }
    default {
      Write-Line ("WARM SPLASH GATE: NOT MEASURED - {0}" -f $gsw.reason)
      Write-Line "::warning title=warm splash gate::the warm launcher splash was not measured (no splash window)"
    }
  }
  if ($gp.Contains('launcher_cold_max_ms')) {
    Write-Line "PHASES (reported, not gated): wWinMain entry to first paint, medians over the pairs:"
    Write-Line ("  cold launcher median {0} / max {1} ms, cold control median {2} / max {3} ms" -f $gp.launcher_cold_median_ms, $gp.launcher_cold_max_ms, $gp.control_cold_median_ms, $gp.control_cold_max_ms)
    Write-Line ("  launcher: entry to window {0} ms, window to paint {1} ms; control: {2} ms, {3} ms" -f $gp.launcher_entry_to_window_median_ms, $gp.launcher_window_to_paint_median_ms, $gp.control_entry_to_window_median_ms, $gp.control_window_to_paint_median_ms)
  }
  if ($gp.Contains('pairs')) {
    Write-Line ("PHASE PAIRS (entry to first paint, launcher - control; runner {0}: control cold median {1} ms; launcher slower in {2} of {3} pairs):" -f $(if ($gp.noisy_runner) { 'NOISY' } else { 'quiet' }), $gp.control_cold_median_for_noise_ms, $gp.slower_pairs, @($gp.pairs).Count)
    foreach ($d in @($gp.pairs)) { Write-Line ("  pair {0} ({1}): launcher {2} ms, control {3} ms, difference {4} ms" -f $d.index, $d.order, $d.launcher_ms, $d.control_ms, $d.delta_ms) }
  }
  switch ($gp.state) {
    'pass' { Write-Line ("PHASE GATE: PASS - cold median (launcher - control) entry to first paint = {0} ms over {1} pairs (limit {2} ms; slowest pair {3} ms); warm launcher slowest run {4} ms (limit {2} ms); purge proven" -f $gp.cold_median_diff_ms, $gp.cold_pairs_complete, $gp.limit_ms, $gp.cold_max_diff_ms, $gp.warm_max_ms) }
    'fail' {
      Write-Line ("PHASE GATE: FAIL - {0}{1}" -f $gp.reason, $(if ($gp.require -and $gp.reason -match 'no main_entry|no splash|wrote no') { ' (-RequireLauncherPhases is set)' } else { '' }))
      if ($gp.Contains('launcher_pairs_without_keys') -and ($gp.launcher_pairs_without_keys.Count -or $gp.control_pairs_without_keys.Count -or $gp.warm_runs_without_keys.Count -or $gp.cold_pairs_complete -lt $gp.cold_pairs_measured)) {
        Write-Line ("  cold pairs complete: {0} of {1}" -f $gp.cold_pairs_complete, $gp.cold_pairs_measured)
        Write-Line ("  launcher keys missing in pair(s) [{0}]" -f (@($gp.launcher_pairs_without_keys) -join ', '))
        Write-Line ("  control keys missing in pair(s) [{0}]" -f (@($gp.control_pairs_without_keys) -join ', '))
        Write-Line ("  warm launcher runs without keys [{0}]" -f (@($gp.warm_runs_without_keys) -join ', '))
      }
      if ($gp.Contains('launcher_cold_max_ms')) { Write-Line ("  per-phase split for the director (ruling 41): launcher entry to window {0} ms, window to paint {1} ms; control {2} / {3} ms (medians over the cold pairs)" -f $gp.launcher_entry_to_window_median_ms, $gp.launcher_window_to_paint_median_ms, $gp.control_entry_to_window_median_ms, $gp.control_window_to_paint_median_ms) }
    }
    'over_limit_noisy' {
      Write-Line ("PHASE GATE: OVER THE LIMIT ON A NOISY RUNNER - {0}" -f $gp.reason)
      Write-Line "::warning title=phase gate::over the limit on a noisy runner: NOT MEASURED, may be a real slowdown, re-run"
    }
    'cold_not_achieved' {
      Write-Line ("PHASE GATE: COLD NOT ACHIEVED - cold median difference {0} ms and warm slowest {1} ms are within {2} ms, but the purge was NOT proven (not a pass, not a fail)" -f $gp.cold_median_diff_ms, $gp.warm_max_ms, $gp.limit_ms)
      foreach ($w in @($gp.not_proven_because)) { Write-Line ("  phase: {0}" -f $w) }
      Write-Line "::warning title=phase gate::cold not achieved - the cold phase differential was NOT verified"
    }
    default {
      Write-Line ("PHASE GATE: NOT MEASURED - {0}" -f $gp.reason)
      if ($gp.Contains('noisy_runner') -and $gp.noisy_runner) { Write-Line "::warning title=phase gate::not measured on a noisy runner (the control is disturbed), re-run" }
      else { Write-Line "::warning title=phase gate::the phases (main_entry_ms) were not measured; -RequireLauncherPhases arms the gate" }
    }
  }
}

function Get-AllGates($J, $Cfg) {
  $nz = Get-NoisyRunner $J.splash   # the runner state comes from the control only; the absolute gates read it, nothing else
  return [ordered]@{
    gate = (Get-ColdGate $J.legs $Cfg.limit $Cfg.ratio $Cfg.diff $nz.noisy)
    gate_warm = (Get-WarmGate $J.legs $Cfg.wlimit $nz.noisy)
    gate_launcher = (Get-LauncherGate $J.launcher_static $Cfg.baseline $Cfg.growth $Cfg.allow $Cfg.require)
    gate_splash = (Get-SplashGate $J.splash $Cfg.alarm $Cfg.require)
    gate_splash_warm = (Get-WarmSplashGate $J.splash $Cfg.warmsplash $Cfg.require $nz.noisy)
    gate_phase = (Get-PhaseGate $J.splash $Cfg.phase $Cfg.require $Cfg.requirephases) }
}
function Test-AnyFail($A) { return (@('gate', 'gate_warm', 'gate_launcher', 'gate_splash', 'gate_splash_warm', 'gate_phase') | Where-Object { $A[$_].state -eq 'fail' }).Count -gt 0 }
# measured = every gate is a pass or a fail; anything else (not_measured, cold_not_achieved, not_set, over_limit_noisy) is NOT MEASURED
function Test-AnyNotMeasured($A) { return (@('gate', 'gate_warm', 'gate_launcher', 'gate_splash', 'gate_splash_warm', 'gate_phase') | Where-Object { $A[$_].state -ne 'pass' -and $A[$_].state -ne 'fail' }).Count -gt 0 }

# ---- the start-gates verdict (rulings 574-580): one line and one file that say whether this run MEASURED the product --------------------------------------
$GateLabels = [ordered]@{ gate = 'COLD APP'; gate_warm = 'WARM APP'; gate_launcher = 'LAUNCHER STATIC'; gate_splash = 'SPLASH ALARM'; gate_splash_warm = 'WARM SPLASH'; gate_phase = 'PHASE' }
function Get-StartVerdict($A, $Splash) {
  $nz = Get-NoisyRunner $Splash
  $states = [ordered]@{}
  $failed = @(); $over = @(); $other = @()
  foreach ($k in $GateLabels.Keys) {
    $st = [string]$A[$k].state
    $states[$k] = $st
    if ($st -eq 'fail') { $failed += $GateLabels[$k] }
    elseif ($st -eq 'over_limit_noisy') { $over += $GateLabels[$k] }
    elseif ($st -ne 'pass') { $other += $GateLabels[$k] }
  }
  $measured = (($over.Count + $other.Count) -eq 0)
  $result = if ($failed.Count) { 'fail' } elseif ($measured) { 'pass' } else { 'not_measured' }
  $pairs = 0; if ($A.gate_splash.Contains('pair_count') -and $null -ne $A.gate_splash.pair_count) { $pairs = [int]$A.gate_splash.pair_count }
  $needed = Get-SlowerNeeded $pairs
  $ctl = if ($null -ne $nz.control_cold_median_ms) { ('{0} ms' -f $nz.control_cold_median_ms) } else { 'none' }
  $rn = if ($nz.state -eq 'noisy') { 'NOISY' } else { [string]$nz.state }
  $tail = ('(runner {0}, control cold median {1}, line {2} ms, {3} pairs)' -f $rn, $ctl, $nz.floor_ms, $pairs)
  $parts = @()
  if ($failed.Count) { $parts += ('failed: ' + ($failed -join ', ')) }
  if ($over.Count) { $parts += ('over the limit on a noisy runner: ' + ($over -join ', ')) }
  if ($other.Count) { $parts += ('not measured: ' + ($other -join ', ')) }
  if ($result -eq 'pass') { $line = ('START GATES: MEASURED, PASS ' + $tail) }
  elseif ($result -eq 'fail' -and $measured) { $line = ('START GATES: MEASURED, FAIL - ' + ($parts -join '; ') + ' ' + $tail) }
  elseif ($result -eq 'fail') { $line = ('START GATES: FAIL - ' + ($parts -join '; ') + ' ' + $tail) }
  else { $line = ('START GATES: NOT MEASURED - ' + ($parts -join '; ') + ' ' + $tail) }
  # information only (ruling 575 Q10), no limit: the app's cold median against the control's cold median (process start to first paint)
  $ratio = $null
  $am = $A.gate.uncapped_cold_median_ms
  $cm = if ($A.gate_splash.Contains('control_cold_median_ms')) { $A.gate_splash.control_cold_median_ms } else { $null }
  if ($null -ne $am -and $null -ne $cm -and [double]$cm -gt 0) { $ratio = [math]::Round(([double]$am / [double]$cm), 2) }
  return [ordered]@{ measured = $measured; result = $result; line = $line; gates = $states; failed = $failed; over_limit_noisy = $over; not_measured = $other
    runner = $nz; pairs = $pairs; slower_pairs_needed = $needed; app_over_control_ratio = $ratio }
}
function Write-StartVerdict($V) {
  Write-Line $V.line
  if ($null -ne $V.app_over_control_ratio) {
    Write-Line ("START GATES INFO: cold app median / control cold median = {0} (information only, no limit)" -f $V.app_over_control_ratio.ToString('0.00', [Globalization.CultureInfo]::InvariantCulture))
  }
  if (-not $V.measured) {
    Write-Line "  not measured is not a pass: re-run the job on a fresh machine until the line reads START GATES: MEASURED, PASS (a release needs it)"
    Write-Line "::warning title=start gates::NOT MEASURED - this run did not prove the start times, re-run"
  }
}
# The file the release check reads. UTF-8 WITHOUT a BOM (Out-File -Encoding utf8 writes one under Windows PowerShell 5.1).
function Write-VerdictFile($V, [string]$Dir) {
  $o = [ordered]@{ schema = 1
    sha = $(if ($env:GITHUB_SHA) { [string]$env:GITHUB_SHA } else { $null })
    run_id = $(if ($env:GITHUB_RUN_ID) { [string]$env:GITHUB_RUN_ID } else { $null })
    run_attempt = $(if ($env:GITHUB_RUN_ATTEMPT) { [string]$env:GITHUB_RUN_ATTEMPT } else { $null })
    job = $(if ($env:GITHUB_JOB) { [string]$env:GITHUB_JOB } else { $null })
    measured = $V.measured; result = $V.result; line = $V.line
    runner = [ordered]@{ state = $V.runner.state; control_cold_median_ms = $V.runner.control_cold_median_ms; noisy_line_ms = $V.runner.floor_ms; basis = $V.runner.basis }
    pairs = $V.pairs; slower_pairs_needed = $V.slower_pairs_needed; app_over_control_ratio = $V.app_over_control_ratio
    gates = $V.gates; over_limit_noisy = @($V.over_limit_noisy) }
  $json = $o | ConvertTo-Json -Depth 6
  # .NET resolves a relative path against the process directory, not PowerShell's location: resolve it the PowerShell way first (ci.yml passes out-ci\coldstart)
  $full = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Dir)
  [IO.File]::WriteAllText((Join-Path $full 'start-gates-verdict.json'), $json, (New-Object System.Text.UTF8Encoding($false)))
}

# ---- the special starts of ruling 783, read on ruling 784 (printing; the measuring is below, with the other measurement code) ---------------------------------
# $S is special_starts of coldstart.json: an ordered dictionary when just measured, a parsed object under -Gate. Information only: nothing here may fail a run
# or a gate (Show-SpecialStarts catches). The number the director's line reads is the write's own duration, from the app's log (ruling 784); the whole start
# beside it is information only. Everything is the runner's disk, not a mosque's.
function Format-SpecialDiff($Value) { return ('{0:+0;-0;+0}' -f [int64]$Value) }
function Get-SpecialRunnerText($S) {
  if ($S.runner -and $S.runner.state) {
    $m = ''
    if ($null -ne $S.runner.control_cold_median_ms) { $m = (', control cold median {0} ms' -f $S.runner.control_cold_median_ms) }
    return ('runner {0}{1}' -f $S.runner.state, $m)
  }
  return 'runner state not recorded'
}
function Get-SpecialWriteText($K) {
  if ($K.write_state -eq 'measured') { return ('write {0} ms, median {1} ms' -f (@($K.write_ms_by_start) -join ', '), $K.write_median_ms) }
  return ('write NOT MEASURED - {0}' -f $K.write_reason)
}
function Get-SpecialLines([string]$Label, $K, [bool]$Ordinary, [string]$RunnerText) {
  if ($null -eq $K -or $K.state -ne 'measured') {
    $why = 'it was not run'; if ($K -and $K.reason) { $why = [string]$K.reason }
    return @("SPECIAL STARTS: {0}: NOT EXERCISED - {1}" -f $Label, $why)
  }
  $lines = @()
  if ($Ordinary) {
    $lines += ("SPECIAL STARTS: {0}: no write logged; whole start median {1} ms (min {2}, max {3}), {4} starts, information only; {5}" -f $Label, $K.median_ms, $K.min_ms, $K.max_ms, $K.counted_runs, $RunnerText)
  } else {
    $lines += ("SPECIAL STARTS: {0}: {1} (the runner's disk, not a mosque's; {2})" -f $Label, (Get-SpecialWriteText $K), $RunnerText)
    $beside = 'no ordinary start to compare with'
    if ($null -ne $K.diff_ms) { $beside = ('ordinary {0} ms, {1} ms' -f $K.ordinary_median_ms, (Format-SpecialDiff $K.diff_ms)) }
    $lines += ("SPECIAL STARTS: {0}: whole start median {1} ms ({2}), min {3}, max {4}, information only; {5}" -f $Label, $K.median_ms, $beside, $K.min_ms, $K.max_ms, $RunnerText)
  }
  if ($K.not_proved_cold) { $lines += ("SPECIAL STARTS: {0}: {1} of {2} starts NOT PROVED COLD ({3})" -f $Label, $K.not_proved_cold, $K.wanted_starts, $K.not_proved_cold_why) }
  return $lines
}
function Write-SpecialStarts($S) {
  Write-Line "SPECIAL STARTS (rulings 783, 784): the write is timed by the app's own log; no limit, not part of the START GATES verdict"
  if ($null -eq $S) { Write-Line "SPECIAL STARTS: NOT MEASURED - there are no special starts in this coldstart.json"; return }
  if ($S.zone -and $S.zone.restored -eq $false) {
    Write-Line ("SPECIAL STARTS: THE WINDOWS TIME ZONE WAS NOT PUT BACK (it was {0}, it may still be {1}): later steps on this machine run in the wrong zone" -f $S.zone.before, $S.zone.requested)
  }
  if ($S.error) {
    Write-Line ("SPECIAL STARTS: NOT MEASURED - the extra starts failed: {0}" -f $S.error)
    Write-Line "SPECIAL STARTS: the START GATES verdict is not changed by this"
    return
  }
  $rt = Get-SpecialRunnerText $S
  foreach ($ln in @(Get-SpecialLines 'ordinary start' $S.ordinary $true $rt)) { Write-Line $ln }
  foreach ($ln in @(Get-SpecialLines '1.0.2 time file' $S.old_file $false $rt)) { Write-Line $ln }
  foreach ($ln in @(Get-SpecialLines 'changed zone difference' $S.zone_changed $false $rt)) { Write-Line $ln }
  if ($null -ne $S.seconds) { Write-Line ("SPECIAL STARTS: these starts took {0} s of the step" -f $S.seconds) }
  if ($S.above_limit) {
    Write-Line ("ABOVE THE LINE OF RULING 784 ({0}): repeat once on a quiet runner; if it repeats, the director [{1}; the runner's disk, not a mosque's]" -f (@($S.above_what) -join '; '), $rt)
    Write-Line "::warning title=special starts::above the line of ruling 784: repeat once on a quiet runner, then the director"
  }
}
# A record that cannot be shown (an edited or damaged coldstart.json) is said so; it never fails a run or a gate.
function Show-SpecialStarts($S) {
  try { Write-SpecialStarts $S } catch { Write-Line ("SPECIAL STARTS: NOT SHOWN - the record cannot be read: {0}" -f $_.Exception.Message) }
}
function Get-SpecialMdLine($S) {
  if ($null -eq $S -or $S.error) { return "Special starts (rulings 783, 784, information only): NOT MEASURED$(if ($S -and $S.error) { ' - ' + $S.error })." }
  $parts = @()
  foreach ($p in @(@('ordinary start', $S.ordinary), @('1.0.2 time file', $S.old_file), @('changed zone difference', $S.zone_changed))) {
    $k = $p[1]
    if ($null -eq $k -or $k.state -ne 'measured') { $parts += ('{0}: NOT EXERCISED' -f $p[0]); continue }
    $w = ''; if ($p[0] -ne 'ordinary start') { $w = ('{0}; ' -f (Get-SpecialWriteText $k)) }
    $d = ''; if ($null -ne $k.diff_ms) { $d = (' ({0} ms to the ordinary start, information only)' -f (Format-SpecialDiff $k.diff_ms)) }
    $parts += ('{0}: {1}whole start median {2} ms{3}' -f $p[0], $w, $k.median_ms, $d)
  }
  $above = ''; if ($S.above_limit) { $above = ' **ABOVE THE LINE OF RULING 784: repeat once on a quiet runner; if it repeats, the director.**' }
  return ("Special starts (the runner's disk, not a mosque's; no limit; " + (Get-SpecialRunnerText $S) + '): ' + ($parts -join '; ') + '.' + $above)
}
function Get-SpecialMdLineSafe($S) {
  try { return (Get-SpecialMdLine $S) } catch { return ("Special starts (rulings 783, 784, information only): NOT SHOWN - the record cannot be read: {0}." -f $_.Exception.Message) }
}

if ($Gate) {
  $path = Join-Path $OutDir 'coldstart.json'
  if (-not (Test-Path $path)) { Write-Host "START GATES: FAIL - no coldstart.json (the measurement step did not finish)"; exit 1 }
  $j = Get-Content $path -Raw | ConvertFrom-Json
  $cfg = @{ ratio = $MinColdOverWarmRatio; diff = $MinColdOverWarmMs; limit = $GateMs; wlimit = $WarmGateMs; alarm = $SplashMedianAlarmMs; phase = $PhaseGateMs
    warmsplash = $WarmSplashGateMs; baseline = $LauncherSizeBaselineBytes; growth = $LauncherSizeGrowth; allow = $LauncherImportAllow
    require = [bool]$RequireSplash; requirephases = [bool]$RequireLauncherPhases }
  # the limits recorded at measurement time win over the defaults, so a re-evaluation judges what was measured by the rules it was measured under
  if ($j.gate -and $j.gate.criteria) { $cfg.ratio = [double]$j.gate.criteria.min_cold_over_warm_ratio; $cfg.diff = [int]$j.gate.criteria.min_cold_over_warm_ms }
  if ($j.gate -and $j.gate.limit_ms) { $cfg.limit = [int]$j.gate.limit_ms }
  if ($j.gate_warm -and $j.gate_warm.limit_ms) { $cfg.wlimit = [int]$j.gate_warm.limit_ms }
  if ($j.gate_splash -and $j.gate_splash.limit_ms) { $cfg.alarm = [int]$j.gate_splash.limit_ms }
  if ($j.gate_splash -and $null -ne $j.gate_splash.require) { $cfg.require = ([bool]$j.gate_splash.require -or $cfg.require) }
  if ($j.gate_splash_warm -and $j.gate_splash_warm.limit_ms) { $cfg.warmsplash = [int]$j.gate_splash_warm.limit_ms }
  if ($j.gate_phase -and $j.gate_phase.limit_ms) { $cfg.phase = [int]$j.gate_phase.limit_ms }
  if ($j.gate_phase -and $null -ne $j.gate_phase.require) { $cfg.requirephases = ([bool]$j.gate_phase.require -or $cfg.requirephases) }
  if ($j.gate_launcher -and $null -ne $j.gate_launcher.size_baseline_bytes) { $cfg.baseline = [int64]$j.gate_launcher.size_baseline_bytes }
  $all = Get-AllGates $j $cfg
  Write-GateResult $all.gate $all.gate_warm $all.gate_splash $all.gate_phase $all.gate_launcher $all.gate_splash_warm
  $verdict = Get-StartVerdict $all $j.splash
  Write-VerdictFile $verdict $OutDir
  Write-StartVerdict $verdict
  Show-SpecialStarts $j.special_starts   # ruling 783: beside the verdict in the gate record; never read by it
  if (Test-AnyFail $all) { exit 1 }
  if ($RequireMeasured -and -not $verdict.measured) { Write-Line "START GATES: exit 1, -RequireMeasured is set and this run is not measured"; exit 1 }
  exit 0
}

# ---- measurement -------------------------------------------------------------------------------------------------
# static PE facts (load-time imports, size) for the launcher gate
. (Join-Path $PSScriptRoot 'pe-static.ps1')
if ($StubScript) { . $StubScript } else { . (Join-Path $PSScriptRoot 'coldstart-win.ps1') }
$AppDir = (Resolve-Path $AppDir).Path
$null = New-Item -ItemType Directory -Force -Path $OutDir
$OutDir = (Resolve-Path $OutDir).Path
$tempBase = if ($env:RUNNER_TEMP) { $env:RUNNER_TEMP } else { [IO.Path]::GetTempPath() }
$Work = Join-Path $tempBase 'mithnah-coldstart'
if (Test-Path $Work) { Remove-Item -Recurse -Force $Work }
$null = New-Item -ItemType Directory -Force -Path $Work

function Clear-FileCache {
  $rec = [ordered]@{ standby_mb_before = (Get-StandbyMb) }
  $rec.empty_working_sets_status = (Invoke-MemList 2)
  $rec.flush_modified_status = (Invoke-MemList 3)
  $rec.purge_standby_status = (Invoke-MemList 4)
  if ($SettleMs -gt 0) { Start-Sleep -Milliseconds $SettleMs }
  $rec.standby_mb_after = (Get-StandbyMb)
  return $rec
}

$def = Get-DefenderInfo
Write-Host ("Defender: " + ($def | ConvertTo-Json -Compress))
$distinguishable = [bool]($def.available -and $def.realtime_protection)

$osInfo = Get-OsInfo
$ncpu = [int]$osInfo.logical_processors
$rate = [uint32][math]::Max(1, [math]::Round(1000 / $ncpu))

function Measure-Launch([string]$Dir, [string]$Tag, [bool]$Capped, [string]$DataDir = '', [int]$TimeoutMs = 120000, [string]$SnapshotFile = '') {
  $exe = Join-Path $Dir 'mithnah.exe'
  $log = Join-Path $OutDir "$Tag.csv"
  $launchArgs = "--size 1920x1080 --exit-after-first-paint 0.5 --tick-log `"$log`""
  if ($DataDir) { $launchArgs += " --data-dir `"$DataDir`"" }   # ruling 783: the special starts only; the gates leave the app its own data folder
  $l = Invoke-AppLaunch $exe $launchArgs $Dir $Capped $rate "$log.startup" $TimeoutMs $SnapshotFile
  $kv = $l.startup
  $rec = [ordered]@{
    tag = $Tag; capped = $Capped; first_paint_ms_outside = $l.first_paint_ms_outside
    first_paint_ms_inside = $(if ($kv) { $kv.first_paint_ms } else { $null }); shown_ms_inside = $(if ($kv) { $kv.shown_ms } else { $null })
    paint_clock_ms = $(if ($kv) { $kv.paint_clock_ms } else { $null }); paint_slide_ms = $(if ($kv) { $kv.paint_slide_ms } else { $null })
    exited_by_itself = $l.exited
  }
  if ($SnapshotFile) { $rec.time_file_at_first_frame = $l.time_file_at_first_frame }   # ruling 783 only: the gates' records keep the fields they had
  return $rec
}

# NB: PowerShell variable names are case-insensitive. A local called $runs would shadow the parameter $Runs (the failure of CI run 48868597018:
# 'Could not compare "1" to ""'), so the locals here are $coldRuns / $warmRunsList and the parameters are read through $RunCount / $WarmCount.
$RunCount = $Runs
$WarmCount = $WarmRuns
function Measure-Leg([string]$LegName, [bool]$Capped) {
  $coldRuns = @()
  for ($i = 1; $i -le $RunCount; $i++) {
    $dir = Join-Path $Work "$LegName-$i\app"
    $null = New-Item -ItemType Directory -Force -Path $dir
    Copy-Item -Path (Join-Path $AppDir '*') -Destination $dir -Recurse -Force
    $cache = Clear-FileCache
    $m = Measure-Launch $dir "$LegName-cold$i" $Capped
    $m.cache_purge = $cache
    $m.kind = 'cold'
    Write-Host ("{0,-28} first paint {1,6} ms outside, {2,6} ms inside (standby {3} -> {4} MB, purge status {5})" -f $m.tag, $m.first_paint_ms_outside, $m.first_paint_ms_inside, $cache.standby_mb_before, $cache.standby_mb_after, $cache.purge_standby_status)
    $coldRuns += $m
  }
  # control: the same tree launched again at once, file cache warm. If the cold runs look like this, the purge did not work.
  $warmDir = Join-Path $Work "$LegName-$RunCount\app"
  $warmList = @()
  for ($w = 1; $w -le $WarmCount; $w++) {
    $wm = Measure-Launch $warmDir "$LegName-warm$w" $Capped
    $wm.kind = 'warm_control'
    Write-Host ("{0,-28} first paint {1,6} ms outside, {2,6} ms inside" -f $wm.tag, $wm.first_paint_ms_outside, $wm.first_paint_ms_inside)
    $warmList += $wm
  }
  $cold = @($coldRuns | ForEach-Object { $_.first_paint_ms_outside } | Where-Object { $_ -ne $null } | Sort-Object)
  $warmMs = @($warmList | ForEach-Object { $_.first_paint_ms_outside } | Where-Object { $_ -ne $null } | Sort-Object)
  return [ordered]@{
    runs = $coldRuns; warm_controls = $warmList; warm_control = $warmList[0]
    cold_ms_outside_sorted = $cold; warm_ms_outside_sorted = $warmMs
    cold_min_ms = $(if ($cold.Count) { $cold[0] } else { $null })
    cold_median_ms = (Get-Median $cold)
    cold_max_ms = $(if ($cold.Count) { $cold[$cold.Count - 1] } else { $null })
    warm_median_ms = (Get-Median $warmMs)
    all_runs_painted = ($cold.Count -eq $RunCount)
  }
}

$R = [ordered]@{
  environment = [ordered]@{ os = $osInfo.os; build = $osInfo.build; logical_processors = $ncpu
    cap_rate_1_100_pct_of_total = $rate; runs_per_leg = $RunCount; warm_runs_per_leg = $WarmCount; app_dir = $AppDir; powershell = $PSVersionTable.PSVersion.ToString() }
  defender = $def
  defender_legs_distinguishable = $distinguishable
  legs = [ordered]@{}
}
if (-not $distinguishable) { $R.defender_note = 'Defender real-time protection is not active on this machine: the with/without exclusion legs run the same conditions and must not be read as a measured Defender effect.' }

foreach ($excl in @($false, $true)) {
  $okSet = $false
  if ($def.available) { $okSet = Set-DefenderExclusion $Work $excl }
  $exName = if ($excl) { 'excl' } else { 'noexcl' }
  foreach ($capped in @($false, $true)) {
    $capName = if ($capped) { 'capped' } else { 'uncapped' }
    $leg = "$exName-$capName"
    Write-Host "=== leg $leg (exclusion requested=$excl, applied-and-verified=$okSet) ==="
    $res = Measure-Leg $leg $capped
    $res.defender_exclusion_requested = $excl
    $res.defender_exclusion_verified = $okSet
    $R.legs[$leg] = $res
  }
}
if ($def.available) { $null = Set-DefenderExclusion $Work $false }

# ---- launcher splash: pairs with the control (ruling 3) --------------------------------------------------------------
$StageRoot = if ($StageDir) { (Resolve-Path $StageDir).Path } else { (Split-Path $AppDir -Parent) }
function Get-ControlPath {
  if (-not $ControlExe) { return $null }
  if (-not (Test-Path $ControlExe)) { return $null }
  $full = (Resolve-Path $ControlExe).Path -replace '\\', '/'
  foreach ($root in @($StageRoot, $AppDir)) {
    $r = ($root -replace '\\', '/').TrimEnd('/') + '/'
    if ($full.StartsWith($r, [StringComparison]::OrdinalIgnoreCase)) { throw "the control program ($full) is inside the staged tree ($root): it is a measuring tool and must never be staged or shipped" }
  }
  return (Resolve-Path $ControlExe).Path
}
$ControlSrc = Get-ControlPath

# One cold or warm run of the launcher or the control: the number the gates use plus the three timing-file keys.
function New-SplashRun([string]$Tag, [string]$Kind, $L, $Cache) {
  $m = [ordered]@{ tag = $Tag; kind = $Kind; first_paint_ms_outside = $L.splash_ms_outside; method = $L.method
    main_entry_ms = $L.main_entry_ms; window_created_ms = $L.window_created_ms; splash_painted_ms = $L.splash_painted_ms }
  if ($Cache) { $m.cache_purge = $Cache }
  return $m
}
function Write-SplashRun($M) {
  $c = $M.cache_purge
  if ($c) { Write-Host ("{0,-28} splash {1,6} ms outside (entry {2} / window {3} / painted {4}; standby {5} -> {6} MB, purge status {7})" -f $M.tag, $M.first_paint_ms_outside, $M.main_entry_ms, $M.window_created_ms, $M.splash_painted_ms, $c.standby_mb_before, $c.standby_mb_after, $c.purge_standby_status) }
  else { Write-Host ("{0,-28} splash {1,6} ms outside" -f $M.tag, $M.first_paint_ms_outside) }
}
# A cold launch: a fresh copy in a NEW directory, then the purge, then the launch. $What = 'launcher' (the whole staged tree) or 'control' (the exe alone).
function Invoke-ColdSplash([string]$What, [int]$Index) {
  if ($What -eq 'launcher') { $dir = Join-Path $Work "splash-$Index"; $exeName = 'launcher.exe'; $tag = "splash-cold$Index" }
  else { $dir = Join-Path $Work "ctl-$Index"; $exeName = 'splash_control.exe'; $tag = "ctl-cold$Index" }
  $null = New-Item -ItemType Directory -Force -Path $dir
  if ($What -eq 'launcher') { Copy-Item -Path (Join-Path $StageRoot '*') -Destination $dir -Recurse -Force }
  else { Copy-Item -Path $ControlSrc -Destination (Join-Path $dir $exeName) -Force }
  $cache = Clear-FileCache
  $l = Invoke-SplashLaunch (Join-Path $dir $exeName) $dir $tag 20000
  $m = New-SplashRun $tag 'cold' $l $cache
  Write-SplashRun $m
  return $m
}
function Measure-SplashLeg {
  $src = Join-Path $StageRoot 'launcher.exe'
  if (-not (Test-Path $src)) { return [ordered]@{ measured = $false; reason = "no launcher.exe in $StageRoot" } }
  $haveControl = [bool]$ControlSrc
  if (-not $haveControl) { Write-Host "no control program ($(if ($ControlExe) { "'$ControlExe' not found" } else { '-ControlExe not given' })): the launcher splash is measured WITHOUT a control, and the splash gate will FAIL" }
  $pairs = @()
  for ($i = 1; $i -le $SplashRuns; $i++) {
    # odd pairs: launcher first; even pairs: control first, so the order cannot favour either side
    $launcherFirst = (($i % 2) -eq 1)
    $order = if (-not $haveControl) { 'launcher-only' } elseif ($launcherFirst) { 'launcher-first' } else { 'control-first' }
    $lr = $null; $cr = $null
    if ($launcherFirst -or -not $haveControl) {
      $lr = Invoke-ColdSplash 'launcher' $i
      if ($haveControl) { $cr = Invoke-ColdSplash 'control' $i }
    } else {
      $cr = Invoke-ColdSplash 'control' $i
      $lr = Invoke-ColdSplash 'launcher' $i
    }
    $pairs += [ordered]@{ index = $i; order = $order; launcher = $lr; control = $cr }
  }
  # references only (not gated): the last copy of each program launched again at once, file cache warm
  $warmDir = Join-Path $Work "splash-$SplashRuns"
  $warmList = @()
  for ($w = 1; $w -le $WarmCount; $w++) {
    $l = Invoke-SplashLaunch (Join-Path $warmDir 'launcher.exe') $warmDir "splash-warm$w" 20000
    $m = New-SplashRun "splash-warm$w" 'warm_control' $l $null; Write-SplashRun $m; $warmList += $m
  }
  $ctlWarm = @()
  if ($haveControl) {
    $cdir = Join-Path $Work "ctl-$SplashRuns"
    for ($w = 1; $w -le $WarmCount; $w++) {
      $l = Invoke-SplashLaunch (Join-Path $cdir 'splash_control.exe') $cdir "ctl-warm$w" 20000
      $m = New-SplashRun "ctl-warm$w" 'warm_control' $l $null; Write-SplashRun $m; $ctlWarm += $m
    }
  }
  $coldRuns = @($pairs | ForEach-Object { $_.launcher })
  $ctlRuns = @($pairs | ForEach-Object { $_.control } | Where-Object { $_ -ne $null })
  $cold = @($coldRuns | ForEach-Object { $_.first_paint_ms_outside } | Where-Object { $_ -ne $null } | Sort-Object)
  $ctlCold = @($ctlRuns | ForEach-Object { $_.first_paint_ms_outside } | Where-Object { $_ -ne $null } | Sort-Object)
  $warmMs = @($warmList | ForEach-Object { $_.first_paint_ms_outside } | Where-Object { $_ -ne $null } | Sort-Object)
  $how = @($coldRuns | ForEach-Object { $_.method } | Where-Object { $_ } | Select-Object -Unique) -join ' / '
  if (-not $how) { $how = 'no splash seen' }
  return [ordered]@{ measured = $true; control_measured = $haveControl; control_exe = $(if ($haveControl) { $ControlSrc } else { $null })
    method = "process creation of launcher.exe to the first splash paint: $how"
    pairs = $pairs; warm_controls = $warmList; control_warm_controls = $ctlWarm
    cold_ms_outside_sorted = $cold; control_cold_ms_outside_sorted = $ctlCold; warm_ms_outside_sorted = $warmMs
    cold_median_ms = (Get-Median $cold); cold_max_ms = $(if ($cold.Count) { $cold[$cold.Count - 1] } else { $null })
    control_cold_median_ms = (Get-Median $ctlCold); control_cold_max_ms = $(if ($ctlCold.Count) { $ctlCold[$ctlCold.Count - 1] } else { $null })
    warm_median_ms = (Get-Median $warmMs); all_runs_painted = ($cold.Count -eq $SplashRuns) }
}
Write-Host '=== launcher splash (paired with the control) ==='
$R.splash = Measure-SplashLeg

# ruling 39: the built launcher.exe, statically (size and load-time imports); the file that is measured above is the file that is read here
$launcherSrc = Join-Path $StageRoot 'launcher.exe'
$R.launcher_static = $(if (Test-Path $launcherSrc) { Get-LauncherStatic $launcherSrc } else { $null })

$cfg = @{ ratio = $MinColdOverWarmRatio; diff = $MinColdOverWarmMs; limit = $GateMs; wlimit = $WarmGateMs; alarm = $SplashMedianAlarmMs; phase = $PhaseGateMs
  warmsplash = $WarmSplashGateMs; baseline = $LauncherSizeBaselineBytes; growth = $LauncherSizeGrowth; allow = $LauncherImportAllow
  require = [bool]$RequireSplash; requirephases = [bool]$RequireLauncherPhases }
$all = Get-AllGates $R $cfg
$verdict = Get-StartVerdict $all $R.splash
$g = $all.gate; $gw = $all.gate_warm; $gs = $all.gate_splash; $gp = $all.gate_phase; $gl = $all.gate_launcher; $gsw = $all.gate_splash_warm
$g.capped_reported_not_gated = [ordered]@{ noexcl_median_ms = $R.legs['noexcl-capped'].cold_median_ms; excl_median_ms = $R.legs['excl-capped'].cold_median_ms
  noexcl_max_ms = $R.legs['noexcl-capped'].cold_max_ms; excl_max_ms = $R.legs['excl-capped'].cold_max_ms }
$R.gate = $g; $R.gate_warm = $gw; $R.gate_launcher = $gl; $R.gate_splash = $gs; $R.gate_splash_warm = $gsw; $R.gate_phase = $gp

# Ruling 783 (review N4): the gates' own result is on disk BEFORE the special starts, so that a timeout or a crash in them cannot lose it. The record is
# written again below with special_starts (and coldstart.md after it); the verdict file is the same.
$R | ConvertTo-Json -Depth 10 | Out-File -Encoding utf8 (Join-Path $OutDir 'coldstart.json')
Write-VerdictFile $verdict $OutDir

# ---- special starts (rulings 783, 784): the first start after an update, and a start that finds another zone difference --------------------------------------
# Measured AFTER every measurement of the gates, and after their result is on disk, so that nothing of theirs moves and a timeout here loses nothing. Information
# only: no limit, and whatever goes wrong here is printed and recorded, never thrown past the try below. Print and JSON: Write-SpecialStarts above.
# THE ZONE: the app of a new install reads Windows' wall in Asia/Baghdad. On a UTC runner that is three hours ago, before this build, and the app then writes
# nothing (time_source.cpp: trackZones returns while the wall is before the build). So for this section only Windows' zone is set ahead of Baghdad
# (-SpecialZoneId, +5) and put back in a finally; the app then learns a zone difference of +2 h, and writes it.
function New-TimeFileText([string]$Form, $ZoneDiffMs) {
  # last seen two days ago: behind the app's clock for every pair of zones (an hour ago would be AHEAD of a wall that is 3 h behind UTC and raise a doubt)
  $seen = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds() - 172800000
  if ($Form -eq 'old') { return ('{{"schema":1,"lastSeenUtcMs":{0},"correctionMs":0}}' -f $seen) }   # as 1.0.0-1.0.2 write it
  return ('{{"schema":1,"lastSeenUtcMs":{0},"correctionMs":0,"utcOffsetMs":null,"zoneDiffMs":{1}}}' -f $seen, $ZoneDiffMs)   # a plain time, as 1.0.3 writes it
}
# What a time.json text says: is it in the new form (both keys), and which zone difference does it hold. $null: no text, or not JSON.
function Get-TimeFileState($Text) {
  if ($null -eq $Text -or -not ([string]$Text).Trim()) { return $null }
  $o = $null
  try { $o = ([string]$Text) | ConvertFrom-Json } catch { return $null }
  if ($null -eq $o) { return $null }
  $names = @($o.PSObject.Properties | ForEach-Object { $_.Name })
  $diff = $null
  if (($names -contains 'zoneDiffMs') -and $null -ne $o.zoneDiffMs) { $diff = [int64]$o.zoneDiffMs }
  return [ordered]@{ new_form = (($names -contains 'utcOffsetMs') -and ($names -contains 'zoneDiffMs')); zone_diff_ms = $diff }
}
function Read-TimeFile([string]$Path) {
  if (-not (Test-Path $Path)) { return $null }
  try { return (Get-TimeFileState ([IO.File]::ReadAllText($Path))) } catch { return $null }
}
# The write lines of the app's own log in ONE start's data folder (<data>\logs\mithnah*.log, the app's logger: warnings and above, so the success line is a
# warning too). Matched on the event text, not on the level. Read after the app has quit, so the log is complete. A build that logs no such line gives none.
function Read-WriteLog([string]$Data) {
  $res = [ordered]@{ lines = 0; ok_ms = @(); failed = @(); unreadable = 0 }
  $dir = Join-Path $Data 'logs'
  if (-not (Test-Path $dir)) { return $res }
  foreach ($f in @(Get-ChildItem -Path $dir -Filter '*.log' -File)) {
    $text = $null
    try { $text = [IO.File]::ReadAllText($f.FullName) } catch { $res.unreadable++; continue }
    foreach ($ln in ($text -split "`r?`n")) {
      if ($ln -notmatch 'event=time_store\.write result=') { continue }
      $res.lines++
      if ($ln -match 'event=time_store\.write result=ok ms=(\d+)\b') { $res.ok_ms += [int64]$Matches[1] }
      elseif ($ln -match 'event=time_store\.write result=failed reason=(\S+)') { $res.failed += $Matches[1] }
      else { $res.unreadable++ }
    }
  }
  return $res
}
# One start's write number: exactly one successful line with a number, else NO number and the reason (never a made-up one).
function Get-StartWrite($Log) {
  $r = [ordered]@{ ms = $null; note = $null }
  if ($Log.lines -eq 0) { $r.note = 'no write line in the app log (a build without the timing logs none)'; return $r }
  if ($Log.lines -gt 1) { $r.note = ('{0} write lines in the app log, one expected' -f $Log.lines); return $r }
  if (@($Log.failed).Count -eq 1) { $r.note = ('the write failed (reason {0})' -f @($Log.failed)[0]); return $r }
  if (@($Log.ok_ms).Count -eq 1) { $r.ms = [int64]@($Log.ok_ms)[0]; return $r }
  $r.note = 'the write line has no readable number'
  return $r
}
# One start of one kind: 'old_file' (time.json as 1.0.2 wrote it), 'zone_changed' (the new form, a zone difference that is NOT the runner's), 'ordinary'
# (the new form, the runner's). $Present = the zone difference the app itself wrote at the first 1.0.2 start (an hour added for zone_changed), $null before it.
# The verdict on the write is taken from the file as it was when the first frame was seen, not from the file after the quit.
function Invoke-SpecialStart([string]$Kind, [int]$Round, [string]$TreeDir, $Present) {
  $tag = "special-$Kind-cold$Round"
  $data = Join-Path $Work "special-$Kind-data$Round"   # a new folder for every start: nothing to delete, nothing a scanner may still hold, and its own log
  $file = Join-Path $data 'time.json'
  $rec = [ordered]@{ tag = $tag; kind = $Kind; round = $Round; first_paint_ms_outside = $null; first_paint_ms_inside = $null; planted_zone_diff_ms = $null
    zone_diff_ms_at_first_frame = $null; zone_diff_ms_after_quit = $null; wrote = $null; counted = $false; problem = $null; exited_by_itself = $null
    write_ms = $null; write_note = $null; write_lines = $null; purge_proven = $null; purge_not_proven_because = $null; cache_purge = $null }
  if ($Kind -ne 'old_file' -and $null -eq $Present) { $rec.problem = "no zone difference of the runner yet: the 1.0.2 start has not written the file"; return $rec }
  $null = New-Item -ItemType Directory -Force -Path $data
  $text = New-TimeFileText 'old' $null
  if ($Kind -eq 'ordinary') { $rec.planted_zone_diff_ms = $Present; $text = New-TimeFileText 'new' $Present }
  if ($Kind -eq 'zone_changed') { $rec.planted_zone_diff_ms = $Present + 3600000; $text = New-TimeFileText 'new' $rec.planted_zone_diff_ms }
  [IO.File]::WriteAllText($file, $text, (New-Object System.Text.UTF8Encoding($false)))   # no BOM: the app would call it damaged
  $rec.cache_purge = Clear-FileCache
  $why = Test-RunPurge $rec   # as the gates judge it: the purge is proved or it is not
  $rec.purge_proven = ($null -eq $why); $rec.purge_not_proven_because = $why
  $m = Measure-Launch $TreeDir $tag $false $data $SpecialTimeoutMs $file
  $rec.first_paint_ms_outside = $m.first_paint_ms_outside; $rec.first_paint_ms_inside = $m.first_paint_ms_inside; $rec.exited_by_itself = $m.exited_by_itself
  $frame = Get-TimeFileState $m.time_file_at_first_frame
  $quit = Read-TimeFile $file
  $log = Read-WriteLog $data   # after the quit: complete, and this start's own
  $rec.write_lines = $log.lines
  if ($Kind -ne 'ordinary') { $w = Get-StartWrite $log; $rec.write_ms = $w.ms; $rec.write_note = $w.note }
  if ($frame) { $rec.zone_diff_ms_at_first_frame = $frame.zone_diff_ms }
  if ($quit) { $rec.zone_diff_ms_after_quit = $quit.zone_diff_ms }
  if ($null -eq $m.first_paint_ms_outside) { $rec.problem = 'the app did not paint'; return $rec }
  if ($null -eq $frame) { $rec.problem = 'time.json could not be read when the first frame was seen'; return $rec }
  if ($Kind -eq 'old_file') {
    $rec.wrote = [bool]($frame.new_form -and $null -ne $frame.zone_diff_ms -and ($null -eq $Present -or $frame.zone_diff_ms -eq $Present))
    if (-not $rec.wrote) { $rec.problem = 'the file was not in the new form, with the runner''s zone difference, when the first frame was seen: no write before the frame' }
  } elseif ($Kind -eq 'zone_changed') {
    # the present difference, not any other value: a file that only got a mark, or another number, is not the write this kind is about
    $rec.wrote = [bool]($frame.new_form -and $null -ne $frame.zone_diff_ms -and $frame.zone_diff_ms -eq $Present -and $frame.zone_diff_ms -ne $rec.planted_zone_diff_ms)
    if (-not $rec.wrote) { $rec.problem = 'the stored zone difference was not replaced by the runner''s when the first frame was seen: no write before the frame' }
  } else {
    # an ordinary start has nothing to write: the WHOLE text of the file is what was put, and the app's log has no write line
    $same = [bool]($m.time_file_at_first_frame -and (([string]$m.time_file_at_first_frame).Trim() -ceq $text.Trim()))
    $rec.wrote = (-not $same)
    if (-not $same) { $rec.problem = 'an ordinary start changed the file' }
    elseif ($log.lines -gt 0) { $rec.problem = ('an ordinary start logged a write ({0} line(s) in the app log)' -f $log.lines) }
  }
  $rec.counted = ($null -eq $rec.problem)
  return $rec
}
# One kind's starts into a summary. A kind is EXERCISED only when every one of its starts counted; otherwise no number is given. $Stop says why the section
# ended early. The write numbers (ruling 784) are measured only when every start has its own number; the median is of those, never of fewer.
function Get-SpecialKind($Starts, [int]$Want, [string]$Stop, [bool]$Ordinary) {
  $ok = @($Starts | Where-Object { $_.counted })
  $ms = @($ok | ForEach-Object { $_.first_paint_ms_outside } | Sort-Object)
  $cold = @($Starts | Where-Object { $_.purge_proven -eq $false })
  $k = [ordered]@{ state = 'not_exercised'; reason = $null; wanted_starts = $Want; counted_runs = $ok.Count; ms_sorted = $ms
    median_ms = $null; min_ms = $null; max_ms = $null; ordinary_median_ms = $null; diff_ms = $null
    not_proved_cold = $cold.Count; not_proved_cold_why = (@($cold | ForEach-Object { $_.purge_not_proven_because } | Select-Object -Unique) -join '; ')
    write_state = 'not_exercised'; write_reason = $null; write_ms_by_start = @(); write_ms_sorted = @(); write_median_ms = $null; writes_logged = [int](($Starts | ForEach-Object { $_.write_lines } | Measure-Object -Sum).Sum)
    runs = @($Starts) }
  if ($ok.Count -eq $Want -and $Want -gt 0) {
    $k.state = 'measured'; $k.median_ms = (Get-Median $ms); $k.min_ms = $ms[0]; $k.max_ms = $ms[$ms.Count - 1]
  } else {
    $why = @($Starts | Where-Object { -not $_.counted -and $_.problem } | ForEach-Object { $_.problem } | Select-Object -Unique)
    if (@($Starts).Count -lt $Want) { if ($Stop) { $why += $Stop } else { $why += ('only {0} of {1} starts were made' -f @($Starts).Count, $Want) } }
    $k.reason = ('{0} of {1} starts counted ({2}); no number is given' -f $ok.Count, $Want, ($why -join '; '))
  }
  if (-not $Ordinary -and $k.state -eq 'measured') {
    $vals = @(); $notes = @()
    foreach ($st in @($Starts)) {
      if ($null -ne $st.write_ms) { $vals += [int64]$st.write_ms } else { $notes += ('start {0}: {1}' -f $st.round, $st.write_note) }
    }
    $k.write_ms_by_start = $vals; $k.write_ms_sorted = @($vals | Sort-Object)
    if ($vals.Count -eq $Want -and $notes.Count -eq 0) { $k.write_state = 'measured'; $k.write_median_ms = (Get-Median $vals) }
    else { $k.write_state = 'not_measured'; $k.write_reason = ($notes -join '; ') }
  }
  return $k
}
function Measure-SpecialStarts {
  $want = $SpecialRuns
  $zi = [ordered]@{ requested = $SpecialZoneId; before = $null; set = $false; restored = $null; error = $null }
  $script:SpecialZone = $zi
  $out = [ordered]@{ ruling = 783; line_ruling = 784; label = "the runner's disk, not a mosque's"; runs_per_kind = $want
    write_median_above_ms = $WriteMedianAboveMs; write_single_above_ms = $WriteSingleAboveMs; runner = $script:SpecialRunner; zone = $zi
    error = $null; above_limit = $false; above_what = @(); affects_verdict = $false; seconds = $null; stopped = $null; ordinary = $null; old_file = $null; zone_changed = $null }
  if ($want -lt 1) { $out.error = '-SpecialRuns is 0: the special starts are switched off'; return $out }
  $total = [Diagnostics.Stopwatch]::StartNew()
  $kinds = @('old_file', 'zone_changed', 'ordinary')   # round 1 starts with the 1.0.2 file: the app writes the runner's zone difference there, the other two take it
  $trees = @{}
  foreach ($kind in $kinds) {
    $tree = Join-Path $Work "special-$kind\app"
    $null = New-Item -ItemType Directory -Force -Path $tree
    Copy-Item -Path (Join-Path $AppDir '*') -Destination $tree -Recurse -Force
    $trees[$kind] = $tree
  }
  $starts = @{ old_file = @(); zone_changed = @(); ordinary = @() }
  $present = $null
  $stop = $null
  $clock = [Diagnostics.Stopwatch]::StartNew()
  try {
    if ($SpecialZoneId) {
      $zi.before = Get-WindowsZoneId
      $zi.set = $true   # even a set that fails half way is undone below
      try { Set-WindowsZoneId $SpecialZoneId } catch { throw ('the Windows time zone could not be set to {0}: {1}' -f $SpecialZoneId, $_.Exception.Message) }
    }
    for ($round = 1; $round -le $want -and -not $stop; $round++) {
      for ($i = 0; $i -lt 3 -and -not $stop; $i++) {
        if ($clock.Elapsed.TotalSeconds -ge $SpecialBudgetSeconds) { $stop = ('the time budget of {0} s was used up' -f $SpecialBudgetSeconds); break }
        $kind = $kinds[($round - 1 + $i) % 3]
        $m = Invoke-SpecialStart $kind $round $trees[$kind] $present
        if ($kind -eq 'old_file' -and $m.counted -and $null -eq $present) { $present = $m.zone_diff_ms_at_first_frame }
        $starts[$kind] += $m
        $planted = 'the 1.0.2 form'; if ($null -ne $m.planted_zone_diff_ms) { $planted = ('zone difference {0} ms' -f $m.planted_zone_diff_ms) }
        $wtxt = ''; if ($null -ne $m.write_ms) { $wtxt = ('; write {0} ms' -f $m.write_ms) } elseif ($m.write_note) { $wtxt = ('; write NOT MEASURED ({0})' -f $m.write_note) }
        $cold = ''; if ($m.purge_proven -eq $false) { $cold = ('; NOT PROVED COLD ({0})' -f $m.purge_not_proven_because) }
        if ($m.counted) { Write-Host ("{0,-34} first paint {1,6} ms outside; time.json at the first frame: {2} -> zone difference {3} ms{4}{5}" -f $m.tag, $m.first_paint_ms_outside, $planted, $m.zone_diff_ms_at_first_frame, $wtxt, $cold) }
        else { Write-Host ("{0,-34} NOT COUNTED: {1} (first paint {2} ms){3}" -f $m.tag, $m.problem, $m.first_paint_ms_outside, $cold) }
        if ($null -eq $m.first_paint_ms_outside) { $stop = ('the app did not paint in {0}: the section ended there' -f $m.tag) }
      }
    }
  } finally {
    if ($zi.set) {
      try { Set-WindowsZoneId $zi.before; $zi.restored = $true; Write-Host ("special starts: the Windows time zone is back to {0}" -f $zi.before) }
      catch {
        $zi.restored = $false; $zi.error = $_.Exception.Message
        Write-Line ("SPECIAL STARTS: THE WINDOWS TIME ZONE COULD NOT BE PUT BACK to {0}: {1}" -f $zi.before, $_.Exception.Message)
        Write-Line "::error title=special starts::the Windows time zone was NOT restored: later steps on this machine run in the wrong zone"
      }
    }
  }
  if ($stop) { Write-Host ("special starts: {0}" -f $stop) }
  $out.stopped = $stop
  $out.ordinary = Get-SpecialKind $starts.ordinary $want $stop $true
  $out.old_file = Get-SpecialKind $starts.old_file $want $stop $false
  $out.zone_changed = Get-SpecialKind $starts.zone_changed $want $stop $false
  foreach ($pair in @(@('old_file', '1.0.2 time file'), @('zone_changed', 'changed zone difference'))) {
    $k = $out[$pair[0]]
    if ($k.state -eq 'measured' -and $out.ordinary.state -eq 'measured') {   # information only: the whole start beside the ordinary one
      $k.ordinary_median_ms = $out.ordinary.median_ms
      $k.diff_ms = [int64]$k.median_ms - [int64]$out.ordinary.median_ms
    }
    # the director's line (ruling 784): the median of the three writes above 200 ms, or any single write above 500 ms
    if ($k.write_state -eq 'measured' -and $k.write_median_ms -gt $WriteMedianAboveMs) {
      $out.above_limit = $true; $out.above_what += ('{0}: median of the {1} writes {2} ms, over {3} ms' -f $pair[1], $want, $k.write_median_ms, $WriteMedianAboveMs)
    }
    foreach ($st in @($k.runs)) {
      if ($st.counted -and $null -ne $st.write_ms -and $st.write_ms -gt $WriteSingleAboveMs) {
        $out.above_limit = $true; $out.above_what += ('{0}: write of start {1} {2} ms, over {3} ms' -f $pair[1], $st.round, $st.write_ms, $WriteSingleAboveMs)
      }
    }
  }
  $out.seconds = [int][math]::Round($total.Elapsed.TotalSeconds)
  return $out
}
Write-Host '=== special starts (rulings 783, 784): the first start after an update, and a start that finds another zone difference (information only) ==='
$script:SpecialRunner = [ordered]@{ state = $verdict.runner.state; control_cold_median_ms = $verdict.runner.control_cold_median_ms }
$script:SpecialZone = $null
try { $R.special_starts = Measure-SpecialStarts }
catch {
  $R.special_starts = [ordered]@{ ruling = 783; line_ruling = 784; label = "the runner's disk, not a mosque's"; runs_per_kind = $SpecialRuns
    write_median_above_ms = $WriteMedianAboveMs; write_single_above_ms = $WriteSingleAboveMs; runner = $script:SpecialRunner; zone = $script:SpecialZone
    error = ('{0}' -f $_.Exception.Message); above_limit = $false; above_what = @(); affects_verdict = $false; seconds = $null; stopped = $null; ordinary = $null; old_file = $null; zone_changed = $null }
  Write-Host ("special starts failed: {0}" -f $_.Exception.Message)
}

$R | ConvertTo-Json -Depth 10 | Out-File -Encoding utf8 (Join-Path $OutDir 'coldstart.json')
$md = @('### Cold first paint (windows-2022, staged app, outside measurement, ms)', '', '| leg | cold runs (sorted) | median | max | warm control (sorted) | purge proven |', '|---|---|---|---|---|---|')
foreach ($k in $R.legs.Keys) {
  $l = $R.legs[$k]
  $pp = if ($g.legs.Contains($k)) { "$($g.legs[$k].purge_proven)" } else { 'n/a (capped legs are reported, not gated)' }
  $md += "| $k | $($l.cold_ms_outside_sorted -join ', ') | $($l.cold_median_ms) | $($l.cold_max_ms) | $($l.warm_ms_outside_sorted -join ', ') | $pp |"
}
$md += ''
if ($R.splash.measured) {
  $md += '| cold splash pair | order | launcher (ms) | control (ms) | delta (ms) | launcher entry / window / painted (ms) |'
  $md += '|---|---|---|---|---|---|'
  foreach ($pr in @($R.splash.pairs)) {
    $c = $pr.control; $l = $pr.launcher
    $cm = if ($c) { $c.first_paint_ms_outside } else { 'no control' }
    $d = ''; if ($c -and $null -ne $l.first_paint_ms_outside -and $null -ne $c.first_paint_ms_outside) { $d = [int]$l.first_paint_ms_outside - [int]$c.first_paint_ms_outside }
    $md += "| $($pr.index) | $($pr.order) | $($l.first_paint_ms_outside) | $cm | $d | $($l.main_entry_ms) / $($l.window_created_ms) / $($l.splash_painted_ms) |"
  }
}
$md += ''
$md += "**$($verdict.line)**"
$md += ''
$md += "Cold app gate: **$($g.state)** (median of the proven uncapped legs = $($g.uncapped_cold_median_ms) ms, limit $GateMs ms; cold max reported = $($g.uncapped_cold_max_ms) ms; legs with a proven purge: $(@($g.gated_legs) -join ', '))."
$md += "Warm app gate: **$($gw.state)** (worst warm median = $($gw.worst_warm_median_ms) ms, limit $WarmGateMs ms)."
$md += Get-SpecialMdLineSafe $R.special_starts   # ruling 783, beside the cold app gate
$md += "Launcher splash ALARM (ruling 40: median over $($gs.pair_count) cold pairs of launcher - control <= $SplashMedianAlarmMs ms): **$($gs.state)**" + $(if ($gs.Contains('launcher_cold_max_ms')) { " (median difference $($gs.median_delta_ms) ms, slowest pair $($gs.max_delta_ms) ms; absolute cold, reported not gated: launcher median $($gs.launcher_cold_median_ms) / max $($gs.launcher_cold_max_ms) ms, control median $($gs.control_cold_median_ms) / max $($gs.control_cold_max_ms) ms)." } else { " ($($gs.reason))." })
$md += "Warm launcher splash gate (slowest warm run <= $WarmSplashGateMs ms): **$($gsw.state)**" + $(if ($gsw.Contains('warm_max_ms')) { " (slowest $($gsw.warm_max_ms) ms, runs $(@($gsw.warm_runs_ms) -join ', '))." } else { " ($($gsw.reason))." })
if ($gp.Contains('launcher_cold_max_ms')) {
  $md += "Launcher phase gate (ruling 55: cold median of launcher - control, wWinMain entry to first paint, <= $PhaseGateMs ms; warm launcher slowest run <= $PhaseGateMs ms): **$($gp.state)** (cold median difference $($gp.cold_median_diff_ms) ms over $($gp.cold_pairs_complete) pairs, slowest pair $($gp.cold_max_diff_ms) ms; absolute cold, reported not gated: launcher median $($gp.launcher_cold_median_ms) / max $($gp.launcher_cold_max_ms) ms, control median $($gp.control_cold_median_ms) / max $($gp.control_cold_max_ms) ms; warm launcher slowest $($gp.warm_max_ms) ms; launcher entry to window $($gp.launcher_entry_to_window_median_ms) ms, window to paint $($gp.launcher_window_to_paint_median_ms) ms)."
} else { $md += "Launcher phase gate (ruling 55, cold differential <= $PhaseGateMs ms, warm <= $PhaseGateMs ms): **$($gp.state)** ($($gp.reason))." }
if ($gl.Contains('size_bytes')) {
  $md += "Launcher static gate (ruling 39): **$($gl.state)** - launcher.exe is $($gl.size_bytes) bytes (baseline $(if ($gl.size_baseline_bytes) { $gl.size_baseline_bytes } else { 'NOT SET' }), cap $(if ($null -ne $gl.size_limit_bytes) { $gl.size_limit_bytes } else { 'none' })); load-time imports: $(@($gl.imports) -join ', ')$(if ($gl.reason) { '; ' + $gl.reason })."
} else { $md += "Launcher static gate (ruling 39): **$($gl.state)** ($($gl.reason))." }
if ($gs.Contains('purge_proven') -and -not $gs.purge_proven) {
  $md += ''; $md += '**The file-cache purge was NOT proven for the splash runs: the cold splash figures above are not verified cold, and no splash gate can pass.** Why:'
  foreach ($w in @($gs.not_proven_because)) { $md += "- $w" }
}
$md += "Defender real-time protection: $($def.realtime_protection); legs distinguishable: $distinguishable."
if ($g.state -eq 'cold_not_achieved') {
  $md += ''; $md += '**Cold not achieved: this is not a pass.** Why:'
  foreach ($k in $UncappedLegs) { foreach ($w in @($g.legs[$k].not_proven_because)) { $md += "- $k - $w" } }
}
$md -join "`n" | Out-File -Encoding utf8 (Join-Path $OutDir 'coldstart.md')
if ($env:GITHUB_STEP_SUMMARY) { $md -join "`n" | Out-File -Append -Encoding utf8 $env:GITHUB_STEP_SUMMARY }
Write-Host ($md -join "`n")
Write-GateResult $g $gw $gs $gp $gl $gsw
Write-VerdictFile $verdict $OutDir
Write-StartVerdict $verdict
Show-SpecialStarts $R.special_starts   # ruling 783: after the verdict, which they never touch
exit 0
