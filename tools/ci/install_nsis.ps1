<#
 Installs the pinned NSIS (tools/ci/nsis-pin.json, ruling 164) into a folder and prints / exports its path. The download is refused unless its SHA-256 equals
 the pin, and the unpacked makensis.exe must report exactly the pinned version. Used by ci.yml and release.yml, so the installer that is tested is the
 installer that ships, built by the NSIS that was audited, not by whatever the runner image carries.
 Usage: pwsh tools/ci/install_nsis.ps1 [-Dest <folder>] [-Pin <pin.json>] [-Zip <local zip instead of the download: tests only>]
 On GitHub Actions the folder is appended to GITHUB_ENV as NSIS_DIR. Exit code 1 on any mismatch.
#>
param(
  [string]$Dest = '',
  [string]$Pin = '',
  [string]$Zip = ''
)
$ErrorActionPreference = 'Stop'
if (-not $Pin) { $Pin = Join-Path $PSScriptRoot 'nsis-pin.json' }
$p = Get-Content $Pin -Raw | ConvertFrom-Json
if (-not $Dest) { $Dest = Join-Path ($(if ($env:RUNNER_TEMP) { $env:RUNNER_TEMP } else { [IO.Path]::GetTempPath() })) 'nsis-pinned' }

function Test-NsisZipHash([string]$File, [string]$Want) {
  return ((Get-FileHash $File -Algorithm SHA256).Hash.ToLowerInvariant() -eq $Want.ToLowerInvariant())
}
if ($MyInvocation.InvocationName -eq '.') { return }   # dot-sourced by the self-test: functions only

New-Item -ItemType Directory -Force $Dest | Out-Null
$archive = Join-Path $Dest 'nsis.zip'
if ($Zip) { Copy-Item $Zip $archive -Force }
else { Invoke-WebRequest -Uri $p.url -OutFile $archive -MaximumRedirection 5 -UseBasicParsing }
if (-not (Test-NsisZipHash $archive $p.sha256)) {
  $got = (Get-FileHash $archive -Algorithm SHA256).Hash.ToLowerInvariant()
  Remove-Item $archive -Force
  Write-Host "NSIS: FAIL - the download has SHA-256 $got, the pin says $($p.sha256): refused"
  exit 1
}
$tree = Join-Path $Dest 'tree'
Remove-Item $tree -Recurse -Force -ErrorAction SilentlyContinue
Expand-Archive -Path $archive -DestinationPath $tree -Force
$dir = Join-Path $tree "nsis-$($p.version)"
$mk = Join-Path $dir 'makensis.exe'
if (-not (Test-Path $mk)) { Write-Host "NSIS: FAIL - $mk is not in the archive"; exit 1 }
$ver = (& $mk '/VERSION' | Out-String).Trim()
if ($ver -ne "v$($p.version)") { Write-Host "NSIS: FAIL - makensis reports '$ver', the pin says v$($p.version)"; exit 1 }
Write-Host "NSIS $ver from the official download, SHA-256 $($p.sha256) verified: $dir"
if ($env:GITHUB_ENV) { "NSIS_DIR=$dir" | Out-File -Append -Encoding utf8 $env:GITHUB_ENV }
exit 0
