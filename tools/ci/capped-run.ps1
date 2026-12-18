<#
 Starts one program in the weak-PC cap of footprint.ps1 (one core, 10% of one core, 512 MB: a Job Object, tools/ci/jobrun.ps1) and keeps it there until
 the stop file appears or the program ends. Everything the program starts (the launcher's app) is inside the same job, so the cap covers both.
 Used by tests/acceptance/acceptance.py for the first city search under the weak-PC cap (PHASE7-RULINGS-2 ruling 126).

   capped-run.ps1 -Exe <path> -ArgumentLine '<arguments as one string>' -StopFile <file> -PidFile <file> [-Cwd <dir>] [-CpuPercentOfOneCore 10] [-MemoryMb 512]
                  [-SpinRequestFile <file>]

 -CpuPercentOfOneCore 0: no hard CPU cap (the same job: one core, the memory limit). Diagnostic of 1.0.2: the cold city search with and without the cap.
 -SpinRequestFile: while the program runs, a file of that name (two lines: a program, its argument line; written whole and renamed into place) makes this
 script start that program INSIDE THE SAME JOB OBJECT ([JobRun]::AddProcess: created suspended, AssignProcessToJobObject, resumed), so it shares the
 CPU cap and the core with the program. The file is deleted when taken; a failure is written to <file>.error. Diagnostic of 1.0.2: a CPU spinner that
 shows whether the cap alone silences the wall.

 Writes the process id into PidFile once the program runs. Exits with the program's exit code (99 when it had to be killed at the stop file).
 Windows PowerShell 5.1 compatible.
#>
param(
  [Parameter(Mandatory = $true)][string]$Exe,
  [string]$ArgumentLine = '',
  [Parameter(Mandatory = $true)][string]$StopFile,
  [Parameter(Mandatory = $true)][string]$PidFile,
  [string]$Cwd = '',
  [int]$CpuPercentOfOneCore = 10,
  [int]$MemoryMb = 512,
  [string]$SpinRequestFile = ''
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
$tick = 500
if ($SpinRequestFile) { $tick = 100 }
while (-not (Test-Path $StopFile)) {
  if ($SpinRequestFile -and (Test-Path $SpinRequestFile)) {
    try {
      $req = @(Get-Content -Path $SpinRequestFile -Encoding UTF8)
      Remove-Item -Path $SpinRequestFile -Force
      if ($req.Count -lt 2) { throw 'the spin request needs two lines: a program and its argument line' }
      [void][JobRun]::AddProcess($req[0], $req[1], $Cwd)
    } catch {
      Set-Content -Path ($SpinRequestFile + '.error') -Value $_.Exception.Message -Encoding ascii
    }
  }
  if ([JobRun]::Wait($tick)) { break }
}
if ([JobRun]::Wait(0)) { $code = [JobRun]::ExitCode() } else { [JobRun]::Kill(); $code = 99 }
[JobRun]::Close()
exit $code
