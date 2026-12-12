<#
 Load trace of the staged app (work order 6C, ruling 2: ship only the DLLs and plugins that are actually loaded). Windows only
 (PowerShell 5.1 or 7; it re-runs itself under the 32-bit Windows PowerShell, see below). Starts the staged app, takes a snapshot of its loaded modules every 250 ms until it has painted and for -ExtraSeconds
 more (plugins such as the style plugin load lazily after the first paint), and compares the union with the files shipped in the tree:
   * every shipped .dll must have been loaded (or be named, with a reason, in tools/ci/loadtrace-allow.txt)      -> trims the DLL/plugin set
   * nothing may load from outside the staged tree except the Windows system folders (no stray Qt from PATH)    -> proves the tree is self-contained
   * the trace must contain mithnah.exe, Qt5Core/Gui/Widgets and platforms\qwindows.dll, or it is "not measured" and fails
 Usage: powershell -File tools\ci\loadtrace.ps1 -StageDir stage -OutDir out-ci [-ExtraSeconds 3]
 Writes OutDir\loadtrace.json and loadtrace.md; exits 1 on any problem.
#>
param(
  [string]$StageDir = 'stage',
  [string]$OutDir = 'out-ci',
  [int]$ExtraSeconds = 3,
  [string]$AllowFile = (Join-Path $PSScriptRoot 'loadtrace-allow.txt')
)
$ErrorActionPreference = 'Stop'
# mithnah.exe is a 32-bit process. A 64-bit PowerShell (the runner's default) sees only WOW64's own stubs in Process.Modules of a 32-bit process,
# so the trace would be empty ("not trustworthy"). Re-run under the 32-bit Windows PowerShell when that is what we are in.
$wow = Join-Path $env:SystemRoot 'SysWOW64\WindowsPowerShell\v1.0\powershell.exe'
if ([Environment]::Is64BitProcess -and $env:SystemRoot -and (Test-Path $wow)) {
  Write-Host 'loadtrace: re-running under the 32-bit Windows PowerShell (Process.Modules of a 32-bit process needs a 32-bit reader)'
  & $wow -NoProfile -ExecutionPolicy Bypass -File $PSCommandPath -StageDir $StageDir -OutDir $OutDir -ExtraSeconds $ExtraSeconds -AllowFile $AllowFile
  exit $LASTEXITCODE
}
. (Join-Path $PSScriptRoot 'loadtrace-lib.ps1')
$null = New-Item -ItemType Directory -Force $OutDir
$stage = (Resolve-Path $StageDir).Path
$appDir = Join-Path $stage 'app'
$exe = Join-Path $appDir 'mithnah.exe'
$log = Join-Path (Resolve-Path $OutDir).Path 'loadtrace-run.csv'
foreach ($f in "$log.startup", "$log.exit") { if (Test-Path $f) { Remove-Item $f -Force } }

# Nothing but the staged folder and the Windows folders may supply a DLL: a PATH without Qt or MinGW proves the tree is complete.
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
$p = Start-Process -FilePath $exe -ArgumentList "--size 1280x720 --tick-log `"$log`" --exit-after 120" -WorkingDirectory $appDir -PassThru
$null = $p.Handle
$seen = @{}
$sw = [Diagnostics.Stopwatch]::StartNew()
$painted = $null
$samples = 0
$err = $null
while (-not $p.HasExited -and $sw.Elapsed.TotalSeconds -lt 90) {
  try {
    $p.Refresh()
    foreach ($m in $p.Modules) { $seen[$m.FileName] = $true }
    $samples++
  } catch { $err = $_.Exception.Message }   # the module list is briefly unavailable while the loader works
  if ($null -eq $painted -and (Test-Path "$log.startup")) { $painted = $sw.Elapsed.TotalSeconds }
  if ($null -ne $painted -and ($sw.Elapsed.TotalSeconds - $painted) -ge $ExtraSeconds) { break }
  Start-Sleep -Milliseconds 250
}
$exitedEarly = $p.HasExited
if (-not $p.HasExited) { $p.Kill() }

$shipped = @(Get-ChildItem $stage -Recurse -File -Filter *.dll | ForEach-Object { ConvertTo-RelPath $_.FullName $stage })
$sysDirs = @("$env:SystemRoot\System32", "$env:SystemRoot\SysWOW64", "$env:SystemRoot\WinSxS")
$res = Test-LoadTrace @($seen.Keys) $shipped $stage $sysDirs (Read-LoadAllowlist $AllowFile)
if ($null -eq $painted) { $res.ok = $false; $res.problems += 'the app never painted during the trace (not measured)' }
if ($samples -lt 3) { $res.ok = $false; $res.problems += "only $samples module snapshot(s) were readable ($err)" }

$out = [ordered]@{ ok = $res.ok; problems = $res.problems; snapshots = $samples; first_paint_s = $painted; exited_before_end = $exitedEarly
  shipped_dlls = $shipped.Count; loaded_from_stage = $res.loaded_in_stage.Count; unloaded = $res.unloaded; allowlisted_unloaded = $res.allowlisted_unloaded
  unexpected = $res.unexpected; loaded_modules = @($seen.Keys | Sort-Object) }
[IO.File]::WriteAllText((Join-Path $OutDir 'loadtrace.json'), ($out | ConvertTo-Json -Depth 6), (New-Object Text.UTF8Encoding($false)))
$md = @('### Load trace of the staged app', '', "shipped DLLs: $($shipped.Count), loaded from the staged tree: $($res.loaded_in_stage.Count), snapshots: $samples, first paint at $painted s", '')
$md += $(if ($res.ok) { '**PASS**: every shipped DLL is loaded, nothing loads from outside the tree.' } else { '**FAIL**' })
foreach ($x in $res.problems) { $md += "- $x" }
foreach ($a in $res.allowlisted_unloaded) { $md += "- allowlisted, not loaded: $($a.path) ($($a.reason))" }
$md -join "`n" | Out-File -Encoding utf8 (Join-Path $OutDir 'loadtrace.md')
if ($env:GITHUB_STEP_SUMMARY) { $md -join "`n" | Out-File -Append -Encoding utf8 $env:GITHUB_STEP_SUMMARY }
$md | ForEach-Object { Write-Host $_ }
$res.loaded_in_stage | ForEach-Object { Write-Host "  loaded: $_" }
if (-not $res.ok) { exit 1 }
exit 0
