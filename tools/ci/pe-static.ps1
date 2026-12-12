# Static facts of a 32-bit or 64-bit PE file, read with plain .NET (no tools, Windows PowerShell 5.1 and PowerShell 7, any OS).
# Dot-sourced by coldstart.ps1 (the launcher gate, ruling 39) and by its self-test.
#   Get-PeStatic <path> -> @{ size_bytes; imports = load-time DLL names (lower case, sorted, unique); delay_imports = delay-load DLL names; error }
# The load-time imports are the import directory: every DLL in it is loaded BEFORE the first instruction of the program runs. The delay-load directory
# (index 13) is loaded on the first call and does not count. A file that is not a readable PE gives { error } and nothing else.
function Get-PeStatic([string]$Path) {
  try {
    $b = [IO.File]::ReadAllBytes($Path)
    $size = [int64]$b.Length
    if ($b.Length -lt 0x100 -or $b[0] -ne 0x4D -or $b[1] -ne 0x5A) { return [ordered]@{ error = "not a PE file: $Path"; size_bytes = $size } }
    $pe = [BitConverter]::ToInt32($b, 0x3C)
    if ($pe -lt 0 -or ($pe + 0x18) -gt $b.Length -or [BitConverter]::ToUInt32($b, $pe) -ne 0x00004550) { return [ordered]@{ error = "no PE signature: $Path"; size_bytes = $size } }
    $nsec = [BitConverter]::ToUInt16($b, $pe + 6)
    $optSize = [BitConverter]::ToUInt16($b, $pe + 20)
    $opt = $pe + 24
    $magic = [BitConverter]::ToUInt16($b, $opt)
    if ($magic -eq 0x10B) { $dirBase = $opt + 96 } elseif ($magic -eq 0x20B) { $dirBase = $opt + 112 } else { return [ordered]@{ error = "unknown optional header magic $magic"; size_bytes = $size } }
    $nDirs = [BitConverter]::ToUInt32($b, $dirBase - 4)
    $secBase = $opt + $optSize
    $secs = @()
    for ($i = 0; $i -lt $nsec; $i++) {
      $o = $secBase + 40 * $i
      $secs += , @([BitConverter]::ToUInt32($b, $o + 12), [BitConverter]::ToUInt32($b, $o + 8), [BitConverter]::ToUInt32($b, $o + 20), [BitConverter]::ToUInt32($b, $o + 16))  # va, vsize, rawptr, rawsize
    }
    $rva2off = {
      param([uint32]$rva)
      foreach ($s in $secs) {
        $len = [Math]::Max([uint32]$s[1], [uint32]$s[3])
        if ($rva -ge $s[0] -and $rva -lt ($s[0] + $len)) { return [int64]($rva - $s[0] + $s[2]) }
      }
      return [int64]-1
    }
    $cstr = {
      param([int64]$off)
      $e = $off; while ($e -lt $b.Length -and $b[$e] -ne 0) { $e++ }
      return [Text.Encoding]::ASCII.GetString($b, [int]$off, [int]($e - $off)).ToLowerInvariant()
    }
    $names = @(); $delay = @()
    if ($nDirs -gt 1) {                                   # import directory: 20-byte descriptors, Name at +12, ends with an all-zero one
      $rva = [BitConverter]::ToUInt32($b, $dirBase + 8)
      if ($rva -ne 0) {
        $off = & $rva2off $rva
        if ($off -lt 0) { return [ordered]@{ error = 'import directory outside every section'; size_bytes = $size } }
        while (($off + 20) -le $b.Length) {
          $nameRva = [BitConverter]::ToUInt32($b, [int]$off + 12)
          if ($nameRva -eq 0) { break }
          $no = & $rva2off $nameRva
          if ($no -lt 0) { return [ordered]@{ error = 'an import name lies outside every section'; size_bytes = $size } }
          $names += (& $cstr $no)
          $off += 20
        }
      }
    }
    if ($nDirs -gt 13) {                                  # delay-load directory: 32-byte descriptors, DllNameRVA at +4 (RVA form; attributes bit 0 set)
      $rva = [BitConverter]::ToUInt32($b, $dirBase + 13 * 8)
      if ($rva -ne 0) {
        $off = & $rva2off $rva
        while ($off -ge 0 -and ($off + 32) -le $b.Length) {
          $attr = [BitConverter]::ToUInt32($b, [int]$off)
          $nameRva = [BitConverter]::ToUInt32($b, [int]$off + 4)
          if ($nameRva -eq 0) { break }
          $no = & $rva2off $nameRva
          if ($no -lt 0) { break }
          $delay += (& $cstr $no)
          $off += 32
        }
      }
    }
    return [ordered]@{ size_bytes = $size; imports = @($names | Sort-Object -Unique); delay_imports = @($delay | Sort-Object -Unique); error = $null }
  } catch {
    return [ordered]@{ error = ('cannot read {0}: {1}' -f $Path, $_.Exception.Message); size_bytes = $null }
  }
}
