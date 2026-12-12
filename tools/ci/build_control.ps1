<#
 Builds the cold-splash CONTROL program (tools/ci/control/splash_control.c, PHASE7-RULINGS-1 ruling 3) with the compiler and the flags of
 launcher.exe: MinGW 8.1 (32-bit), Release (-O3 -DNDEBUG), the Windows 7 SP1 floor defines, -march=i686 -msse2 -mfpmath=sse -ffp-contract=off,
 -Wall -Wextra -Werror, -municode, fully static, PE OS/subsystem 6.1, DEP + ASLR, stripped (CI configures with -DCMAKE_EXE_LINKER_FLAGS=-s).
 The output goes OUTSIDE the build tree and the staged tree on purpose: it is a measuring tool and is never staged, packed or shipped
 (tools/ci/coldstart.ps1 refuses a control exe that sits inside the staged tree).
   pwsh -File tools/ci/build_control.ps1 -Gcc "$env:MINGW_BIN/gcc.exe" -OutDir ci-control
 -Gcc may also be a cross compiler (i686-w64-mingw32-gcc) for a compile check on Linux; the 32-bit MinGW 8.1 of CI is the reference.
#>
param(
  [Parameter(Mandatory = $true)][string]$Gcc,
  [string]$OutDir = 'ci-control',
  [string]$Source = (Join-Path $PSScriptRoot 'control/splash_control.c')
)
$ErrorActionPreference = 'Stop'
$null = New-Item -ItemType Directory -Force -Path $OutDir
$out = Join-Path (Resolve-Path $OutDir).Path 'splash_control.exe'
$flags = @(
  '-O3', '-DNDEBUG', '-Wall', '-Wextra', '-Werror',
  '-D_WIN32_WINNT=0x0601', '-DWINVER=0x0601', '-DNTDDI_VERSION=0x06010000', '-DUNICODE', '-D_UNICODE',
  '-march=i686', '-msse2', '-mfpmath=sse', '-ffp-contract=off',
  '-municode', '-mwindows', '-static', '-static-libgcc', '-s',
  '-Wl,--major-subsystem-version,6', '-Wl,--minor-subsystem-version,1', '-Wl,--major-os-version,6', '-Wl,--minor-os-version,1',
  '-Wl,--nxcompat', '-Wl,--dynamicbase')
& $Gcc @flags -o $out $Source
if ($LASTEXITCODE) { throw "control program: compile/link failed ($LASTEXITCODE)" }
$len = (Get-Item $out).Length
Write-Host "control program built: $out ($len bytes)"
if ($len -le 0) { throw 'control program: empty output' }
