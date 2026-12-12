<#
 Stages the shipped tree: launcher.exe + app\mithnah.exe + the Qt/MinGW DLLs and plugins the app needs (work order 6C; one script for ci.yml AND
 release.yml, so the release ships exactly the tree CI tested). PowerShell 7 (pwsh) or Windows PowerShell 5.1.
   pwsh tools/ci/stage.ps1 [-BuildDir build] [-StageDir stage] [-ContentPack content.pack]
 What lands where (the app resolves its content folder as <folder of mithnah.exe>\content: app/wall/wall_data.cpp, app/library/content_paths.cpp,
 app/onboarding/hub.cpp):
   app\content\content.pack     the deck pack (-ContentPack)
   app\content\data\           content/data of the source tree (regions, events, cities, display order, aliases, tasbih, auto-content, ...)
   app\content\tz\             content/tz (TZif files + manifest.json)
   app\licenses\               the licence notices of packaging/licenses/manifest.json (tools/ci/licences.py: Qt LGPLv3 text and source offer,
                                fonts, GeoNames, the GCC/MinGW runtime and every vendored library, each from its own licence file)
 Everything sits under app\, so the launcher's tree manifest (tools/ci/tree_manifest.ps1) and the update packages cover it. The step that follows
 in ci.yml and release.yml is   python tools/ci/check_stage.py stage --pack content.pack --pe-imports   (see that script): it fails when any file
 the app needs is missing.
 Needs QT_ROOT_DIR (Qt 5.15.2 win32_mingw81) and MINGW_BIN (MinGW 8.1 bin folder) in the environment, like the windows job sets them.
 What stays is decided by two things: windeployqt (the exe's import table) minus the plugin folders pruned below, and the load trace
 (tools/ci/loadtrace.ps1), which fails CI when a shipped DLL is never loaded or when something loads from outside the staged tree.
#>
param(
  [string]$BuildDir = 'build',
  [string]$StageDir = 'stage',
  [string]$ContentPack = '',
  # Where the app looks for the pack: <folder of mithnah.exe>\content\content.pack (app/library/content_paths.cpp).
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
# The data files and the time-zone files the app reads next to the pack, and the licence notices. Both are copied whole (the check in
# tools/ci/check_stage.py compares them with the source tree byte for byte).
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$null = New-Item -ItemType Directory -Force "$StageDir/app/content"
foreach ($sub in 'data', 'tz') {
  Copy-Item (Join-Path $repo "content/$sub") "$StageDir/app/content/$sub" -Recurse
  "content/$sub -> $StageDir/app/content/$sub"
}
$py = Get-Command python -ErrorAction SilentlyContinue
if (-not $py) { $py = Get-Command python3 -ErrorAction SilentlyContinue }
if (-not $py) { throw 'python not found: needed for tools/ci/licences.py (the licence notices are part of the shipped tree)' }
& $py.Source (Join-Path $PSScriptRoot 'licences.py') stage --repo $repo --dest "$StageDir/app/licenses"
if ($LASTEXITCODE) { throw "licences.py stage failed ($LASTEXITCODE)" }
$root = (Resolve-Path $StageDir).Path
Get-ChildItem $StageDir -Recurse -File | ForEach-Object { '{0,10:N0}  {1}' -f $_.Length, $_.FullName.Substring($root.Length + 1) }
$sz = (Get-ChildItem $StageDir -Recurse -File | Measure-Object Length -Sum).Sum
"staged bytes: $sz ($([math]::Round($sz/1MB,2)) MB)"
