# Self-test of tools/ci/coldstart.ps1 (measurement path, JSON, markdown, gate states). Runs anywhere PowerShell runs: the Windows
# platform layer is replaced by coldstart-stub.ps1. CI runs it under pwsh 7 (linux job) and under Windows PowerShell 5.1 (windows job).
#   pwsh -NoProfile -File tools/ci/test/coldstart.tests.ps1
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$cs = Join-Path $here '..\coldstart.ps1'
$stub = Join-Path $here 'coldstart-stub.ps1'
$tmp = Join-Path ([IO.Path]::GetTempPath()) ('coldstart-test-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Force -Path $tmp
# a staged tree: launcher.exe at the root, app\mithnah.exe
$stage = Join-Path $tmp 'stage'
$app = Join-Path $stage 'app'
$null = New-Item -ItemType Directory -Force -Path $app
'x' | Out-File (Join-Path $app 'mithnah.exe')
'x' | Out-File (Join-Path $stage 'launcher.exe')
# the control program: outside the staged tree, as in CI (ci-control\splash_control.exe)
$ctlDir = Join-Path $tmp 'ci-control'
$null = New-Item -ItemType Directory -Force -Path $ctlDir
$ctlExe = Join-Path $ctlDir 'splash_control.exe'
'x' | Out-File $ctlExe
$env:RUNNER_TEMP = $tmp
$env:GITHUB_STEP_SUMMARY = ''
# the verdict file takes sha / run / attempt / job from the environment; CI sets real ones, so the test pins its own and puts the real ones back at the end
$savedEnv = @{}
foreach ($k in @('GITHUB_SHA', 'GITHUB_RUN_ID', 'GITHUB_RUN_ATTEMPT', 'GITHUB_JOB')) { $savedEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
$env:GITHUB_SHA = 'feedface00'; $env:GITHUB_RUN_ID = '4242'; $env:GITHUB_RUN_ATTEMPT = '3'; $env:GITHUB_JOB = 'windows'
$fails = 0
$script:longLines = @()
function Assert([bool]$ok, [string]$what) {
  if ($ok) { Write-Host "  ok   $what" } else { Write-Host "  FAIL $what"; $script:fails++ }
}
function Measure-Scenario([string]$name, [bool]$RequireSplash = $false, [bool]$RequirePhases = $false, [bool]$NoControl = $false, [hashtable]$More = @{}, [hashtable]$GateMore = @{}) {
  $env:COLDSTART_STUB_SCENARIO = $name
  $out = Join-Path $tmp ($name -replace ',', '+')
  if ($RequireSplash) { $out += '-rs' }
  foreach ($k in $GateMore.Keys) { $out += ('-g' + $k) }
  if ($RequirePhases) { $out += '-rp' }
  if ($NoControl) { $out += '-noctl' }
  $extra = @{}
  foreach ($k in $More.Keys) { $extra[$k] = $More[$k]; $out += ('-' + $k + $More[$k]) }
  if ($RequireSplash) { $extra['RequireSplash'] = $true }
  if ($RequirePhases) { $extra['RequireLauncherPhases'] = $true }
  if (-not $NoControl) { $extra['ControlExe'] = $ctlExe }
  $log = & $cs -AppDir $app -OutDir $out -StubScript $stub -SettleMs 0 @extra *>&1 | Out-String
  $mexit = $LASTEXITCODE
  $json = Get-Content (Join-Path $out 'coldstart.json') -Raw | ConvertFrom-Json
  try { $gl = & $cs -Gate -OutDir $out @GateMore *>&1 | Out-String } catch { $gl = 'EXCEPTION: ' + $_.Exception.Message; $global:LASTEXITCODE = 99 }
  foreach ($ln in ($gl -split "`r?`n")) { if (($ln.StartsWith('::') -and $ln.Length -gt 118) -or (-not $ln.StartsWith('::') -and $ln.Length -gt 104)) { $script:longLines += ,$ln } }
  $gexit = $LASTEXITCODE
  $verdict = Get-Content (Join-Path $out 'start-gates-verdict.json') -Raw -ErrorAction SilentlyContinue | ConvertFrom-Json
  return [pscustomobject]@{ name = $name; out = $out; log = $log; mexit = $mexit; json = $json; gateLog = $gl; gateExit = $gexit; verdict = $verdict }
}

Write-Host "PowerShell $($PSVersionTable.PSVersion)"

Write-Host "scenario pass (purge proven, cold 3.5 s <= 10 s, warm 0.6 s <= 1 s, 20 pairs +200 ms (alarm above 1000), warm splash 60 ms <= 100, entry to paint cold 90 ms (control 90: difference 0 <= 100) / warm 40 ms <= 100, launcher 460,800 bytes with allowed imports)"
$r = Measure-Scenario 'pass'
Assert ($r.mexit -eq 0) 'measurement exits 0'
Assert ($r.json.gate.state -eq 'pass') 'cold gate.state = pass'
Assert ($r.json.gate_warm.state -eq 'pass') 'warm gate.state = pass'
Assert ($r.json.gate_splash.state -eq 'pass') 'splash (differential) gate.state = pass'
Assert ($r.json.gate_phase.state -eq 'pass') 'phase gate.state = pass'
Assert ($r.json.gate_splash_warm.state -eq 'pass') 'warm splash gate.state = pass'
Assert ($r.json.gate_launcher.state -eq 'pass') 'launcher static gate.state = pass'
Assert (@($r.json.legs.'noexcl-uncapped'.runs).Count -eq 5) '5 cold runs in the leg (the loop that crashed in CI run 48868597018)'
Assert (@($r.json.legs.'noexcl-uncapped'.warm_controls).Count -eq 3) '3 warm controls'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'COLD APP GATE: PASS' -and $r.gateLog -match 'WARM APP GATE: PASS' -and $r.gateLog -match 'SPLASH ALARM: PASS' -and $r.gateLog -match 'WARM SPLASH GATE: PASS' -and $r.gateLog -match 'LAUNCHER STATIC GATE: PASS' -and $r.gateLog -match 'PHASE GATE: PASS') '-Gate exits 0 and prints every PASS line'
Assert (Test-Path (Join-Path $r.out 'coldstart.md')) 'coldstart.md written'
Assert (($r.json.splash.method) -match 'stub') 'splash method recorded'
Assert (@($r.json.splash.pairs).Count -eq 20) '20 splash pairs (rulings 40, 575)'
Assert (@($r.json.splash.pairs | Where-Object { $_.launcher -and $_.control }).Count -eq 20) 'every pair has a cold launcher run and a cold control run'
Assert (@($r.json.splash.pairs | ForEach-Object { $_.control.cache_purge.purge_standby_status } | Where-Object { $_ -eq 0 }).Count -eq 20) 'each control run has its own purge record (purge before each run)'
Assert (@($r.json.splash.control_warm_controls).Count -eq 3) '3 warm control-program references'
Assert ($r.gateLog -match 'reported, not gated' -and $r.gateLog -match 'launcher cold median \d+ / max \d+ ms, control cold median \d+ / max \d+ ms') 'the absolute cold figures are printed, not gated'
Assert ((@([regex]::Matches($r.gateLog, '  pair \d+ \((launcher|control)-first\): launcher \d+ ms, control \d+ ms, difference 200 ms')).Count) -eq 20) 'EVERY one of the 20 pairs is printed with its order and difference'
Assert ($r.json.gate_splash.median_delta_ms -eq 200 -and $r.json.gate_splash.pair_count -eq 20 -and $r.json.gate_splash.limit_ms -eq 1000) 'median +200 over 20 pairs, alarm limit 1000 recorded'
Assert ($r.json.gate_phase.cold_median_diff_ms -eq 0 -and $r.json.gate_phase.cold_pairs_complete -eq 20 -and $r.json.gate_phase.launcher_cold_max_ms -eq 90 -and $r.json.gate_phase.control_cold_max_ms -eq 90 -and $r.json.gate_phase.warm_max_ms -eq 40) 'the phase gate saw 20 complete cold pairs (difference 0, absolute 90 ms each side) and the warm runs (40 ms)'
Assert ($r.gateLog -match 'PHASES \(reported, not gated\)' -and $r.gateLog -match 'cold launcher median 90 / max 90 ms, cold control median 90 / max 90 ms') 'the absolute cold phase numbers are printed'
Assert ($r.json.gate_splash_warm.warm_max_ms -eq 60) 'the warm splash gate saw the slowest warm run (60 ms)'
Assert ($r.json.launcher_static.size_bytes -eq 460800 -and $r.json.gate_launcher.size_limit_bytes -eq 576000) 'launcher.exe 460,800 bytes, cap 576,000 (baseline + 25%)'
Assert ($r.gateLog -match 'LAUNCHER SIZE: launcher.exe is 460800 bytes' -and $r.gateLog -match 'LAUNCHER IMPORTS \(load-time\): advapi32.dll, gdi32.dll, kernel32.dll, msvcrt.dll, user32.dll') 'size and imports printed on every run'
Assert ($r.json.gate_splash.max_delta_ms -eq 200) 'slowest pair delta recorded (+200 ms)'
$md = Get-Content (Join-Path $r.out 'coldstart.md') -Raw
Assert ($md -match 'cold splash pair' -and $md -match 'Launcher phase gate' -and $md -match 'Launcher static gate' -and $md -match 'Warm launcher splash gate') 'markdown has the pair table and the phase gate line'

Write-Host "launch order alternates (launcher first in odd pairs, control first in even pairs)"
$ol = Join-Path $tmp 'order.log'
$env:COLDSTART_STUB_ORDERLOG = $ol
$r = Measure-Scenario 'pass'
$env:COLDSTART_STUB_ORDERLOG = ''
$seq = @(Get-Content $ol | Where-Object { $_ -match 'cold' }) -join ' '
Assert ($seq -eq 'splash-cold1 ctl-cold1 ctl-cold2 splash-cold2 splash-cold3 ctl-cold3 ctl-cold4 splash-cold4 splash-cold5 ctl-cold5 ctl-cold6 splash-cold6 splash-cold7 ctl-cold7 ctl-cold8 splash-cold8 splash-cold9 ctl-cold9 ctl-cold10 splash-cold10 splash-cold11 ctl-cold11 ctl-cold12 splash-cold12 splash-cold13 ctl-cold13 ctl-cold14 splash-cold14 splash-cold15 ctl-cold15 ctl-cold16 splash-cold16 splash-cold17 ctl-cold17 ctl-cold18 splash-cold18 splash-cold19 ctl-cold19 ctl-cold20 splash-cold20') ("cold launches in the order: $seq")
Assert ((@($r.json.splash.pairs | ForEach-Object { $_.order }) -join ',') -eq ((1..20 | ForEach-Object { if ($_ % 2) { 'launcher-first' } else { 'control-first' } }) -join ',')) 'pair orders recorded (odd pairs launcher first, even pairs control first)'

Write-Host "special starts (rulings 783, 784): the 1.0.2 time file and the changed zone difference, beside the ordinary start, after the gates' own measurements"
$sp = $r.json.special_starts   # $r is still the 'pass' run of the alternation test
$flat = ($r.gateLog -replace '\s+', ' ')
$flatM = ($r.log -replace '\s+', ' ')
Assert ($sp.ruling -eq 783 -and $sp.line_ruling -eq 784 -and $sp.runs_per_kind -eq 3 -and $sp.affects_verdict -eq $false -and $sp.write_median_above_ms -eq 200 -and $sp.write_single_above_ms -eq 500) 'special_starts is in coldstart.json: rulings 783 and 784, 3 starts per kind, no effect on the verdict, the lines 200 and 500 ms'
Assert ($sp.ordinary.state -eq 'measured' -and $sp.old_file.state -eq 'measured' -and $sp.zone_changed.state -eq 'measured') 'all three kinds measured when every start showed its write'
Assert ($sp.ordinary.median_ms -eq 3500 -and $sp.old_file.median_ms -eq 3540 -and $sp.zone_changed.median_ms -eq 3560 -and $sp.old_file.diff_ms -eq 40 -and $sp.zone_changed.diff_ms -eq 60) 'whole-start medians 3500 / 3540 / 3560 ms, differences to the ordinary start +40 and +60 ms (information only)'
Assert (@($sp.old_file.runs).Count -eq 3 -and @($sp.old_file.runs | Where-Object { $_.counted -and $_.wrote }).Count -eq 3 -and @($sp.ordinary.runs | Where-Object { $_.counted -and -not $_.wrote }).Count -eq 3) 'three starts of each kind; the file had changed at the first frame in every 1.0.2 start and in no ordinary start'
Assert ($sp.old_file.min_ms -eq 3540 -and $sp.old_file.max_ms -eq 3540 -and @($sp.old_file.ms_sorted).Count -eq 3) 'min, max and the sorted values are in the record'
Assert ($sp.old_file.write_state -eq 'measured' -and (@($sp.old_file.write_ms_by_start) -join ',') -eq '20,20,20' -and $sp.old_file.write_median_ms -eq 20 -and $sp.zone_changed.write_median_ms -eq 20 -and @($sp.old_file.runs)[0].write_ms -eq 20) 'the write numbers are in the record: per start and as a median (ruling 784)'
Assert ($sp.ordinary.writes_logged -eq 0 -and $sp.ordinary.write_state -eq 'not_exercised') 'the ordinary kind has no write line'
Assert ($flat -match "SPECIAL STARTS: 1.0.2 time file: write 20, 20, 20 ms, median 20 ms \(the runner's disk, not a mosque's; runner quiet, control cold median 90 ms\)" -and $flat -match "SPECIAL STARTS: changed zone difference: write 20, 20, 20 ms, median 20 ms") '-Gate prints the three writes and their median per kind, labelled as the runner'"'"'s disk, with the runner'"'"'s state'
Assert ($flat -match "SPECIAL STARTS: 1.0.2 time file: whole start median 3540 ms \(ordinary 3500 ms, \+40 ms\), min 3540, max 3540, information only; runner quiet" -and $flat -match "SPECIAL STARTS: changed zone difference: whole start median 3560 ms \(ordinary 3500 ms, \+60 ms\)") 'the whole-start difference is beside it, marked information only, with the runner state'
Assert ($flat -match 'SPECIAL STARTS: ordinary start: no write logged; whole start median 3500 ms \(min 3500, max 3500\), 3 starts' -and $flatM -match 'SPECIAL STARTS: 1.0.2 time file: write 20, 20, 20 ms' -and $flat -notmatch 'ABOVE THE LINE') 'the ordinary line is printed, the measuring step prints them too, and nothing says ABOVE'
Assert ($flat -match 'no limit, not part of the START GATES verdict') 'the lines say that there is no limit and that they are not part of the verdict'
Assert (-not ($flat -match 'ABOVE 500 ms') -and -not ($flat -match 'ruling 783 asks')) 'nothing says ABOVE on the whole-start figure any more'
$mdp = Get-Content (Join-Path $r.out 'coldstart.md') -Raw
Assert ($mdp -match 'Special starts \(the runner' -and $mdp -match '1.0.2 time file: write 20, 20, 20 ms, median 20 ms; whole start median 3540 ms \(\+40 ms to the ordinary start, information only\)' -and $mdp -match 'runner quiet, control cold median 90 ms') 'coldstart.md has the special-starts line'
Assert (-not ($r.verdict.PSObject.Properties.Name -contains 'special_starts') -and $r.verdict.result -eq 'pass' -and $r.verdict.measured -eq $true -and @($r.verdict.gates.PSObject.Properties).Count -eq 6) 'the verdict file is as it was: six gates, no special starts in it'
Assert ($sp.zone.requested -eq 'Pakistan Standard Time' -and $sp.zone.set -eq $true -and $sp.zone.restored -eq $true -and $sp.zone.before -eq 'UTC') 'the zone record: UTC before, Pakistan Standard Time set, put back'
$al = Join-Path $tmp 'args.log'
$zl = Join-Path $tmp 'zone.log'
$fl = Join-Path $tmp 'files.log'
$env:COLDSTART_STUB_ARGSLOG = $al; $env:COLDSTART_STUB_ZONELOG = $zl; $env:COLDSTART_STUB_FILESLOG = $fl
$ra = Measure-Scenario 'pass'
$env:COLDSTART_STUB_ARGSLOG = ''; $env:COLDSTART_STUB_ZONELOG = ''; $env:COLDSTART_STUB_FILESLOG = ''
$starts = @(Get-Content $al)
$firstSpecial = -1; for ($ix = 0; $ix -lt $starts.Count; $ix++) { if ($starts[$ix] -match 'special-(old_file|zone_changed|ordinary)-cold') { $firstSpecial = $ix; break } }
Assert ($starts.Count -gt 0 -and $firstSpecial -gt 0 -and @($starts[0..($firstSpecial - 1)] | Where-Object { $_ -match 'special-(old_file|zone_changed|ordinary)-cold' -or $_ -match '--data-dir' }).Count -eq 0) 'the starts of the gates come first and carry no --data-dir: nothing of theirs moves'
Assert (@($starts[$firstSpecial..($starts.Count - 1)] | Where-Object { $_ -notmatch 'special-(old_file|zone_changed|ordinary)-cold' -or $_ -notmatch '--data-dir "' }).Count -eq 0 -and ($starts.Count - $firstSpecial) -eq 9) 'the 9 special starts come after them, every one with a data folder of its own'
$round1 = @($starts[$firstSpecial..($firstSpecial + 2)] | ForEach-Object { [regex]::Match($_, 'special-(\w+)-cold1').Groups[1].Value })
$round2 = @($starts[($firstSpecial + 3)..($firstSpecial + 5)] | ForEach-Object { [regex]::Match($_, 'special-(\w+)-cold2').Groups[1].Value })
Assert (($round1 -join ',') -eq 'old_file,zone_changed,ordinary' -and ($round2 -join ',') -eq 'zone_changed,ordinary,old_file') 'round 1 starts with the 1.0.2 file (it gives the runner'"'"'s zone difference), round 2 turns the order'
Assert ((@(Get-Content $zl) -join ',') -eq 'set Pakistan Standard Time,set UTC') 'the zone is set to Pakistan Standard Time once and put back to UTC once, after the gates'' own launches'
Assert (@(Get-Content $fl).Count -eq 9 -and @(Get-Content $fl | Where-Object { $_ -ne 'json=True verdict=True special_in_json=False' }).Count -eq 0) 'at every special start coldstart.json and the verdict file are already on disk, without special_starts (review N4)'
Assert ((Get-Content (Join-Path $ra.out 'coldstart.json') -Raw) -match 'special_starts') 'and the record written afterwards has them'

Write-Host "B1 (review): the build-time rule of the app, and the zone that gets round it"
$r = Measure-Scenario 'pass' -More @{ SpecialZoneId = '' }
Assert ($r.json.special_starts.old_file.state -eq 'not_exercised' -and $r.json.special_starts.zone_changed.state -eq 'not_exercised' -and $r.json.special_starts.ordinary.state -eq 'not_exercised') 'without the zone change the runner is on UTC, the wall is before the build, the app writes nothing: every kind NOT EXERCISED'
Assert ($r.json.special_starts.old_file.write_state -eq 'not_exercised' -and $r.mexit -eq 0 -and $r.gateExit -eq 0 -and $r.verdict.result -eq 'pass') '... and no number, no failure'
$r = Measure-Scenario 'pass' -More @{ SpecialZoneId = 'Arabic Standard Time' }
Assert ($r.json.special_starts.old_file.state -eq 'measured' -and $r.json.special_starts.old_file.runs[0].zone_diff_ms_at_first_frame -eq 0) 'in Baghdad'"'"'s own zone the difference is 0 and the file is written too'
$env:COLDSTART_STUB_ZONELOG = $zl; Remove-Item $zl -ErrorAction SilentlyContinue
$r = Measure-Scenario 'special-zone-set-fails'
$env:COLDSTART_STUB_ZONELOG = ''
$flat = ($r.gateLog -replace '\s+', ' ')
Assert ($r.json.special_starts.error -match 'the Windows time zone could not be set to Pakistan Standard Time: stub: Set-TimeZone was refused' -and $flat -match 'SPECIAL STARTS: NOT MEASURED - the extra starts failed: the Windows time zone could not be set') 'a zone that cannot be set: NOT MEASURED with the reason'
Assert ($r.mexit -eq 0 -and $r.gateExit -eq 0 -and $r.verdict.result -eq 'pass' -and $r.verdict.measured -eq $true) '... and the verdict is as it was'
$r = Measure-Scenario 'special-zone-restore-fails'
$flat = ($r.gateLog -replace '\s+', ' ')
Assert ($r.json.special_starts.zone.restored -eq $false -and $r.json.special_starts.old_file.state -eq 'measured' -and $flat -match 'SPECIAL STARTS: THE WINDOWS TIME ZONE WAS NOT PUT BACK \(it was UTC, it may still be Pakistan Standard Time\)' -and ($r.log -replace '\s+', ' ') -match '::error title=special starts::the Windows time zone was NOT restored') 'a zone that cannot be put back is said loudly, in the record, the log and an ::error line; the starts keep their numbers'
Assert ($r.mexit -eq 0 -and $r.gateExit -eq 0 -and $r.verdict.result -eq 'pass') '... and it changes no verdict'
$r = Measure-Scenario 'special-nomark'
Assert ($r.json.special_starts.zone_changed.state -eq 'not_exercised' -and $r.json.special_starts.old_file.state -eq 'measured' -and ($r.gateLog -replace '\s+', ' ') -match 'was not replaced by the runner.s when the first frame was seen') 'a changed difference that only got a mark and kept its value is not the write (review N5)'

Write-Host "scenario special-slow (both writes cost 700 ms over the ordinary start): the whole start is information only, nothing says ABOVE on it"
$r = Measure-Scenario 'special-slow'
$flat = ($r.gateLog -replace '\s+', ' ')
Assert ($r.json.special_starts.above_limit -eq $false -and $r.json.special_starts.old_file.diff_ms -eq 700 -and $r.json.special_starts.zone_changed.diff_ms -eq 700) '+700 ms on the whole start: recorded, above_limit stays false'
Assert ($flat -match 'whole start median 4200 ms \(ordinary 3500 ms, \+700 ms\)' -and $flat -notmatch 'ABOVE THE LINE') 'it is printed beside the writes and nothing says ABOVE'
Assert ($r.mexit -eq 0 -and $r.gateExit -eq 0 -and $r.verdict.result -eq 'pass' -and $r.verdict.measured -eq $true) 'and the verdict is the same'

Write-Host "ruling 784: the line is the write, from the app's log: the median of the three above 200 ms, or one above 500 ms"
$r = Measure-Scenario 'special-wslow'
$flat = ($r.gateLog -replace '\s+', ' ')
Assert ($r.json.special_starts.above_limit -eq $true -and $r.json.special_starts.old_file.write_median_ms -eq 250 -and @($r.json.special_starts.above_what).Count -eq 2) 'writes of 250 ms: the median is above 200 ms for both kinds'
Assert ($flat -match 'ABOVE THE LINE OF RULING 784 \(1.0.2 time file: median of the 3 writes 250 ms, over 200 ms; changed zone difference: median of the 3 writes 250 ms, over 200 ms\): repeat once on a quiet runner; if it repeats, the director \[runner quiet, control cold median 90 ms; the runner.s disk, not a mosque.s\]' -and $flat -match '::warning title=special starts::above the line of ruling 784') 'the line for the director is printed, with the runner state and the label'
Assert ($r.mexit -eq 0 -and $r.gateExit -eq 0 -and $r.verdict.result -eq 'pass' -and $r.gateLog -match 'START GATES: MEASURED, PASS') 'no failure and no effect on the gates'
Assert ((Get-Content (Join-Path $r.out 'coldstart.md') -Raw) -match 'ABOVE THE LINE OF RULING 784') 'coldstart.md says it too'
$r = Measure-Scenario 'special-wspike'
$flat = ($r.gateLog -replace '\s+', ' ')
Assert ($r.json.special_starts.old_file.write_median_ms -eq 20 -and $r.json.special_starts.above_limit -eq $true -and @($r.json.special_starts.above_what).Count -eq 1) 'one write of 600 ms with a median of 20 ms: above the line by the single reading'
Assert ($flat -match 'ABOVE THE LINE OF RULING 784 \(1.0.2 time file: write of start 2 600 ms, over 500 ms\)' -and $flat -match 'write 20, 600, 20 ms, median 20 ms') 'and the three numbers and the median are printed'
$r = Measure-Scenario 'special-nowritelog'
$flat = ($r.gateLog -replace '\s+', ' ')
Assert ($r.json.special_starts.old_file.state -eq 'measured' -and $r.json.special_starts.old_file.write_state -eq 'not_measured' -and $null -eq $r.json.special_starts.old_file.write_median_ms -and $r.json.special_starts.above_limit -eq $false) 'no write line (a build without the timing): the write is not_measured, no number, no ABOVE'
Assert ($flat -match 'SPECIAL STARTS: 1.0.2 time file: write NOT MEASURED - start 1: no write line in the app log' -and $flat -match 'whole start median 3540 ms') 'NOT MEASURED with the reason for that start; the whole start is still there, information only'
$r = Measure-Scenario 'special-writefailed'
Assert ($r.json.special_starts.old_file.write_state -eq 'not_measured' -and ($r.gateLog -replace '\s+', ' ') -match 'write NOT MEASURED - start 1: the write failed \(reason storage.no_space\)') 'a failed write: NOT MEASURED, with the reason from the log'
$r = Measure-Scenario 'special-writetwice'
Assert ($r.json.special_starts.old_file.write_state -eq 'not_measured' -and ($r.gateLog -replace '\s+', ' ') -match 'start 1: 2 write lines in the app log, one expected') 'more than one line: NOT MEASURED'
$r = Measure-Scenario 'special-ordinary-logs'
Assert ($r.json.special_starts.ordinary.state -eq 'not_exercised' -and ($r.gateLog -replace '\s+', ' ') -match 'SPECIAL STARTS: ordinary start: NOT EXERCISED - 0 of 3 starts counted \(an ordinary start logged a write \(1 line') 'an ordinary start that logs a write is said so, and is not counted as ordinary'
Assert ($r.json.special_starts.old_file.write_state -eq 'measured' -and $null -eq $r.json.special_starts.old_file.diff_ms) 'the write numbers of the other kinds stand; they have no ordinary start to be compared with'
$r = Measure-Scenario 'special-wlog-elsewhere'
Assert ($r.json.special_starts.old_file.write_state -eq 'not_measured' -and ($r.gateLog -replace '\s+', ' ') -match 'start 1: no write line in the app log') 'a line in another start'"'"'s folder is not this start'"'"'s number: each start is read from its own data folder only'

Write-Host "review N6: a start whose purge was not proved is said so"
$r = Measure-Scenario 'noshrink'
$flat = ($r.gateLog -replace '\s+', ' ')
Assert ($r.json.special_starts.old_file.not_proved_cold -eq 3 -and @($r.json.special_starts.old_file.runs)[0].purge_proven -eq $false -and $flat -match 'SPECIAL STARTS: 1.0.2 time file: 3 of 3 starts NOT PROVED COLD \(standby did not shrink') 'the purge proof is judged as the gates judge it, and printed per kind'
$r = Measure-Scenario 'pass'
Assert ($r.json.special_starts.old_file.not_proved_cold -eq 0 -and ($r.gateLog -replace '\s+', ' ') -notmatch 'NOT PROVED COLD') 'a proved purge says nothing'

Write-Host "review N3: a malformed special_starts record cannot fail -Gate"
$bad = Join-Path $tmp 'badrecord'
Copy-Item -Recurse $r.out $bad
$jb = Get-Content (Join-Path $bad 'coldstart.json') -Raw | ConvertFrom-Json
$jb.special_starts.old_file.diff_ms = 'abc'
$jb | ConvertTo-Json -Depth 12 | Out-File -Encoding utf8 (Join-Path $bad 'coldstart.json')
$gl = & $cs -Gate -OutDir $bad *>&1 | Out-String
Assert ($LASTEXITCODE -eq 0 -and ($gl -replace '\s+', ' ') -match 'SPECIAL STARTS: NOT SHOWN - the record cannot be read' -and $gl -match 'START GATES: MEASURED, PASS') 'a record that cannot be read is said so; -Gate exits 0 and judges the gates as before'

Write-Host "scenario special-nowrite (the app does not rewrite the 1.0.2 file): NOT EXERCISED, never a number that pretends"
$r = Measure-Scenario 'special-nowrite'
$flat = ($r.gateLog -replace '\s+', ' ')
Assert ($r.json.special_starts.old_file.state -eq 'not_exercised' -and $null -eq $r.json.special_starts.old_file.median_ms -and $null -eq $r.json.special_starts.old_file.diff_ms) '1.0.2 time file: not_exercised, no median, no difference'
Assert ($flat -match 'SPECIAL STARTS: 1.0.2 time file: NOT EXERCISED - 0 of 3 starts counted \(the file was not in the new form' -and $flat -notmatch 'SPECIAL STARTS: 1.0.2 time file: whole start median') 'the line says NOT EXERCISED and why, and prints no median'
Assert ($r.json.special_starts.zone_changed.state -eq 'not_exercised' -and $r.json.special_starts.ordinary.state -eq 'not_exercised' -and $flat -match 'changed zone difference: NOT EXERCISED - 0 of 3 starts counted \(no zone difference of the runner yet') 'without the runner'"'"'s zone difference the other two have nothing to compare with: NOT EXERCISED too'
Assert ($flat -notmatch 'ABOVE THE LINE' -and $r.mexit -eq 0 -and $r.gateExit -eq 0 -and $r.verdict.result -eq 'pass') 'no ABOVE line, no failure, the verdict is as it was'

Write-Host "scenario special-nozone (a changed zone difference is not replaced): only that kind is NOT EXERCISED"
$r = Measure-Scenario 'special-nozone'
Assert ($r.json.special_starts.old_file.state -eq 'measured' -and $r.json.special_starts.ordinary.state -eq 'measured' -and $r.json.special_starts.zone_changed.state -eq 'not_exercised') '1.0.2 file and ordinary measured, the changed zone difference not exercised'
Assert (($r.gateLog -replace '\s+', ' ') -match 'changed zone difference: NOT EXERCISED - 0 of 3 starts counted \(the stored zone difference was not replaced by the runner.s when the first frame was seen') 'and says that the write did not happen'

Write-Host "scenario special-nopaint (the app does not start in the extra runs): the section ends at the first start, no number, no failure"
$env:COLDSTART_STUB_ARGSLOG = $al
Remove-Item $al -ErrorAction SilentlyContinue
$r = Measure-Scenario 'special-nopaint'
$env:COLDSTART_STUB_ARGSLOG = ''
Assert ($r.json.special_starts.old_file.state -eq 'not_exercised' -and $r.json.special_starts.ordinary.state -eq 'not_exercised' -and ($r.gateLog -replace '\s+', ' ') -match 'the app did not paint') 'every kind NOT EXERCISED, the reason is that the app did not paint'
Assert (@(Get-Content $al | Where-Object { $_ -match 'special-(old_file|zone_changed|ordinary)-cold' }).Count -eq 1 -and $r.json.special_starts.stopped -match 'the app did not paint in special-old_file-cold1') 'the first start that does not paint ends the section: one special start, not nine (a hung app costs its timeout once)'
Assert ($r.mexit -eq 0 -and $r.gateExit -eq 0 -and $r.verdict.result -eq 'pass' -and $r.json.gate.state -eq 'pass') 'the gates and the verdict do not notice'
Assert ($r.json.special_starts.zone.restored -eq $true) 'and the zone was put back all the same'

Write-Host "scenario special-quitonly (the file is converted only by the save on quit, after the first frame): NOT EXERCISED, whatever the file says afterwards"
$r = Measure-Scenario 'special-quitonly'
$q = @($r.json.special_starts.old_file.runs)[0]
Assert ($q.zone_diff_ms_after_quit -eq 7200000 -and $null -eq $q.zone_diff_ms_at_first_frame -and $q.counted -eq $false) 'the file is in the new form after the quit and was not at the first frame: the start does not count'
Assert ($r.json.special_starts.old_file.state -eq 'not_exercised' -and $null -eq $r.json.special_starts.old_file.median_ms -and ($r.gateLog -replace '\s+', ' ') -match 'no write before the frame') 'no number, and the line says that there was no write before the frame'
Assert ($r.mexit -eq 0 -and $r.gateExit -eq 0 -and $r.verdict.result -eq 'pass') 'and no failure'

Write-Host "scenario special-nosnapshot (time.json cannot be read at the first frame), special-gone (deleted only after the first frame)"
$r = Measure-Scenario 'special-nosnapshot'
Assert ($r.json.special_starts.old_file.state -eq 'not_exercised' -and ($r.gateLog -replace '\s+', ' ') -match 'time.json could not be read when the first frame was seen') 'no snapshot: NOT EXERCISED'
$r = Measure-Scenario 'special-gone'
Assert ($r.json.special_starts.old_file.state -eq 'measured' -and $null -eq @($r.json.special_starts.old_file.runs)[0].zone_diff_ms_after_quit) 'a file that is gone after the quit does not change what was seen at the first frame'

Write-Host "scenario special budget (-SpecialBudgetSeconds 0): no start is made, NOT EXERCISED, no failure"
$env:COLDSTART_STUB_ARGSLOG = $al
Remove-Item $al -ErrorAction SilentlyContinue
$r = Measure-Scenario 'pass' -More @{ SpecialBudgetSeconds = 0 }
$env:COLDSTART_STUB_ARGSLOG = ''
Assert (@(Get-Content $al | Where-Object { $_ -match 'special-(old_file|zone_changed|ordinary)-cold' }).Count -eq 0 -and $r.json.special_starts.old_file.state -eq 'not_exercised' -and ($r.gateLog -replace '\s+', ' ') -match 'the time budget of 0 s was used up') 'the budget is checked before every start'
Assert ($r.mexit -eq 0 -and $r.gateExit -eq 0 -and $r.verdict.result -eq 'pass') 'and the verdict is as it was'
Assert ($null -ne $r.json.special_starts.seconds -and ($r.gateLog -replace '\s+', ' ') -match 'SPECIAL STARTS: these starts took \d+ s of the step') 'the seconds the starts took are in the record and printed'

Write-Host "scenario special-ordinary-writes (an ordinary start rewrites the file)"
$r = Measure-Scenario 'special-ordinary-writes'
Assert ($r.json.special_starts.ordinary.state -eq 'not_exercised' -and $r.json.special_starts.old_file.state -eq 'measured' -and $null -eq $r.json.special_starts.old_file.diff_ms) 'an ordinary start that changed the file (its whole text) is not an ordinary start: the other two have no difference'
Assert (($r.gateLog -replace '\s+', ' ') -match 'whole start median 3540 ms \(no ordinary start to compare with\)') 'and the line says so'

Write-Host "scenario special-throws (the extra starts fail outright): printed, recorded, the verdict is not changed, the zone is put back"
$r = Measure-Scenario 'special-throws'
$flat = ($r.gateLog -replace '\s+', ' ')
Assert ($r.mexit -eq 0 -and $r.gateExit -eq 0 -and $r.verdict.result -eq 'pass' -and $r.verdict.measured -eq $true -and $r.gateLog -match 'START GATES: MEASURED, PASS') 'measurement and -Gate exit 0, START GATES: MEASURED, PASS'
Assert ($r.json.special_starts.error -match 'stub: the launch of a special start failed' -and $flat -match 'SPECIAL STARTS: NOT MEASURED - the extra starts failed: stub: the launch' -and $flat -match 'the START GATES verdict is not changed by this') 'the error is in the record and the output says that the verdict is not changed'
Assert ($r.json.special_starts.zone.restored -eq $true) 'the zone was put back although the starts threw'
Assert ($r.json.gate.state -eq 'pass' -and $r.json.gate_warm.state -eq 'pass' -and $r.json.gate_launcher.state -eq 'pass' -and $r.json.gate_splash.state -eq 'pass' -and $r.json.gate_splash_warm.state -eq 'pass' -and $r.json.gate_phase.state -eq 'pass') 'all six gates keep their states'
$r = Measure-Scenario 'pass' -More @{ SpecialRuns = 5 }
Assert ($r.json.special_starts.runs_per_kind -eq 5 -and @($r.json.special_starts.ordinary.runs).Count -eq 5 -and $r.json.special_starts.old_file.median_ms -eq 3540) 'the number of starts per kind is a parameter (5 here)'
$r = Measure-Scenario 'pass' -More @{ SpecialRuns = 0 }
Assert ($r.json.special_starts.error -match 'switched off' -and $r.verdict.result -eq 'pass') '-SpecialRuns 0 switches them off, said in the record'

Write-Host "scenario fail (purge proven, cold median 11.5 s > 10 s)"
$r = Measure-Scenario 'fail'
Assert ($r.mexit -eq 0) 'measurement still exits 0 (the gate step decides)'
Assert ($r.json.gate.state -eq 'fail') 'cold gate.state = fail'
Assert ($r.json.gate_warm.state -eq 'pass') 'warm gate still pass (independent)'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'COLD APP GATE: FAIL') '-Gate exits 1'

Write-Host "scenario maxover (median 3.5 s, one cold run 12 s: the max is REPORTED, not gated)"
$r = Measure-Scenario 'maxover'
Assert ($r.json.gate.state -eq 'pass') 'cold gate.state = pass'
Assert ($r.json.gate.uncapped_cold_max_ms -ge 12000) 'the max (>= 12 s) is in the json'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'max \d+ ms reported') '-Gate exits 0 and prints the max'

Write-Host "scenario warmslow (warm first paint 1.5 s > 1 s)"
$r = Measure-Scenario 'warmslow'
Assert ($r.json.gate_warm.state -eq 'fail') 'warm gate.state = fail'
Assert ($r.json.gate.state -eq 'pass') 'cold gate unaffected'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'WARM APP GATE: FAIL') '-Gate exits 1'

Write-Host "scenario warmnopaint (two of the three warm app runs of each uncapped leg never paint, the third at 290 ms: a crash is not a measurement)"
$r = Measure-Scenario 'warmnopaint'
Assert ($r.json.gate_warm.state -eq 'fail' -and @($r.json.gate_warm.legs_without_a_reading).Count -eq 2) 'warm gate.state = fail, both legs named (the one reading of 290 ms is not enough)'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'WARM APP GATE: FAIL' -and ($r.gateLog -replace '\s+', ' ') -match 'without a reading for every warm run') '-Gate exits 1 and says why'
Assert ($r.json.gate.state -eq 'pass' -and $r.gateLog -match 'START GATES: MEASURED, FAIL - failed: WARM APP') 'the cold gate is independent; the START GATES line says MEASURED, FAIL'
$r = Measure-Scenario 'nz1500s0,warmnopaint'
Assert ($r.json.gate_warm.state -eq 'fail' -and $r.gateExit -eq 1) 'on a noisy runner too: fail, not over_limit_noisy and not a pass'

Write-Host "scenario phase-negspan (the launcher reports splash_painted_ms before main_entry_ms in pair 5: wrong keys, a missing key, never a fast run)"
$r = Measure-Scenario 'phase-negspan'
Assert ($r.json.gate_phase.state -eq 'fail' -and @($r.json.gate_phase.launcher_pairs_without_keys) -contains 5 -and $r.json.gate_phase.cold_pairs_complete -eq 19) 'phase gate.state = fail, pair 5 has no usable keys, 19 of 20 pairs complete'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'PHASE GATE: FAIL - phase keys missing') '-Gate exits 1 and says phase keys are missing'

Write-Host "scenario splash-slow (launcher 1500 ms slower than the control in every pair: the median alarm, limit 1000)"
$r = Measure-Scenario 'splash-slow'
Assert ($r.json.gate_splash.state -eq 'fail') 'splash alarm state = fail'
Assert ($r.json.gate_splash.median_delta_ms -eq 1500 -and $r.json.gate_splash.max_delta_ms -eq 1500) 'median and slowest pair recorded (+1500 ms)'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'SPLASH ALARM: FAIL' -and $r.gateLog -match 'median difference launcher - control is 1500 ms over 20 pairs') '-Gate exits 1 and names the median'
Assert ($r.json.gate_phase.state -eq 'pass') 'the phase gate is independent'

Write-Host "scenario splash-onepair (one noisy pair +5000 ms among nine at +200: the alarm is on the MEDIAN, so it passes; the pair is still printed)"
$r = Measure-Scenario 'splash-onepair'
Assert ($r.json.gate_splash.state -eq 'pass') 'splash alarm state = pass'
Assert ($r.json.gate_splash.median_delta_ms -eq 200 -and $r.json.gate_splash.max_delta_ms -eq 5000) 'median +200 and slowest +5000 both recorded'
Assert ($r.gateLog -match 'pair 4 \(control-first\): launcher \d+ ms, control \d+ ms, difference 5000 ms') 'the noisy pair is printed, not dropped'
Assert ($r.gateExit -eq 0) '-Gate exits 0'

Write-Host "scenario splash-majority (eleven of twenty pairs +1500: the median is above the limit)"
$r = Measure-Scenario 'splash-majority'
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.json.gate_splash.median_delta_ms -eq 1500) 'fail, the median of the twenty differences is 1500 ms'

Write-Host "scenario control-none (the control never paints: the differential cannot be computed, never a pass)"
$r = Measure-Scenario 'control-none'
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.json.gate_splash.pass -eq $false) 'splash gate.state = fail'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'control never painted') '-Gate exits 1 and says why'
Write-Host "no control program at all (-ControlExe not given)"
$r = Measure-Scenario 'pass' $false $false $true
Assert ($r.json.splash.control_measured -eq $false -and $r.json.gate_splash.state -eq 'fail') 'splash gate.state = fail'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'no control program') '-Gate exits 1 and says why'
Assert (@($r.json.splash.pairs).Count -eq 20 -and -not $r.json.splash.pairs[0].control) 'the launcher was still measured, unpaired'
Write-Host "a control exe inside the staged tree is refused"
Copy-Item $ctlExe (Join-Path $stage 'splash_control.exe')
$env:COLDSTART_STUB_SCENARIO = 'pass'
$caught = ''
try { & $cs -AppDir $app -OutDir (Join-Path $tmp 'refuse') -StubScript $stub -SettleMs 0 -ControlExe (Join-Path $stage 'splash_control.exe') *>&1 | Out-Null } catch { $caught = $_.Exception.Message }
Assert ($caught -match 'inside the staged tree') 'refused: it is a measuring tool and must never be staged'
Remove-Item (Join-Path $stage 'splash_control.exe')

Write-Host "scenario method-mismatch (launcher polled, control hook: reported)"
$r = Measure-Scenario 'method-mismatch'
Assert (@($r.json.gate_splash.pairs_with_different_methods).Count -eq 20) 'the pairs that compared different methods are listed'
Assert ($r.gateLog -match 'different measurement methods') 'and the log says so'

Write-Host "scenario phases-none (today's launcher: no main_entry_ms / window_created_ms), without and with -RequireLauncherPhases"
$r = Measure-Scenario 'phases-none'
Assert ($r.json.gate_phase.state -eq 'not_measured') 'phase gate.state = not_measured'
Assert ($r.json.gate_splash.state -eq 'pass') 'the differential gate still works'
Assert ($r.json.gate_splash_warm.state -eq 'pass') 'and so does the warm splash gate'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'PHASE GATE: NOT MEASURED' -and $r.gateLog -notmatch 'PHASE GATE: PASS' -and $r.gateLog -match '::warning title=phase gate') '-Gate exits 0 with a warning, never PASS'
$r = Measure-Scenario 'phases-none' $false $true
Assert ($r.json.gate_phase.state -eq 'fail') 'with -RequireLauncherPhases: fail'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'PHASE GATE: FAIL' -and $r.gateLog -match 'RequireLauncherPhases') '-Gate exits 1 (the requirement is stored in coldstart.json and survives the re-evaluation)'
Assert ($r.json.gate_splash.state -eq 'pass') 'and the differential gate is unaffected'

Write-Host "scenario phases-partial (only some runs wrote phases: inconsistent, fails even without the switch)"
$r = Measure-Scenario 'phases-partial'
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.gateExit -eq 1) 'phase gate.state = fail'

Write-Host "scenario phase-slow (launcher 350 ms entry to paint cold, control 90: median difference 260 > 100)"
$r = Measure-Scenario 'phase-slow'
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.json.gate_phase.cold_median_diff_ms -eq 260) 'phase gate.state = fail by the cold median (260 ms)'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'PHASE GATE: FAIL' -and $r.gateLog -match 'cold median of \(launcher - control\)' -and $r.gateLog -match 'per-phase split for the director \(ruling 41\)') '-Gate exits 1 and prints the split (ruling 41)'
Assert ($r.json.gate_splash.state -eq 'pass') 'the differential splash alarm is independent'

Write-Host "scenario phase-onepair (one launcher pair 350 ms among nine at 90: the median holds, the pair is printed in the json)"
$r = Measure-Scenario 'phase-onepair'
Assert ($r.json.gate_phase.state -eq 'pass' -and $r.json.gate_phase.cold_median_diff_ms -eq 0 -and $r.json.gate_phase.cold_max_diff_ms -eq 260) 'pass: median 0, slowest pair 260'

Write-Host "scenario phase-majority (launcher 250 ms in eleven of twenty pairs: difference 160 at the median)"
$r = Measure-Scenario 'phase-majority'
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.json.gate_phase.cold_median_diff_ms -eq 160) 'fail by the median (160 ms)'

Write-Host "scenario phase-both-slow (launcher AND control 350 ms cold: the absolute cold number is not gated, the 200 ms limit is gone)"
$r = Measure-Scenario 'phase-both-slow'
Assert ($r.json.gate_phase.state -eq 'pass' -and $r.json.gate_phase.launcher_cold_median_ms -eq 350 -and $r.json.gate_phase.cold_median_diff_ms -eq 0) 'pass although the absolute cold phase is 350 ms'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'cold launcher median 350 / max 350 ms, cold control median 350 / max 350 ms') 'printed, not gated'

Write-Host "scenario phase-slow-warm (a WARM launcher run takes 350 ms from entry to paint: the warm limit is absolute, slowest run)"
$r = Measure-Scenario 'phase-slow-warm'
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.json.gate_phase.warm_max_ms -eq 350 -and $r.json.gate_phase.cold_median_diff_ms -eq 0) 'phase gate fail on the warm runs only'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'slowest warm launcher run takes 350 ms') '-Gate exits 1 and names the warm run time'

Write-Host "scenario ctl-phases-none (the control wrote no phase keys), without and with -RequireLauncherPhases"
$r = Measure-Scenario 'ctl-phases-none'
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.json.gate_phase.cold_pairs_complete -eq 0) 'launcher keys but no control keys: no pair is complete, the warm runs alone cannot pass the cold differential: fail'
Assert ($r.gateExit -eq 1 -and ($r.gateLog -replace '\s+', ' ') -match 'control keys missing in pair\(s\) \[1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20\]') 'the log names the pairs whose control keys are missing'
$r = Measure-Scenario 'ctl-phases-none' $false $true
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.gateExit -eq 1) 'with -RequireLauncherPhases: fail too'

Write-Host "noisy runner (rulings 72, 575): the control takes 1500 ms entry to paint cold; 20 pairs: 15 slower -> not measured, 16 slower -> fail (8 of 10, scaled)"
$r = Measure-Scenario 'nz1500s15'
Assert ($r.json.gate_phase.noisy_runner -eq $true -and $r.json.gate_phase.cold_median_diff_ms -eq 150 -and $r.json.gate_phase.slower_pairs -eq 15 -and $r.json.gate_phase.slower_pairs_needed -eq 16) 'noisy runner, median 150 ms, 15 slower pairs, 16 needed'
Assert ($r.json.gate_phase.state -eq 'not_measured' -and $r.json.gate_phase.conclusive -eq $false -and $r.json.gate_phase.pass -eq $false) 'state = not_measured, conclusive = false, not a pass'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'PHASE GATE: NOT MEASURED' -and $r.gateLog -match '::warning title=phase gate::not measured on a noisy runner' -and $r.gateLog -notmatch 'PHASE GATE: (PASS|FAIL)') '-Gate exits 0 with a warning, never PASS'
Assert ((@([regex]::Matches($r.gateLog, '  pair \d+ \((launcher|control)-first\): launcher \d+ ms, control \d+ ms, difference -?\d+ ms')).Count) -eq 40) 'all 20 pairs are printed for the splash alarm AND all 20 for the phase gate'
$r = Measure-Scenario 'nz1500s16'
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.json.gate_phase.slower_pairs -eq 16 -and $r.json.gate_phase.cold_median_diff_ms -eq 150) '16 slower pairs: fail'
Assert ($r.gateExit -eq 1 -and ($r.gateLog -replace '\s+', ' ') -match 'noisy runner: the launcher is slower in 16 of 20 pairs, at least 16 needed') '-Gate exits 1 and says why'
$r = Measure-Scenario 'nz1500s0'
Assert ($r.json.gate_phase.state -eq 'not_measured' -and $r.json.gate_phase.cold_median_diff_ms -eq -50 -and $r.json.gate_phase.conclusive -eq $false) 'noisy runner, median -50 (within the limit): NOT a pass any more (ruling 575), not_measured'
Assert ($r.json.gate_splash.state -eq 'not_measured' -and $r.gateLog -match 'SPLASH ALARM: NOT MEASURED' -and $r.gateLog -notmatch 'SPLASH ALARM: PASS') 'the splash alarm is not_measured too: a noisy within-limit median proves nothing'
Write-Host "the ruling-72 share follows the pair count: 8 of 10 at -SplashRuns 10, 16 of 20 at 20 (integer arithmetic)"
$r = Measure-Scenario 'nz1500s7' $false $false $false @{ SplashRuns = 10 }
Assert ($r.json.gate_phase.slower_pairs_needed -eq 8 -and $r.json.gate_phase.cold_pairs_complete -eq 10 -and $r.json.gate_phase.state -eq 'not_measured') '10 pairs, 7 slower: not_measured (8 needed)'
$r = Measure-Scenario 'nz1500s8' $false $false $false @{ SplashRuns = 10 }
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.json.gate_phase.slower_pairs -eq 8 -and $r.json.gate_phase.slower_pairs_needed -eq 8) '10 pairs, 8 slower: fail (the replay of the 31 history measurements is a 10-pair replay)'
Write-Host "the edge at 1000 ms: control exactly 1000 is a QUIET runner (15 slower pairs still fail), 1001 is noisy (not measured)"
$r = Measure-Scenario 'nz1000s15'
Assert ($r.json.gate_phase.noisy_runner -eq $false -and $r.json.gate_phase.state -eq 'fail') 'control 1000 ms: quiet, median 150 -> fail with only 15 slower pairs'
$r = Measure-Scenario 'nz1001s15'
Assert ($r.json.gate_phase.noisy_runner -eq $true -and $r.json.gate_phase.state -eq 'not_measured') 'control 1001 ms: noisy, 15 slower pairs -> not_measured'

Write-Host "noisy runner, ABSOLUTE gates (ruling 576): over the limit is its own state, the same numbers on a quiet runner are a fail; within the limit is still a pass"
$r = Measure-Scenario 'nz1500s0,fail'
Assert ($r.json.gate.state -eq 'over_limit_noisy' -and $r.json.gate.pass -eq $false -and $r.json.gate.noisy_runner -eq $true) 'cold app 11.5 s on a noisy runner: over_limit_noisy (not fail, not pass)'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'COLD APP GATE: OVER THE LIMIT ON A NOISY RUNNER' -and $r.gateLog -match '::warning title=cold start gate::over the limit on a noisy runner' -and $r.gateLog -notmatch 'COLD APP GATE: (PASS|FAIL)') '-Gate exits 0, says it in words with a warning'
Assert ($r.gateLog -match 'START GATES: NOT MEASURED - over the limit on a noisy runner: COLD APP' -and $r.gateLog -notmatch 'START GATES: MEASURED') 'and the START GATES line names the gate'
Assert ($r.verdict.measured -eq $false -and $r.verdict.gates.gate -eq 'over_limit_noisy' -and @($r.verdict.over_limit_noisy) -contains 'COLD APP') 'the verdict file keeps it apart from a plain not measured'
$r = Measure-Scenario 'fail'
Assert ($r.json.gate.state -eq 'fail' -and $r.json.gate.noisy_runner -eq $false) 'the same cold app numbers on a quiet runner: fail'
$r = Measure-Scenario 'nz1500s0,warmslow'
Assert ($r.json.gate_warm.state -eq 'over_limit_noisy' -and $r.gateExit -eq 0 -and $r.gateLog -match 'WARM APP GATE: OVER THE LIMIT ON A NOISY RUNNER') 'warm app 1.5 s on a noisy runner: over_limit_noisy'
$r = Measure-Scenario 'nz1500s0,warmsplash-slow'
Assert ($r.json.gate_splash_warm.state -eq 'over_limit_noisy' -and $r.gateExit -eq 0 -and $r.gateLog -match 'WARM SPLASH GATE: OVER THE LIMIT ON A NOISY RUNNER') 'warm splash 150 ms on a noisy runner: over_limit_noisy'
$r = Measure-Scenario 'nz1500s0,phase-slow-warm'
Assert ($r.json.gate_phase.state -eq 'over_limit_noisy' -and $r.json.gate_phase.warm_max_ms -eq 350 -and $r.gateLog -match 'PHASE GATE: OVER THE LIMIT ON A NOISY RUNNER') 'warm launcher phase 350 ms on a noisy runner: over_limit_noisy'
$r = Measure-Scenario 'nz1500s16,phase-slow-warm'
Assert ($r.json.gate_phase.state -eq 'fail' -and $r.gateExit -eq 1) 'a cold differential that really fails (16 of 20 slower) is not hidden by a warm half that is only over its limit on a noisy runner'
$r = Measure-Scenario 'nz1500s0'
Assert ($r.json.gate.state -eq 'pass' -and $r.json.gate_warm.state -eq 'pass' -and $r.json.gate_splash_warm.state -eq 'pass') 'noisy, absolute values within their limits: still pass (an upper bound for that machine)'
Assert ($r.verdict.measured -eq $false -and $r.gateLog -match 'START GATES: NOT MEASURED - not measured: SPLASH ALARM, PHASE' -and $r.gateLog -notmatch 'over the limit on a noisy runner:') 'the differentials alone make it not measured, and the line does not claim an over-limit value'
$r = Measure-Scenario 'nz1500s0,unpainted'
Assert ($r.json.gate.state -eq 'fail' -and $r.gateExit -eq 1) 'an app that never paints fails on a noisy runner too'
$r = Measure-Scenario 'fail' $false $false $true
Assert ($r.json.gate.state -eq 'fail' -and $r.json.gate.noisy_runner -eq $false -and $r.verdict.runner.state -eq 'unknown') 'no control program at all: the runner state is unknown, which is NOT noisy, so an over-limit value still fails'

Write-Host "the same alarm on a noisy runner (needs 16 of 20 slower pairs to fail)"
$r = Measure-Scenario 'nz1500s0,sp11'
Assert ($r.json.gate_splash.median_delta_ms -ge 1000 -and $r.json.gate_splash.slower_pairs -eq 11 -and $r.json.gate_splash.state -eq 'not_measured' -and $r.json.gate_splash.conclusive -eq $false) 'median over 1000 ms, 11 slower pairs: not_measured'
Assert ($r.gateLog -match 'SPLASH ALARM: NOT MEASURED' -and $r.gateLog -match '::warning title=splash alarm::not measured on a noisy runner' -and $r.gateExit -eq 0) 'warning, exit 0'
$r = Measure-Scenario 'nz1500s0,sp16'
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.json.gate_splash.slower_pairs -eq 16) '16 slower pairs: fail'
$r = Measure-Scenario 'sp16'
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.json.gate_splash.noisy_runner -eq $false) 'quiet runner: the median alone fails (unchanged)'
$r = Measure-Scenario 'sp11'
Assert ($r.json.gate_splash.state -eq 'fail') 'quiet runner, 11 slower pairs: the median alone fails (unchanged)'

Write-Host "START GATES line and start-gates-verdict.json (rulings 576, 579, 580)"
$r = Measure-Scenario 'pass'
Assert ($r.gateLog -match 'START GATES: MEASURED, PASS \(runner quiet, control cold median 90 ms, line 1000 ms, 20 pairs\)') 'quiet, every gate pass: the exact line START GATES: MEASURED, PASS'
Assert ($r.verdict.schema -eq 1 -and $r.verdict.measured -eq $true -and $r.verdict.result -eq 'pass' -and $r.verdict.runner.state -eq 'quiet' -and $r.verdict.runner.control_cold_median_ms -eq 90 -and $r.verdict.pairs -eq 20) 'verdict: schema, measured, result, runner, pairs'
Assert (@($r.verdict.gates.PSObject.Properties.Name) -join ',' -eq 'gate,gate_warm,gate_launcher,gate_splash,gate_splash_warm,gate_phase' -and @($r.verdict.gates.PSObject.Properties.Value | Where-Object { $_ -ne 'pass' }).Count -eq 0) 'verdict: the six gates, all pass'
Assert ($r.verdict.sha -eq 'feedface00' -and $r.verdict.run_id -eq '4242' -and $r.verdict.run_attempt -eq '3' -and $r.verdict.job -eq 'windows') 'verdict: sha, run id, run attempt and job come from the environment'
Assert ($r.verdict.line -match '^START GATES: MEASURED, PASS') 'verdict: the line is stored'
$sample = Get-Content (Join-Path $here 'fixtures\start-gates-verdict-sample.json') -Raw -Encoding UTF8 | ConvertFrom-Json
Assert ((($r.verdict | ConvertTo-Json -Depth 6 -Compress) -eq ($sample | ConvertTo-Json -Depth 6 -Compress))) 'verdict: identical to fixtures/start-gates-verdict-sample.json, the file test_check_start_gates.py reads (the writer and the release check cannot drift apart)'
Assert ($r.gateLog -match 'START GATES INFO: cold app median / control cold median = ' -and $r.gateLog -match 'information only, no limit') 'the app / control ratio is printed as information only'
$vpath = Join-Path $r.out 'start-gates-verdict.json'
Assert (Test-Path $vpath) 'written by -Gate next to coldstart.json'
$vb = $(if (Test-Path $vpath) { [IO.File]::ReadAllBytes($vpath) } else { [byte[]]@(0xEF, 0xBB, 0xBF) })
Assert (-not ($vb.Length -ge 3 -and $vb[0] -eq 0xEF -and $vb[1] -eq 0xBB -and $vb[2] -eq 0xBF)) 'verdict file has no UTF-8 BOM (Windows PowerShell 5.1 Out-File would write one)'
$r = Measure-Scenario 'fail'
Assert ($r.gateLog -match 'START GATES: MEASURED, FAIL - failed: COLD APP' -and $r.verdict.measured -eq $true -and $r.verdict.result -eq 'fail') 'a quiet-runner fail: MEASURED, FAIL (never remeasured by this script)'
$r = Measure-Scenario 'purgefailed'
Assert ($r.verdict.measured -eq $false -and $r.verdict.gates.gate -eq 'cold_not_achieved' -and $r.gateLog -match 'START GATES: NOT MEASURED - not measured: COLD APP' -and $r.gateLog -match '::warning title=start gates::NOT MEASURED') 'purge not proven: not measured, with the summary warning'
Write-Host "a RELATIVE -OutDir (ci.yml passes out-ci\coldstart): the verdict lands beside coldstart.json, whatever the process directory is"
$r = Measure-Scenario 'pass'
$rel = Join-Path $tmp 'rel-parent'
$null = New-Item -ItemType Directory -Force -Path (Join-Path $rel 'out-ci')
Copy-Item -Recurse $r.out (Join-Path $rel 'out-ci\coldstart')
Remove-Item (Join-Path $rel 'out-ci\coldstart\start-gates-verdict.json')
$elsewhere = Join-Path $tmp 'elsewhere'
$null = New-Item -ItemType Directory -Force -Path $elsewhere
Push-Location $rel
try {
  [Environment]::CurrentDirectory = $elsewhere   # the .NET process directory differs from PowerShell's location, as it can on a runner
  $gl = & $cs -Gate -OutDir 'out-ci\coldstart' *>&1 | Out-String
} finally { [Environment]::CurrentDirectory = (Get-Location).Path; Pop-Location }
Assert ((Test-Path (Join-Path $rel 'out-ci\coldstart\start-gates-verdict.json')) -and -not (Test-Path (Join-Path $elsewhere 'out-ci\coldstart\start-gates-verdict.json')) -and $gl -match 'START GATES: MEASURED, PASS') 'relative -OutDir: the verdict is written next to coldstart.json'
Write-Host "-RequireMeasured: not measured exits 1 with it and 0 without it; a fail exits 1 either way"
$r = Measure-Scenario 'nz1500s0' $false $false $false @{} @{ RequireMeasured = $true }
Assert ($r.gateExit -eq 1 -and $r.gateLog -match '-RequireMeasured is set') 'noisy runner with -RequireMeasured: exit 1'
$r = Measure-Scenario 'nz1500s0'
Assert ($r.gateExit -eq 0) 'noisy runner without it: exit 0 (a warning)'
$r = Measure-Scenario 'pass' $false $false $false @{} @{ RequireMeasured = $true }
Assert ($r.gateExit -eq 0) 'measured pass with -RequireMeasured: exit 0'
$r = Measure-Scenario 'fail' $false $false $false @{} @{ RequireMeasured = $true }
Assert ($r.gateExit -eq 1) 'a fail with -RequireMeasured: exit 1'

Write-Host "scenario warmsplash-slow / warmsplash-onerun (warm launcher splash: the SLOWEST run must be <= 100 ms)"
$r = Measure-Scenario 'warmsplash-slow'
Assert ($r.json.gate_splash_warm.state -eq 'fail' -and $r.json.gate_splash_warm.warm_max_ms -eq 150 -and $r.gateExit -eq 1 -and $r.gateLog -match 'WARM SPLASH GATE: FAIL') 'all warm runs 150 ms: fail'
$r = Measure-Scenario 'warmsplash-onerun'
Assert ($r.json.gate_splash_warm.state -eq 'fail' -and $r.json.gate_splash_warm.warm_median_ms -eq 60 -and $r.json.gate_splash_warm.warm_max_ms -eq 150) 'one slow warm run among three fails although the median is 60 ms (slowest run, not median)'
Assert ($r.json.gate_splash.state -eq 'pass' -and $r.json.gate_phase.state -eq 'pass') 'the other splash gates are independent'

Write-Host "launcher static gate: size cap, import allowlist, delay-loaded imports, unreadable file"
$r = Measure-Scenario 'launcher-shell32'
Assert ($r.json.gate_launcher.state -eq 'fail' -and @($r.json.gate_launcher.imports_beyond_allowlist) -join ',' -eq 'shell32.dll') 'shell32.dll at load time: fail, named'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'LAUNCHER STATIC GATE: FAIL' -and $r.gateLog -match '  - load-time imports beyond the allowlist: shell32.dll') '-Gate exits 1 and says which DLL'
Assert ($r.json.gate_splash.state -eq 'pass' -and $r.json.gate.state -eq 'pass') 'the other gates are independent'
$r = Measure-Scenario 'launcher-delay'
Assert ($r.json.gate_launcher.state -eq 'pass' -and @($r.json.gate_launcher.delay_imports) -join ',' -eq 'shell32.dll') 'the same DLL only delay-loaded: allowed'
$r = Measure-Scenario 'launcher-big'
Assert ($r.json.gate_launcher.state -eq 'fail' -and $r.gateLog -match 'launcher.exe is 600000 bytes, over the cap 576000 \(baseline 460800 \+ 25%\)') 'over baseline + 25%: fail with the numbers'
$r = Measure-Scenario 'pass' $false $false $false @{ LauncherSizeBaselineBytes = 0 }
Assert ($r.json.gate_launcher.state -eq 'not_set' -and $r.json.gate_launcher.pass -eq $false) 'baseline 0: the size cap is NOT SET, not a pass'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'SIZE CAP NOT SET' -and $r.gateLog -match '::warning title=launcher size cap' -and $r.gateLog -notmatch 'LAUNCHER STATIC GATE: PASS' -and $r.gateLog -match 'baseline NOT SET') 'said loudly with a ::warning:: and the measured size'
$r = Measure-Scenario 'launcher-unreadable'
Assert ($r.json.gate_launcher.state -eq 'not_measured' -and $r.gateExit -eq 0 -and $r.gateLog -match '::warning title=launcher static gate') 'unreadable launcher.exe: not_measured, warning'
$r = Measure-Scenario 'launcher-unreadable' $true
Assert ($r.json.gate_launcher.state -eq 'fail' -and $r.gateExit -eq 1) 'unreadable with -RequireSplash: fail'

Write-Host "Get-PeStatic reads a synthetic PE32 (load-time imports vs delay-load imports vs size)"
. (Join-Path $here '..\pe-static.ps1')
function New-SyntheticPe([string]$Path, [string[]]$Imports, [string[]]$Delay) {
  $buf = New-Object byte[] 4096
  function W16([int]$o, [int]$v) { $buf[$o] = $v -band 255; $buf[$o + 1] = ($v -shr 8) -band 255 }
  function W32([int]$o, [long]$v) { for ($k = 0; $k -lt 4; $k++) { $buf[$o + $k] = [byte](($v -shr (8 * $k)) -band 255) } }
  $buf[0] = 0x4D; $buf[1] = 0x5A; W32 0x3C 0x80
  $pe = 0x80
  W32 $pe 0x4550; W16 ($pe + 4) 0x14C; W16 ($pe + 6) 1; W16 ($pe + 20) 224
  $opt = $pe + 24
  W16 $opt 0x10B; W32 ($opt + 92) 16                    # NumberOfRvaAndSizes
  $dir = $opt + 96
  $sec = $opt + 224
  # one section: VA 0x1000 -> file offset 0x400, 0xC00 bytes
  W32 ($sec + 8) 0xC00; W32 ($sec + 12) 0x1000; W32 ($sec + 16) 0xC00; W32 ($sec + 20) 0x400
  $va = 0x1000; $fo = 0x400
  $impOff = 0x400; $delOff = 0x600; $strOff = 0x800
  $cur = $strOff
  $names = @{}
  foreach ($n in (@($Imports) + @($Delay))) { if ($n) { $b = [Text.Encoding]::ASCII.GetBytes($n); [Array]::Copy($b, 0, $buf, $cur, $b.Length); $names[$n] = $cur - $fo + $va; $cur += $b.Length + 1 } }
  $o = $impOff; foreach ($n in @($Imports)) { if ($n) { W32 ($o + 12) $names[$n]; $o += 20 } }
  if (@($Imports | Where-Object { $_ }).Count) { W32 ($dir + 8) ($impOff - $fo + $va); W32 ($dir + 12) 40 }
  $o = $delOff; foreach ($n in @($Delay)) { if ($n) { W32 $o 1; W32 ($o + 4) $names[$n]; $o += 32 } }
  if (@($Delay | Where-Object { $_ }).Count) { W32 ($dir + 13 * 8) ($delOff - $fo + $va); W32 ($dir + 13 * 8 + 4) 64 }
  [IO.File]::WriteAllBytes($Path, $buf)
}
$synth = Join-Path $tmp 'synthetic.exe'
New-SyntheticPe $synth @('KERNEL32.dll', 'msvcrt.dll', 'USER32.dll') @('ADVAPI32.dll', 'bcrypt.dll')
$pe = Get-PeStatic $synth
Assert (-not $pe.error -and $pe.size_bytes -eq 4096) 'the synthetic PE is read (size 4096)'
Assert ((@($pe.imports) -join ',') -eq 'kernel32.dll,msvcrt.dll,user32.dll') 'load-time imports, lower case, sorted'
Assert ((@($pe.delay_imports) -join ',') -eq 'advapi32.dll,bcrypt.dll') 'delay-load imports kept apart'
New-SyntheticPe $synth @() @()
$pe = Get-PeStatic $synth
Assert (-not $pe.error -and @($pe.imports).Count -eq 0 -and @($pe.delay_imports).Count -eq 0) 'a PE without import tables: empty lists, no error'
'not an exe' | Out-File (Join-Path $tmp 'text.exe')
Assert ((Get-PeStatic (Join-Path $tmp 'text.exe')).error -match 'not a PE') 'a text file is refused with a reason'
Assert ((Get-PeStatic (Join-Path $tmp 'missing.exe')).error -match 'cannot read') 'a missing file is an error, not a crash'

Write-Host "scenario splash-none (no splash window), without and with -RequireSplash"
$r = Measure-Scenario 'splash-none'
Assert ($r.json.gate_splash.state -eq 'not_measured' -and $r.json.gate_phase.state -eq 'not_measured' -and $r.json.gate_splash_warm.state -eq 'not_measured') 'the alarm, the warm splash gate and the phase gate are all not_measured'
Assert ($r.gateExit -eq 0 -and $r.gateLog -match 'SPLASH ALARM: NOT MEASURED' -and $r.gateLog -match 'WARM SPLASH GATE: NOT MEASURED' -and $r.gateLog -notmatch 'SPLASH ALARM: PASS' -and $r.gateLog -match '::warning') '-Gate exits 0 with a warning, never PASS'
$r = Measure-Scenario 'splash-none' $true
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.json.gate_splash_warm.state -eq 'fail') 'with -RequireSplash: both fail'
Assert ($r.gateExit -eq 1) '-Gate exits 1 (the requirement is stored in coldstart.json and survives the re-evaluation)'

Write-Host "no launcher.exe in the staged tree"
Remove-Item (Join-Path $stage 'launcher.exe')
$r = Measure-Scenario 'pass'
Assert ($r.json.gate_splash.state -eq 'not_measured' -and $r.json.gate_launcher.state -eq 'not_measured') 'splash alarm and launcher static gate = not_measured'
$r = Measure-Scenario 'pass' $true
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.json.gate_launcher.state -eq 'fail' -and $r.gateExit -eq 1) 'with -RequireSplash: fail'
'x' | Out-File (Join-Path $stage 'launcher.exe')

Write-Host "splash purge not proven: nothing over a limit -> cold not achieved (not a pass); over a limit -> still a fail"
foreach ($sc in @('purgefailed', 'noshrink', 'nullcounters')) {
  $r = Measure-Scenario $sc
  Assert ($r.json.gate_splash.state -eq 'cold_not_achieved' -and $r.json.gate_splash.pass -eq $false) "$sc : splash gate cold_not_achieved"
  Assert ($r.json.gate_phase.state -eq 'cold_not_achieved') "$sc : phase gate cold_not_achieved"
  Assert ($r.gateLog -match 'SPLASH ALARM: COLD NOT ACHIEVED' -and $r.gateLog -notmatch 'SPLASH ALARM: PASS' -and $r.gateLog -notmatch 'PHASE GATE: PASS') "$sc : says COLD NOT ACHIEVED, never PASS"
  Assert ($r.gateLog -match '::warning title=splash alarm') "$sc : emits a ::warning::"
  Assert ($r.json.gate_splash_warm.state -eq 'pass') "$sc : the warm splash gate needs no purge and still passes"
}
$r = Measure-Scenario 'purgefailed' $false
Assert ($r.gateLog -match 'splash: control ctl-cold1' -and $r.gateLog -match 'splash: launcher splash-cold1') 'the reasons name the launcher AND the control runs'
Assert ($r.json.gate_splash.purge_proven -eq $false) 'purge_proven = false is stored'
$md = Get-Content (Join-Path $r.out 'coldstart.md') -Raw
Assert ($md -match 'purge was NOT proven for the splash runs') 'the markdown summary says the purge was not proven'
$r = Measure-Scenario 'purgefailed,splash-slow'
Assert ($r.json.gate_splash.state -eq 'fail' -and $r.gateExit -eq 1) 'purge not proven AND the median over the alarm limit: fail without any purge proof'
$r = Measure-Scenario 'purgefailed,phase-slow'
Assert ($r.json.gate_phase.state -eq 'fail') 'purge not proven AND the cold phase differential over the limit: fail'

foreach ($case in @(
    @{ n = 'purgefailed'; why = 'purge status' },
    @{ n = 'noshrink'; why = 'did not shrink' },
    @{ n = 'nullcounters'; why = 'not readable' },
    @{ n = 'notslower'; why = 'not measurably slower' })) {
  Write-Host ("scenario {0} (purge not proven -> cold not achieved)" -f $case.n)
  $r = Measure-Scenario $case.n
  Assert ($r.json.gate.state -eq 'cold_not_achieved') 'cold gate.state = cold_not_achieved'
  Assert ($r.json.gate.pass -eq $false) 'gate.pass is false (not a pass)'
  Assert ($r.gateLog -match 'COLD NOT ACHIEVED' -and $r.gateLog -notmatch 'COLD APP GATE: PASS') 'says COLD NOT ACHIEVED, never PASS for the cold gate'
  Assert ($r.gateLog -match '::warning') 'emits a ::warning::'
  Assert ($r.gateLog -match [regex]::Escape($case.why)) ("names the reason ('" + $case.why + "')")
  Assert ($r.gateExit -eq 0) '-Gate exits 0'
}

Write-Host "ruling 648: an app leg whose purge is NOT proven but whose median is OVER the limit is not set aside"
$r = Measure-Scenario 'notslower-slow'
Assert ($r.json.gate.state -eq 'fail' -and @($r.json.gate.over_limit_unproven_legs).Count -eq 2 -and $r.json.gate.uncapped_cold_median_ms -ge 12000) 'cold 12 s with cold == warm (criterion 3 unproven), both legs: fail, both named'
Assert ($r.gateExit -eq 1 -and $r.gateLog -match 'COLD APP GATE: FAIL' -and ($r.gateLog -replace '\s+', ' ') -match 'over the limit in leg\(s\) whose purge is NOT proven: noexcl-uncapped, excl-uncapped' -and $r.json.gate_warm.state -eq 'fail') '-Gate exits 1 and names the legs'
foreach ($sc in @('purgefailed,fail', 'noshrink,fail', 'nullcounters,fail')) {
  $r = Measure-Scenario $sc
  Assert ($r.json.gate.state -eq 'fail' -and @($r.json.gate.gated_legs).Count -eq 0 -and $r.gateExit -eq 1) "$sc : no leg is proven and the median is over the limit: fail (was cold_not_achieved)"
}
$r = Measure-Scenario 'nz1500s0,purgefailed,fail'
Assert ($r.json.gate.state -eq 'over_limit_noisy' -and $r.gateExit -eq 0 -and ($r.gateLog -replace '\s+', ' ') -match 'over the limit in leg\(s\) whose purge is NOT proven') 'on a noisy runner: over_limit_noisy'
$r = Measure-Scenario 'purgefailed'
Assert ($r.json.gate.state -eq 'cold_not_achieved') 'both legs unproven and within the limit: still cold_not_achieved (unchanged)'

Write-Host "scenario unpainted (one uncapped cold run never paints)"
$r = Measure-Scenario 'unpainted'
Assert ($r.json.gate.state -eq 'fail') 'gate.state = fail regardless of the purge'
Assert ($r.gateExit -eq 1) '-Gate exits 1'

Write-Host "-Gate recomputes from the legs (edited json cannot keep a stale pass)"
$r = Measure-Scenario 'pass'
$j = Get-Content (Join-Path $r.out 'coldstart.json') -Raw | ConvertFrom-Json
foreach ($rn in $j.legs.'noexcl-uncapped'.runs) { $rn.cache_purge.standby_mb_after = $rn.cache_purge.standby_mb_before }
foreach ($rn in $j.legs.'excl-uncapped'.runs) { $rn.cache_purge.standby_mb_after = $null }
$j | ConvertTo-Json -Depth 10 | Out-File -Encoding utf8 (Join-Path $r.out 'coldstart.json')
$gl = & $cs -Gate -OutDir $r.out *>&1 | Out-String
Assert ($LASTEXITCODE -eq 0 -and $gl -match 'COLD NOT ACHIEVED') 'stored state pass, legs now unproven -> cold not achieved'
Assert ($gl -match 'not readable' -and $gl -match 'did not shrink') 'both legs explained (null reading is not "shrank")'

Write-Host "-Gate: a warm app run whose reading was dropped from the file cannot be dropped silently (readings fewer than warm runs), nor a file without the record of the warm runs"
$r = Measure-Scenario 'pass'
$j = Get-Content (Join-Path $r.out 'coldstart.json') -Raw | ConvertFrom-Json
$j.legs.'noexcl-uncapped'.warm_ms_outside_sorted = @($j.legs.'noexcl-uncapped'.warm_ms_outside_sorted | Select-Object -First 1)
$j | ConvertTo-Json -Depth 10 | Out-File -Encoding utf8 (Join-Path $r.out 'coldstart.json')
$gl = & $cs -Gate -OutDir $r.out *>&1 | Out-String
Assert ($LASTEXITCODE -eq 1 -and $gl -match 'WARM APP GATE: FAIL' -and $gl -match 'noexcl-uncapped') 'one reading left of three warm runs: warm gate fails'
$r = Measure-Scenario 'pass'
$j = Get-Content (Join-Path $r.out 'coldstart.json') -Raw | ConvertFrom-Json
$j.legs.'excl-uncapped'.PSObject.Properties.Remove('warm_controls')
$j | ConvertTo-Json -Depth 10 | Out-File -Encoding utf8 (Join-Path $r.out 'coldstart.json')
$gl = & $cs -Gate -OutDir $r.out *>&1 | Out-String
Assert ($LASTEXITCODE -eq 1 -and $gl -match 'WARM APP GATE: FAIL' -and $gl -match 'excl-uncapped') 'no record of the warm runs: fail closed'

Write-Host "-Gate recomputes the splash gates from the pairs (a stale pass cannot survive an edited control run)"
$r = Measure-Scenario 'pass'
$j = Get-Content (Join-Path $r.out 'coldstart.json') -Raw | ConvertFrom-Json
$j.splash.pairs[2].control.cache_purge.standby_mb_after = $null
$j | ConvertTo-Json -Depth 12 | Out-File -Encoding utf8 (Join-Path $r.out 'coldstart.json')
$gl = & $cs -Gate -OutDir $r.out *>&1 | Out-String
Assert ($LASTEXITCODE -eq 0 -and $gl -match 'SPLASH ALARM: COLD NOT ACHIEVED' -and $gl -match 'control ctl-cold3') 'one unproven control run: splash alarm cold not achieved'
foreach ($pr in $j.splash.pairs) { $pr.launcher.first_paint_ms_outside = [int]$pr.control.first_paint_ms_outside + 1500 }
$j | ConvertTo-Json -Depth 12 | Out-File -Encoding utf8 (Join-Path $r.out 'coldstart.json')
$gl = & $cs -Gate -OutDir $r.out *>&1 | Out-String
Assert ($LASTEXITCODE -eq 1 -and $gl -match 'SPLASH ALARM: FAIL' -and $gl -match 'is 1500 ms over 20 pairs') 'every pair edited to 1500 ms apart: the median alarm fails'
$j.splash.warm_controls[0].first_paint_ms_outside = 400
$j | ConvertTo-Json -Depth 12 | Out-File -Encoding utf8 (Join-Path $r.out 'coldstart.json')
$gl = & $cs -Gate -OutDir $r.out *>&1 | Out-String
Assert ($gl -match 'WARM SPLASH GATE: FAIL' -and $gl -match '400') 'an edited warm run at 400 ms: the warm splash gate fails on re-evaluation'

Write-Host "scenario notslower (cold == warm for the app): the app cold gate is not achieved, the splash pairs do not depend on criterion 3"
$r = Measure-Scenario 'notslower'
Assert ($r.json.gate.state -eq 'cold_not_achieved' -and $r.json.gate_splash.state -eq 'pass') 'app cold_not_achieved, splash pass (the control is the cold reference)'

Write-Host "history fixture (plan tests 13, 14; ruling 579): real samples of 31 windows-job measurements and boundary cases, exact expected states per gate"
# tools/ci/test/fixtures/start-gates-history.json is read here (through coldstart.ps1 -Gate) and by test_start_gates_model.py (through the Python model of the rule)
$fixture = Get-Content (Join-Path $here 'fixtures\start-gates-history.json') -Raw -Encoding UTF8 | ConvertFrom-Json
function New-PurgeRecord([bool]$Ok) { return [ordered]@{ standby_mb_before = 200.0; standby_mb_after = $(if ($Ok) { 50.0 } else { 200.0 }); purge_standby_status = 0 } }
function New-SplashRunFromCase([string]$Tag, [int]$Outside, [int]$Span, $Cache) {
  return [ordered]@{ tag = $Tag; kind = 'cold'; first_paint_ms_outside = $Outside; method = 'fixture'; main_entry_ms = 100; window_created_ms = (100 + $Span - 20); splash_painted_ms = (100 + $Span); cache_purge = $Cache }
}
function New-CaseJson($c) {
  $legs = [ordered]@{}
  foreach ($name in @('noexcl-uncapped', 'excl-uncapped')) {
    $leg = $c.legs.$name
    $runs = @(); $i = 0
    foreach ($v in @($leg.cold)) { $i++; $runs += [ordered]@{ tag = "$name-cold$i"; first_paint_ms_outside = [int]$v; cache_purge = (New-PurgeRecord $(if ($null -ne $leg.purge_ok) { [bool]$leg.purge_ok } else { [bool]$c.legs_purge_ok })) } }
    # a warm run that never painted is a run with no reading (null): the gate must see 3 runs and fewer readings
    $warmRuns = @(); $wi = 0
    foreach ($v in @($leg.warm)) { $wi++; $warmRuns += [ordered]@{ tag = "$name-warm$wi"; first_paint_ms_outside = $(if ($null -ne $v) { [int]$v } else { $null }) } }
    $legs[$name] = [ordered]@{ runs = $runs; warm_controls = $warmRuns; cold_ms_outside_sorted = @(@($leg.cold) | Sort-Object); warm_ms_outside_sorted = @(@($leg.warm | Where-Object { $null -ne $_ }) | Sort-Object); all_runs_painted = $true }
  }
  $pairs = @(); $i = 0
  foreach ($p in @($c.pairs)) {
    $i++
    $cacheL = New-PurgeRecord ([bool]$c.splash_purge_ok); $cacheC = New-PurgeRecord ([bool]$c.splash_purge_ok)
    $pairs += [ordered]@{ index = $i; order = $(if ($i % 2) { 'launcher-first' } else { 'control-first' })
      launcher = (New-SplashRunFromCase "splash-cold$i" ([int]$p[0]) ([int]$p[2]) $cacheL); control = (New-SplashRunFromCase "ctl-cold$i" ([int]$p[1]) ([int]$p[3]) $cacheC) }
  }
  $warm = @(); $i = 0
  foreach ($w in @($c.warm_splash)) {
    $i++
    $wp = [int](@($c.warm_phase)[$i - 1])
    $warm += [ordered]@{ tag = "splash-warm$i"; kind = 'warm_control'; first_paint_ms_outside = [int]$w; method = 'fixture'; main_entry_ms = 10; window_created_ms = (10 + $wp - 5); splash_painted_ms = (10 + $wp) }
  }
  $splash = [ordered]@{ measured = $true; control_measured = $true; pairs = $pairs; warm_controls = $warm; control_warm_controls = @() }
  $static = [ordered]@{ size_bytes = 460800; imports = @('advapi32.dll', 'gdi32.dll', 'kernel32.dll', 'msvcrt.dll', 'user32.dll'); delay_imports = @(); error = $null }
  return [ordered]@{ legs = $legs; splash = $splash; launcher_static = $static }
}
$gateNames = @('gate', 'gate_warm', 'gate_launcher', 'gate_splash', 'gate_splash_warm', 'gate_phase')
$histResult = @{ pass = 0; fail = 0; not_measured = 0 }
$histBad = @()
$ci = 0
foreach ($c in @($fixture.cases)) {
  $ci++
  $dir = Join-Path $tmp ('hist-' + $ci)
  $null = New-Item -ItemType Directory -Force -Path $dir
  (New-CaseJson $c) | ConvertTo-Json -Depth 12 | Out-File -Encoding utf8 (Join-Path $dir 'coldstart.json')
  $gl = & $cs -Gate -OutDir $dir *>&1 | Out-String
  $v = Get-Content (Join-Path $dir 'start-gates-verdict.json') -Raw -ErrorAction SilentlyContinue | ConvertFrom-Json
  foreach ($g in $gateNames) { if ($v.gates.$g -ne $c.expect.$g) { $histBad += ('{0}: {1} is {2}, expected {3}' -f $c.id, $g, $v.gates.$g, $c.expect.$g) } }
  if ($v.runner.state -ne $c.expect_runner) { $histBad += ('{0}: runner {1}, expected {2}' -f $c.id, $v.runner.state, $c.expect_runner) }
  if ($v.measured -ne $c.expect_measured -or $v.result -ne $c.expect_result) { $histBad += ('{0}: measured/result {1}/{2}, expected {3}/{4}' -f $c.id, $v.measured, $v.result, $c.expect_measured, $c.expect_result) }
  $wantExit = if ($c.expect_result -eq 'fail') { 1 } else { 0 }
  if ($LASTEXITCODE -ne $wantExit) { $histBad += ('{0}: -Gate exit {1}, expected {2}' -f $c.id, $LASTEXITCODE, $wantExit) }
  if ($c.origin -eq 'log' -and $v) { $histResult[[string]$v.result]++ }   # what the script said, not what the fixture expects
}
Assert ($histBad.Count -eq 0) ("every fixture case gives exactly its expected gate states, runner state, verdict and exit code" + $(if ($histBad.Count) { ': ' + ($histBad -join ' | ') } else { '' }))
Assert (@($fixture.cases | Where-Object { $_.origin -eq 'log' }).Count -eq 31 -and $histResult.pass -eq 19 -and $histResult.fail -eq 1 -and $histResult.not_measured -eq 11) 'the replay of the 31 logged measurements by the real script: 19 measured pass, 1 measured fail (C), 11 not measured'
$named = @{}; foreach ($c in @($fixture.cases)) { if ($c.named) { $named[[string]$c.named] = $c } }
$hv = @{}; foreach ($k in $named.Keys) { $ci2 = [array]::IndexOf(@($fixture.cases), $named[$k]); $hv[$k] = Get-Content (Join-Path (Join-Path $tmp ('hist-' + ($ci2 + 1))) 'start-gates-verdict.json') -Raw -ErrorAction SilentlyContinue | ConvertFrom-Json }
Assert (@('A', 'B', 'D', 'E' | Where-Object { @($hv[$_].over_limit_noisy).Count -ge 1 -and $hv[$_].measured -eq $false }).Count -eq 4) 'the failed attempts A, B, D, E: over the limit on a noisy runner, not measured (never a plain pass)'
Assert ($hv['C'].runner.state -eq 'quiet' -and $hv['C'].gates.gate_phase -eq 'fail' -and $hv['C'].result -eq 'fail') 'C (control 502 ms): a measured fail on a quiet runner'
$medians = @($fixture.cases | Where-Object { $_.origin -eq 'log' } | ForEach-Object { $m = @($_.pairs | ForEach-Object { $_[3] } | Sort-Object); $m[[math]::Floor(($m.Count - 1) / 2)] })
$qmax = ($medians | Where-Object { $_ -le 1000 } | Measure-Object -Maximum).Maximum
$nmin = ($medians | Where-Object { $_ -gt 1000 } | Measure-Object -Minimum).Minimum
$line = $hv['C'].runner.noisy_line_ms   # the line the script itself used
Assert ($qmax -eq 641 -and $nmin -eq 1347 -and $line -eq 1000 -and $qmax -lt $line -and $line -lt $nmin) 'the 1000 ms line sits in the empty gap of the history (quiet maximum 641, noisy minimum 1347): a change that crosses it fails here'

$gl = & $cs -Gate -OutDir (Join-Path $tmp 'hist-1') *>&1 | Out-String
Assert ($gl -match 'SPECIAL STARTS: NOT MEASURED - there are no special starts in this coldstart.json') 'a coldstart.json of an older run (no special starts): -Gate says so and judges as before'

Write-Host "-Gate without coldstart.json"
$gl = & $cs -Gate -OutDir (Join-Path $tmp 'nothing-here') *>&1 | Out-String
Assert ($LASTEXITCODE -eq 1 -and $gl -match 'FAIL') 'exits 1'

# Windows PowerShell 5.1 hard-wraps captured host output at 120 columns (CI 49039723796): no gate line may come near that, whatever the scenario
Assert ($script:longLines.Count -eq 0) ("no line of any -Gate report is longer than 104 characters (workflow commands 118); too long: " + (@($script:longLines | Sort-Object -Unique) -join " || "))
Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
foreach ($k in $savedEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $savedEnv[$k]) }
if ($fails) { Write-Host "$fails assertion(s) FAILED"; exit 1 }
Write-Host 'coldstart self-test: all assertions passed'
exit 0
