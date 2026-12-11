; Phase 0b footprint spike installer for hello-wall.
; Build: makensis /DSRCDIR=<deployed folder> /DOUTFILE=<installer.exe> packaging\nsis\spike.nsi
; Per-user install (no elevation) to %LOCALAPPDATA%\Programs\MithnahSpike; /S for silent.
Unicode true
!ifndef SRCDIR
  !error "pass /DSRCDIR=<folder with hello-wall.exe and the deployed Qt files>"
!endif
!ifndef OUTFILE
  !define OUTFILE "MithnahSpike-setup.exe"
!endif

Name "Mithnah Spike"
OutFile "${OUTFILE}"
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\MithnahSpike"
SetCompressor /SOLID lzma
SetCompressorDictSize 32
SetDatablockOptimize on
CRCCheck on
ShowInstDetails nevershow
ShowUninstDetails nevershow
AutoCloseWindow true

!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\MithnahSpike"

Page directory
Page instfiles
UninstPage instfiles

Section "Install"
  SetOutPath "$INSTDIR"
  File /r "${SRCDIR}\*.*"
  WriteUninstaller "$INSTDIR\uninstall.exe"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayName" "Mithnah Spike"
  WriteRegStr HKCU "${UNINST_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKCU "${UNINST_KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegStr HKCU "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  RMDir /r "$INSTDIR"
  DeleteRegKey HKCU "${UNINST_KEY}"
SectionEnd
