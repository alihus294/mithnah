<#
 Writes the launcher's tree manifest (launcher/README.md section 2) for a folder: <Dir>\.mithnah-tree
   pwsh tools/ci/tree_manifest.ps1 -Dir stage\app -Version 0.1.0
 UTF-8 without BOM, LF, "mithnah-tree 1" / "version V" / "file <sha512> <size> <path>" with '/' separators, sorted by path (ordinal).
 build_installer.ps1 puts this file into the installed app\ so that the first update's rollback source (app.old\) can be verified like any
 tree the launcher built itself. The .mup packages are built from the tree WITHOUT this file (tools/update refuses that path).
 Function Get-TreeManifestText is dot-sourceable for the self-test (tools/ci/test/tree_manifest.tests.ps1).
#>
param([string]$Dir = '', [string]$Version = '')
$ErrorActionPreference = 'Stop'

function Get-TreeManifestText([string]$Root, [string]$Version) {
  if ($Version -notmatch '^[0-9A-Za-z.+-]{1,32}$') { throw "version '$Version' is not valid for a tree manifest" }
  $rootFull = (Resolve-Path $Root).Path.TrimEnd('\', '/')
  $files = @(Get-ChildItem -LiteralPath $rootFull -Recurse -File -Force | Where-Object { $_.Name -ne '.mithnah-tree' })
  if ($files.Count -eq 0) { throw "no files under $rootFull" }
  $rows = foreach ($f in $files) {
    $rel = $f.FullName.Substring($rootFull.Length + 1) -replace '\\', '/'
    [pscustomobject]@{ rel = $rel; sha = (Get-FileHash -LiteralPath $f.FullName -Algorithm SHA512).Hash.ToLowerInvariant(); size = $f.Length }
  }
  $sorted = [string[]]@($rows | ForEach-Object { $_.rel })
  [Array]::Sort($sorted, [StringComparer]::Ordinal)
  $byRel = @{}; foreach ($r in $rows) { $byRel[$r.rel] = $r }
  $sb = New-Object System.Text.StringBuilder
  [void]$sb.Append("mithnah-tree 1`nversion $Version`n")
  foreach ($rel in $sorted) { $r = $byRel[$rel]; [void]$sb.Append("file $($r.sha) $($r.size) $rel`n") }
  return $sb.ToString()
}

if ($MyInvocation.InvocationName -eq '.') { return }
if (-not $Dir -or -not $Version) { throw 'usage: tree_manifest.ps1 -Dir <app folder> -Version <x.y.z>' }
$text = Get-TreeManifestText $Dir $Version
$out = Join-Path (Resolve-Path $Dir).Path '.mithnah-tree'
[IO.File]::WriteAllText($out, $text, (New-Object Text.UTF8Encoding($false)))
"wrote $out ($(($text -split "`n").Count - 3) files)"
