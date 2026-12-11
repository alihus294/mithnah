; Mithnah installer (Phase 1 skeleton). Per-user, no elevation: installs to %LOCALAPPDATA%\Programs\Mithnah. Silent: Mithnah-setup.exe /S
; Build: makensis /DSRCDIR=<staged folder> /DVERSION=<x.y.z> /DOUTFILE=<installer.exe> packaging\nsis\mithnah.nsi
; Staged folder layout (built by CI): launcher.exe + app\mithnah.exe + app\<Qt and MinGW DLLs, plugins>. `app\` is swapped as a whole
; by the updater (Phase 6), so everything the app needs lives inside it; user data lives in %APPDATA%\Mithnah and is never touched here.
; Not here yet (Phase 6 ship path): Windows Firewall rule (one elevation), HKCU Run autostart, update journal.
Unicode true
!ifndef SRCDIR
  !error "pass /DSRCDIR=<folder with launcher.exe and app\>"
!endif
!ifndef VERSION
  !define VERSION "0.0.0"
!endif
!ifndef OUTFILE
  !define OUTFILE "Mithnah-setup.exe"
!endif

Name "Mithnah"
OutFile "${OUTFILE}"
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\Mithnah"
SetCompressor /SOLID lzma
SetCompressorDictSize 32
SetDatablockOptimize on
CRCCheck on
ShowInstDetails nevershow
ShowUninstDetails nevershow
AutoCloseWindow true

VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "Mithnah"
VIAddVersionKey "LegalCopyright" "MIT License"
VIAddVersionKey "FileDescription" "Mithnah installer"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"

!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Mithnah"

Page directory
Page instfiles
UninstPage instfiles

Section "Install"
  SetOutPath "$INSTDIR"
  File /r "${SRCDIR}\*.*"
  WriteUninstaller "$INSTDIR\uninstall.exe"
  CreateShortCut "$SMPROGRAMS\Mithnah.lnk" "$INSTDIR\launcher.exe" "" "$INSTDIR\launcher.exe" 0
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayName" "Mithnah"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINST_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKCU "${UNINST_KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegStr HKCU "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  ; Remove only what we installed (the user may have picked a shared folder with /D=). User data in %APPDATA%\Mithnah stays.
  Delete "$SMPROGRAMS\Mithnah.lnk"
  RMDir /r "$INSTDIR\app"
  Delete "$INSTDIR\launcher.exe"
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${UNINST_KEY}"
SectionEnd
