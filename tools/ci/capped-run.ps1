<#
 Starts one program in the weak-PC cap of footprint.ps1 (one core, 10% of one core, 512 MB: a Job Object, tools/ci/jobrun.ps1) and keeps it there until
 the stop file appears or the program ends. Everything the program starts (the launcher's app) is inside the same job, so the cap covers both.
 Used by tests/acceptance/acceptance.py for the first city search under the weak-PC cap (PHASE7-RULINGS-2 ruling 126).

   capped-run.ps1 -Exe <path> -ArgumentLine '<arguments as one string>' -StopFile <file> -PidFile <file> [-Cwd <dir>] [-CpuPercentOfOneCore 10] [-MemoryMb 512]

 Writes the process id into PidFile once the program runs. Exits with the program's exit code (99 when it had to be killed at the stop file).
 Windows PowerShell 5.1 compatible.

 -CpuPercentOfOneCore 0: no hard CPU cap (the same job: one core, the memory limit). The uncapped cold pass of the city-weak step uses it (1.0.2: under the
 cap nothing under about a second can be measured, so the UI thread is judged without it).
#>
param(
  [Parameter(Mandatory = $true)][string]$Exe,
  [string]$ArgumentLine = '',
  [Parameter(Mandatory = $true)][string]$StopFile,
  [Parameter(Mandatory = $true)][string]$PidFile,
  [string]$Cwd = '',
  [int]$CpuPercentOfOneCore = 10,
  [int]$MemoryMb = 512
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'jobrun.ps1')
if (-not $Cwd) { $Cwd = Split-Path -Parent $Exe }
# the cap is a share of TOTAL system CPU in 1/100 %: 10% of ONE core = 1000 / number of cores (as in footprint.ps1)
$ncpu = [Environment]::ProcessorCount
$rate = [uint32]0   # 0: jobrun.ps1 sets no CPU rate control
if ($CpuPercentOfOneCore -gt 0) { $rate = [uint32][math]::Max(1, [math]::Round(($CpuPercentOfOneCore * 100) / $ncpu)) }
$procId = [JobRun]::StartInJob($Exe, $ArgumentLine, 1, $rate, ([uint64]$MemoryMb * 1MB), $Cwd)
Set-Content -Path $PidFile -Value $procId -Encoding ascii
while (-not (Test-Path $StopFile)) {
  if ([JobRun]::Wait(500)) { break }
}
if ([JobRun]::Wait(0)) { $code = [JobRun]::ExitCode() } else { [JobRun]::Kill(); $code = 99 }
[JobRun]::Close()
exit $code
