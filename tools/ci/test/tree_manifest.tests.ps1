# Self-test of tools/ci/tree_manifest.ps1:  pwsh -NoProfile -File tools/ci/test/tree_manifest.tests.ps1
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tree_manifest.ps1')
$fails = 0
function Assert([bool]$ok, [string]$what) { if ($ok) { Write-Host "  ok   $what" } else { Write-Host "  FAIL $what"; $script:fails++ } }
$tmp = Join-Path ([IO.Path]::GetTempPath()) ('tm-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Force (Join-Path $tmp 'platforms')
[IO.File]::WriteAllBytes((Join-Path $tmp 'b.dll'), [byte[]](1, 2, 3))
[IO.File]::WriteAllBytes((Join-Path $tmp 'A.exe'), [byte[]](65))
[IO.File]::WriteAllBytes((Join-Path $tmp 'platforms\q.dll'), [byte[]]@())
'stale' | Out-File (Join-Path $tmp '.mithnah-tree')
$t = Get-TreeManifestText $tmp '1.2.3'
$lines = $t -split "`n"
Assert ($lines[0] -eq 'mithnah-tree 1' -and $lines[1] -eq 'version 1.2.3') 'header and version'
Assert ($lines[2] -like 'file * 1 A.exe' -and $lines[3] -like 'file * 3 b.dll' -and $lines[4] -like 'file * 0 platforms/q.dll') 'ordinal order, sizes, / separators'
Assert ($lines.Count -eq 6 -and $lines[5] -eq '') 'three files, LF only, final newline, the old manifest is not listed'
Assert ($lines[2] -match '^file [0-9a-f]{128} ') 'sha512 is 128 lowercase hex digits'
$threw = $false; try { Get-TreeManifestText $tmp 'bad version!' | Out-Null } catch { $threw = $true }
Assert $threw 'an invalid version is refused'
Remove-Item -Recurse -Force $tmp
if ($fails) { Write-Host "$fails assertion(s) FAILED"; exit 1 }
Write-Host 'tree_manifest self-test: all assertions passed'
exit 0
