<#
 Builds the installer with NSIS (work order 6C; shared by ci.yml and release.yml). PowerShell 7 or Windows PowerShell 5.1, any OS with makensis.
   pwsh tools/ci/build_installer.ps1 -StageDir stage -OutFile Mithnah-setup.exe [-Version 0.1.0]
 The version defaults to the one in CMakeLists.txt (project(Mithnah VERSION x.y.z)). The .nsi holds Arabic text in UTF-8 without BOM, so the
 input charset is passed explicitly (NSIS 3.07+): a makensis without the flag would produce a garbled UI, so a failure here is a real failure.
#>
param(
  [string]$StageDir = 'stage',
  [string]$OutFile = 'Mithnah-setup.exe',
  [string]$Version = '',
  [string]$Makensis = ''
)
$ErrorActionPreference = 'Stop'
$repo = Resolve-Path (Join-Path $PSScriptRoot '..\..')
if (-not $Version) {
  $m = [regex]::Match((Get-Content (Join-Path $repo 'CMakeLists.txt') -Raw), 'project\(Mithnah VERSION ([0-9]+\.[0-9]+\.[0-9]+)')
  if (-not $m.Success) { throw 'cannot read the project version from CMakeLists.txt' }
  $Version = $m.Groups[1].Value
}
if ($Version -notmatch '^[0-9]+\.[0-9]+\.[0-9]+$') { throw "version '$Version' is not x.y.z" }
if (-not $Makensis) {
  $cmd = Get-Command makensis -ErrorAction SilentlyContinue
  if ($cmd) { $Makensis = $cmd.Source }
  elseif (Test-Path 'C:\Program Files (x86)\NSIS\makensis.exe') { $Makensis = 'C:\Program Files (x86)\NSIS\makensis.exe' }
  else { throw 'makensis not found (PATH or C:\Program Files (x86)\NSIS)' }
}
foreach ($f in 'launcher.exe', 'app/mithnah.exe') { if (-not (Test-Path (Join-Path $StageDir $f))) { throw "$StageDir/$f missing: not a staged tree" } }
$stage = (Resolve-Path $StageDir).Path
$out = [IO.Path]::GetFullPath((Join-Path (Get-Location).Path $OutFile))
& $Makensis /V2 /INPUTCHARSET UTF8 "/DSRCDIR=$stage" "/DVERSION=$Version" "/DOUTFILE=$out" (Join-Path $repo 'packaging/nsis/mithnah.nsi')
if ($LASTEXITCODE) { throw "makensis failed ($LASTEXITCODE)" }
'{0:N0} bytes  {1}  (version {2})' -f (Get-Item $out).Length, $out, $Version
