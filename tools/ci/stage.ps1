<#
 Stages the shipped tree: launcher.exe + app\mithnah.exe + the Qt/MinGW DLLs and plugins the app needs (work order 6C; one script for ci.yml AND
 release.yml, so the release ships exactly the tree CI tested). PowerShell 7 (pwsh) or Windows PowerShell 5.1.
   pwsh tools/ci/stage.ps1 [-BuildDir build] [-StageDir stage] [-ContentPack content.pack]
 Needs QT_ROOT_DIR (Qt 5.15.2 win32_mingw81) and MINGW_BIN (MinGW 8.1 bin folder) in the environment, like the windows job sets them.
 What stays is decided by two things: windeployqt (the exe's import table) minus the plugin folders pruned below, and the load trace
 (tools/ci/loadtrace.ps1), which fails CI when a shipped DLL is never loaded or when something loads from outside the staged tree.
#>
param(
  [string]$BuildDir = 'build',
  [string]$StageDir = 'stage',
  [string]$ContentPack = '',
  # Where the app looks for the content pack inside app\ is 4-0's decision (core/content/pack_reader); until it lands this is an assumption.
  [string]$ContentPackDest = 'content\content.pack',
  [string]$QtRoot = $env:QT_ROOT_DIR,
  [string]$MingwBin = $env:MINGW_BIN
)
$ErrorActionPreference = 'Stop'
if (-not $QtRoot -or -not (Test-Path $QtRoot)) { throw "QT_ROOT_DIR is not set or does not exist: '$QtRoot'" }
if (-not $MingwBin -or -not (Test-Path $MingwBin)) { throw "MINGW_BIN is not set or does not exist: '$MingwBin'" }
$env:PATH = "$MingwBin;$QtRoot\bin;$env:PATH"

# Plugin folders windeployqt copies that this app never loads (Qt 5.15's windeployqt has no --skip-plugin-types; that is Qt 6). Files in the
# folders that stay are not modified. Do NOT pass --release to windeployqt: the official MinGW plugin DLLs carry symbols, so windeployqt
# classes them "debug" and --release then finds no platform plugin.
$PruneDirs = 'imageformats', 'iconengines', 'generic', 'bearer', 'platformthemes', 'platforminputcontexts'
$RuntimeDlls = 'libgcc_s_dw2-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll'

if (Test-Path $StageDir) { Remove-Item -Recurse -Force $StageDir }
$null = New-Item -ItemType Directory -Force "$StageDir/app"
Copy-Item "$BuildDir/launcher/launcher.exe" "$StageDir/"
Copy-Item "$BuildDir/app/mithnah.exe" "$StageDir/app/"
windeployqt --no-translations --no-opengl-sw --no-angle --no-system-d3d-compiler --no-svg --dir "$StageDir/app" "$StageDir/app/mithnah.exe"
if ($LASTEXITCODE) { throw "windeployqt failed ($LASTEXITCODE)" }
foreach ($d in $PruneDirs) {
  if (Test-Path "$StageDir/app/$d") { "pruning $StageDir/app/$d"; Remove-Item -Recurse -Force "$StageDir/app/$d" }
}
foreach ($d in $RuntimeDlls) {
  if (-not (Test-Path "$StageDir/app/$d")) { "copying $d from MinGW"; Copy-Item "$MingwBin/$d" "$StageDir/app/" }
}
if ($ContentPack) {
  $dest = Join-Path "$StageDir/app" $ContentPackDest
  $null = New-Item -ItemType Directory -Force (Split-Path $dest)
  Copy-Item $ContentPack $dest
  "content pack -> $dest"
}
$root = (Resolve-Path $StageDir).Path
Get-ChildItem $StageDir -Recurse -File | ForEach-Object { '{0,10:N0}  {1}' -f $_.Length, $_.FullName.Substring($root.Length + 1) }
$sz = (Get-ChildItem $StageDir -Recurse -File | Measure-Object Length -Sum).Sum
"staged bytes: $sz ($([math]::Round($sz/1MB,2)) MB)"
