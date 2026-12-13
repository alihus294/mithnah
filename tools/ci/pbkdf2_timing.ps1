<#
 PBKDF2 timing on the real 32-bit build (PHASE4-6-ORDERS ruling 12: measure on the i686 Windows runner, target <= 500 ms uncapped at the
 shipped 120000 iterations; lower the iteration count only on evidence). Runs the existing test binary test_security_pbkdf2, whose
 timing120k slot prints  event=pbkdf2.timing iterations=N runs=R mean_ms=M  (tests/unit/security/test_security_pbkdf2.cpp), once uncapped and
 once inside the weak-PC Job Object (1 core, 10% of one core; informational). It is a GATE (ruling 170): above the target the job fails, and so it does
 when no timing line could be read (a broken measurement must not pass as "fast"). The capped figure is information only.
 Usage: powershell -File tools\ci\pbkdf2_timing.ps1 -BuildDir build -OutDir out-ci [-TargetMs 500]
 Platform-free parts (Read-Pbkdf2Timing) are exercised by tools/ci/test/pbkdf2_timing.tests.ps1.
#>
param(
  [string]$BuildDir = 'build',
  [string]$OutDir = 'out-ci',
  [int]$TargetMs = 500,
  [switch]$SkipCapped,
  [string]$TestExe = ''
)
$ErrorActionPreference = 'Stop'

function Read-Pbkdf2Timing([string]$Text) {
  # last matching line wins; mean_ms is printed with one decimal
  $m = [regex]::Matches($Text, 'event=pbkdf2\.timing iterations=(\d+) runs=(\d+) mean_ms=([0-9]+(?:\.[0-9]+)?)')
  if ($m.Count -eq 0) { return $null }
  $l = $m[$m.Count - 1]
  return [ordered]@{ iterations = [int]$l.Groups[1].Value; runs = [int]$l.Groups[2].Value; mean_ms = [double]::Parse($l.Groups[3].Value, [Globalization.CultureInfo]::InvariantCulture) }
}
# ruling 170: the uncapped limit is a gate (ruling 12 rules <= 500 ms; 145 ms measured)
function Test-Pbkdf2Limit([double]$MeanMs, [int]$LimitMs) { return ($MeanMs -le $LimitMs) }
if ($MyInvocation.InvocationName -eq '.') { return }   # dot-sourced by the self-test: functions only

$null = New-Item -ItemType Directory -Force $OutDir
$OutDir = (Resolve-Path $OutDir).Path   # the capped run starts in another working directory
if (-not $TestExe) { $TestExe = Join-Path $BuildDir 'tests/unit/security/test_security_pbkdf2.exe' }
if (-not (Test-Path $TestExe)) { $c = Get-ChildItem $BuildDir -Recurse -Filter 'test_security_pbkdf2*' -File | Where-Object { $_.Extension -in '.exe', '' } | Select-Object -First 1; if ($c) { $TestExe = $c.FullName } }
if (-not (Test-Path $TestExe)) { Write-Host "PBKDF2 TIMING: FAIL - test binary not found ($TestExe)"; exit 1 }
$TestExe = (Resolve-Path $TestExe).Path
$dir = Split-Path $TestExe
$R = [ordered]@{ binary = $TestExe; target_ms = $TargetMs; runner = $env:RUNNER_NAME; machine = $env:PROCESSOR_ARCHITECTURE; logical_processors = [Environment]::ProcessorCount }

# The result is read from a log file: on the Windows runner QtTest's console output does not reach a pipe or a redirection.
$ulog = Join-Path $OutDir 'pbkdf2-uncapped.txt'
Remove-Item $ulog -ErrorAction SilentlyContinue
& $TestExe 'timing120k' '-o' "$ulog,txt" | Out-Null
$out = if (Test-Path $ulog) { Get-Content $ulog -Raw } else { '(no log file was written)' }
$u = Read-Pbkdf2Timing $out
if (-not $u) { Write-Host $out; Write-Host 'PBKDF2 TIMING: FAIL - no event=pbkdf2.timing line in the test output (the measurement did not happen)'; exit 1 }
$R.uncapped = $u

if (-not $SkipCapped -and $IsLinux -ne $true) {
  . (Join-Path $PSScriptRoot 'jobrun.ps1')
  $ncpu = [Environment]::ProcessorCount
  $rate = [uint32][math]::Max(1, [math]::Round(1000 / $ncpu))
  $cout = Join-Path $OutDir 'pbkdf2-capped.txt'
  Remove-Item $cout -ErrorAction SilentlyContinue
  $null = [JobRun]::StartInJob($TestExe, "timing120k -o `"$cout,txt`"", 1, $rate, 512MB, $dir)
  $done = [JobRun]::Wait(300000)
  if (-not $done) { [JobRun]::Kill() }
  [JobRun]::Close()
  $c = if (Test-Path $cout) { Read-Pbkdf2Timing (Get-Content $cout -Raw) } else { $null }
  if ($c) { $R.capped_10pct_of_one_core = $c } else { $R.capped_10pct_of_one_core = 'not measured' }
}

$R | ConvertTo-Json -Depth 4 | Out-File -Encoding utf8 (Join-Path $OutDir 'pbkdf2-timing.json')
$line = "PBKDF2-HMAC-SHA256 $($u.iterations) iterations: $($u.mean_ms) ms uncapped (mean of $($u.runs)), target <= $TargetMs ms"
if ($R.Contains('capped_10pct_of_one_core') -and $R.capped_10pct_of_one_core -ne 'not measured') { $line += "; $($R.capped_10pct_of_one_core.mean_ms) ms in the weak-PC cap" }
Write-Host $line
if ($env:GITHUB_STEP_SUMMARY) { "### PBKDF2 timing`n`n$line" | Out-File -Append -Encoding utf8 $env:GITHUB_STEP_SUMMARY }
# ruling 170: the limit is ruled (ruling 12), so it is a gate: above it the job fails. The capped figure stays information.
if (-not (Test-Pbkdf2Limit $u.mean_ms $TargetMs)) { Write-Host "PBKDF2 TIMING: FAIL - $($u.mean_ms) ms uncapped is above the $TargetMs ms limit (ruling 12 / 170: lower the iteration count only on evidence)"; exit 1 }
exit 0
