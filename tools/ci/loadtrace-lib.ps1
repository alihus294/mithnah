# Pure functions of the load trace (work order 6C, ruling 2 "ship only DLLs/plugins actually loaded"). Dot-sourced by loadtrace.ps1 and by
# tools/ci/test/loadtrace.tests.ps1. No OS access here, so the comparison is testable anywhere PowerShell runs.

# Paths are compared case-insensitively with forward slashes, relative to a root.
function ConvertTo-RelPath([string]$Full, [string]$Root) {
  $f = ($Full -replace '\\', '/').TrimEnd('/')
  $r = ($Root -replace '\\', '/').TrimEnd('/')
  if ($f.StartsWith($r + '/', [StringComparison]::OrdinalIgnoreCase)) { return $f.Substring($r.Length + 1) }
  return $null
}

# The allowlist file: one rule per line, "<relative path or glob> # reason"; blank lines and lines starting with # are ignored. A shipped
# DLL that is not loaded in the trace is only acceptable when a rule names it AND gives a reason.
function Read-LoadAllowlist([string]$Path) {
  $rules = @()
  if (-not (Test-Path $Path)) { return $rules }
  foreach ($line in (Get-Content $Path)) {
    $t = $line.Trim()
    if (-not $t -or $t.StartsWith('#')) { continue }
    $i = $t.IndexOf('#')
    if ($i -lt 0) { throw "allowlist rule without a reason (add '# why'): $t" }
    $pat = $t.Substring(0, $i).Trim()
    $why = $t.Substring($i + 1).Trim()
    if (-not $pat -or -not $why) { throw "allowlist rule without a pattern or a reason: $t" }
    $rules += [pscustomobject]@{ pattern = $pat; reason = $why }
  }
  return $rules
}

# $Loaded: full paths of every module seen in the process (union of all samples). $Shipped: relative paths (to the stage root) of every
# .dll in the staged tree. $StageApp: the staged app folder (full path). $SystemDirs: folders the OS may load from.
# Returns an object: ok, problems[], unloaded[] (shipped, never loaded, not allowlisted), unexpected[] (loaded from outside the tree and
# outside the system folders), allowlisted_unloaded[] (with reason).
function Test-LoadTrace($Loaded, $Shipped, [string]$StageRoot, $SystemDirs, $Allow) {
  $problems = @()
  $rel = @{}
  $unexpected = @()
  foreach ($m in @($Loaded)) {
    $r = ConvertTo-RelPath $m $StageRoot
    if ($null -ne $r) { $rel[$r.ToLowerInvariant()] = $true; continue }
    $sys = $false
    foreach ($d in @($SystemDirs)) { if ($null -ne (ConvertTo-RelPath $m $d)) { $sys = $true; break } }
    if (-not $sys) { $unexpected += $m }
  }
  # the trace must have seen the toolkit itself, otherwise "nothing unexpected" proves nothing
  foreach ($must in 'app/mithnah.exe', 'app/qt5core.dll', 'app/qt5gui.dll', 'app/qt5widgets.dll', 'app/platforms/qwindows.dll') {
    if (-not $rel.ContainsKey($must)) { $problems += "trace is not trustworthy: $must was not seen among the loaded modules" }
  }
  $unloaded = @(); $allowed = @()
  foreach ($s in @($Shipped)) {
    if ($rel.ContainsKey($s.ToLowerInvariant())) { continue }
    $hit = $null
    foreach ($a in @($Allow)) { if ($s -like $a.pattern) { $hit = $a; break } }
    if ($hit) { $allowed += [pscustomobject]@{ path = $s; reason = $hit.reason } } else { $unloaded += $s }
  }
  if ($unexpected.Count) { $problems += ("loaded from outside the staged tree and the system folders: " + ($unexpected -join '; ')) }
  if ($unloaded.Count) { $problems += ("shipped but never loaded (prune it, or allowlist it with a reason in tools/ci/loadtrace-allow.txt): " + ($unloaded -join '; ')) }
  return [pscustomobject]@{ ok = ($problems.Count -eq 0); problems = $problems; unloaded = $unloaded; unexpected = $unexpected; allowlisted_unloaded = $allowed; loaded_in_stage = @($rel.Keys | Sort-Object) }
}
