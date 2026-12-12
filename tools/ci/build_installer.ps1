<#
 Builds the installer with NSIS (work order 6C; shared by ci.yml and release.yml). PowerShell 7 or Windows PowerShell 5.1, any OS with makensis.
   pwsh tools/ci/build_installer.ps1 -StageDir stage -OutFile Mithnah-setup.exe [-Version 0.1.0]
 The version defaults to the one in CMakeLists.txt (project(Mithnah VERSION x.y.z)). The .nsi holds Arabic text in UTF-8 without BOM, so the
 input charset is passed explicitly (NSIS 3.07+): a makensis without the flag would produce a garbled UI, so a failure here is a real failure.
 The installed app\ gets the launcher's tree manifest (app\.mithnah-tree, tools/ci/tree_manifest.ps1): written into the staged tree for the
 makensis run only and removed again, so the staged tree (and the .mup packages built from it) stay without it.
 Before makensis runs, tools/ci/check_stage.py checks the staged tree (every file the app needs, content/data and content/tz identical to the source,
 the licence notices) AND that the tree manifest lists all of it: an installer is never built from an incomplete tree. -SkipStageCheck is for a
 stand-in tree in a test of the installer itself (the installer lifecycle tests), never for CI or a release.
#>
param(
  [string]$StageDir = 'stage',
  [string]$OutFile = 'Mithnah-setup.exe',
  [string]$Version = '',
  [string]$Makensis = '',
  [switch]$NoTreeManifest,
  [switch]$SkipStageCheck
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
$manifest = Join-Path $stage 'app\.mithnah-tree'
try {
  if (-not $NoTreeManifest) { & (Join-Path $PSScriptRoot 'tree_manifest.ps1') -Dir (Join-Path $stage 'app') -Version $Version }
  if (-not $SkipStageCheck) {
    $py = Get-Command python -ErrorAction SilentlyContinue
    if (-not $py) { $py = Get-Command python3 -ErrorAction SilentlyContinue }
    if (-not $py) { throw 'python not found: needed for tools/ci/check_stage.py (use -SkipStageCheck only for a stand-in tree)' }
    $chk = @((Join-Path $PSScriptRoot 'check_stage.py'), $stage, '--repo', $repo.Path)
    if (-not $NoTreeManifest) { $chk += '--tree' }
    & $py.Source @chk
    if ($LASTEXITCODE) { throw "the staged tree is incomplete (check_stage.py exit code $LASTEXITCODE): no installer built" }
  }
  & $Makensis /V2 /INPUTCHARSET UTF8 "/DSRCDIR=$stage" "/DVERSION=$Version" "/DOUTFILE=$out" (Join-Path $repo 'packaging/nsis/mithnah.nsi')
  if ($LASTEXITCODE) { throw "makensis failed ($LASTEXITCODE)" }
} finally {
  if (Test-Path $manifest) { Remove-Item $manifest -Force }
}
'{0:N0} bytes  {1}  (version {2})' -f (Get-Item $out).Length, $out, $Version
