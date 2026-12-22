; Mithnah installer (work order 6C). Per-user, no elevation for the install itself: installs to %LOCALAPPDATA%\Programs\Mithnah.
; Silent: Mithnah-setup.exe /S            Silent + firewall rule (one UAC prompt, or none when the session is already elevated): /S /FIREWALL
; Build (UTF-8 source with Arabic strings, so the charset flag is mandatory; tools/ci/build_installer.ps1 does it):
;   makensis /INPUTCHARSET UTF8 /DSRCDIR=<staged folder> /DVERSION=<x.y.z> /DOUTFILE=<installer.exe> packaging\nsis\mithnah.nsi
; Exit codes (silent mode; interactive installs show an Arabic message first): 0 ok; 2 app\ could not be removed after 10 s (the app or something else holds a
; file in it); 3 custom folder refused (not empty and not ours); 4 a leftover of an interrupted update (app.new, app.failed, update\ with its journal and
; snapshot, app.old) could not be removed after 5 s of retries (PHASE7-RULINGS-2 ruling 51): nothing is installed over leftovers and app\ is not touched.
; Staged folder layout (built by tools/ci/stage.ps1): launcher.exe + app\mithnah.exe + app\<Qt and MinGW DLLs, plugins>.
;
; Rules this script keeps (DIRECTOR-VERDICT "Install and privilege model", PHASE4-6-ORDERS 6C):
;   * launcher.exe at the root, everything the app needs inside app\ (the updater swaps app\ as a whole, so the exe path, the firewall
;     rule and the autostart entry stay valid).
;   * Upgrade over an existing install: the running launcher and app are stopped (first by the launcher's stop event, then by taskkill), app\ is removed
;     COMPLETELY before the new files go in (an overlay would leave stale DLLs and defeat the trimmed DLL set), leftovers of an
;     interrupted update (app.new, app.old, app.failed, update\) are removed, the install folder of the previous install is reused. The leftovers go FIRST
;     (ruling 51: if one cannot be deleted after 5 s of retries the installer stops with a plain Arabic "close the app and try again" message, exit code 4,
;     and never installs over it); app\ is not touched before that, so the old app can still start after a refusal. Order: app.new, app.failed, update\
;     (journal, snapshot, staging) and only then app.old (the rollback copy a journal could still point to).
;   * Autostart: HKCU Run value "Mithnah" -> launcher.exe. Old Electron / Squirrel Run values are removed.
;   * Firewall: a SEPARATE elevated step (ShellExecute "runas" of cmd.exe -> netsh advfirewall). Allow inbound for app\mithnah.exe AND for
;     app.old\mithnah.exe (two rules of the same name: a rolled-back update runs the old version in place from app.old\), remote
;     address LocalSubnet, all profiles (a phone hotspot network is often classed public). The rule is deleted before it is added, so an
;     upgrade never duplicates it. Declining the prompt (or any failure) never fails the install: the outcome is written to
;     $INSTDIR\install-info.ini ([install] firewall=ok|declined|unconfirmed|skipped) where the app can read it for the pairing screen.
;     An interactive install looks at the rules first and asks (Arabic, Yes/No) only when they are missing, so a reinstall neither asks again nor
;     raises UAC (M7, UX-A11); a silent install adds the rule only with /FIREWALL.
;     The value always comes from LOOKING at the rules (netsh show rule, no elevation), never from the earlier value in the ini:
;       added and both rules confirmed = ok;  added but not confirmed = unconfirmed;
;       not added (no /FIREWALL, "No") or the prompt declined: both rules already there (an earlier install) = ok, else skipped / declined.
;     So a plain /S over an install whose rules still exist says ok (the pairing screen shows no hint), and over one whose rules are gone says skipped.
;   * A custom folder (/D=<folder>) is accepted only when it does not exist, is empty, or already is ours: it holds our marker file
;     (.mithnah-install, written first thing by this installer) or the registry says we installed there, or it has the shape of an earlier
;     install of ours (launcher.exe + app\mithnah.exe + uninstall.exe). Any other non-empty folder is refused BEFORE anything is stopped,
;     removed or written: exit code 3, a message (interactive), nothing changed. The default folder is exempt (it may hold the previous
;     Electron-era install, whose files are left alone: this installer only ever removes app\, app.new, app.old, app.failed, update\).
;   * Uninstall: removes only what this installer put down (never RMDir /r on $INSTDIR, the user may have chosen a shared folder with /D=),
;     removes the Run value, the shortcut and the uninstall key, and NEVER touches %APPDATA%\Mithnah (config, secrets, content, logs).
; The launcher's working folders (launcher/README.md section 1): app.new, app.old, app.failed and update\ (staging, journal, snapshot,
; bad-versions.txt, launcher.log). An install or upgrade removes all of them, so a stale journal or staged update can never act on the new
; tree; the uninstaller removes them too. app\.mithnah-tree (the tree manifest) is part of the staged files (tools/ci/build_installer.ps1).
Unicode true
!include "LogicLib.nsh"
!include "FileFunc.nsh"
!insertmacro GetParameters
!insertmacro GetOptions
!insertmacro un.GetParameters
!insertmacro un.GetOptions

!ifndef SRCDIR
  !error "pass /DSRCDIR=<folder with launcher.exe and app\>"
!endif
!ifndef VERSION
  !define VERSION "0.0.0"
!endif
!ifndef OUTFILE
  !define OUTFILE "Mithnah-setup.exe"
!endif

!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Mithnah"
!define RUN_KEY "Software\Microsoft\Windows\CurrentVersion\Run"
; FW_RULE and the netsh/cmd command lines of the firewall step: ONE source, packaging/nsis/firewall.json (the app reads it too, ruling 130)
!include "firewall.nsh"
!include "WordFunc.nsh"
; where Windows keeps the firewall rules, one string per rule, the same words in every language of Windows
!define FIREWALL_STORE_KEY "SYSTEM\CurrentControlSet\Services\SharedAccess\Parameters\FirewallPolicy\FirewallRules"
; Written into the install folder before anything else is touched; its presence is what makes a non-empty folder "ours" on the next run.
!define MARKER ".mithnah-install"

Name "Mithnah"
OutFile "${OUTFILE}"
LoadLanguageFile "${NSISDIR}\Contrib\Language files\Arabic.nlf"
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\Mithnah"
InstallDirRegKey HKCU "${UNINST_KEY}" "InstallLocation"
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

; Arabic texts (the only language). MB_RIGHT|MB_RTLREADING is set on the boxes that show them.
!define TXT_FW_ASK "لاستخدام الجوال في التحكم بالشاشة سيطلب منك ويندوز الإذن مرة واحدة.$\r$\n$\r$\nهل تريد المتابعة الآن؟"
!define TXT_FW_DECLINED "لم يُمنح الإذن. تعمل مئذنة كالمعتاد. لإقران الجوال لاحقاً افتح «القائمة» ثم «إقران الجوال»، واضغط الزر «السماح للجوالات بالاتصال»."
!define TXT_CANNOT_CLOSE "تعذّر إغلاق مئذنة. أغلقها ثم حاول مرة أخرى."
!define TXT_LEFTOVERS "تعذّر إكمال التثبيت لأن بعض ملفات التحديث السابق ما زالت مفتوحة في برنامج آخر.$\r$\n$\r$\nأغلق مئذنة وأي نافذة تعرض مجلد التثبيت ثم حاول مرة أخرى. لم يتغير التطبيق المثبّت."
!define TXT_FOLDER_REFUSED "المجلد المختار ليس فارغاً وليس مجلد تثبيت مئذنة، لذلك لم يتم تثبيت شيء ولم يُحذف ولم يتغير أي ملف فيه.$\r$\n$\r$\nاختر مجلداً فارغاً أو جديداً ثم حاول مرة أخرى."
!define TXT_FOLDER_PERCENT "اسم المجلد المختار يحتوي على علامة %، ولا يمكن التثبيت فيه. لم يتم تثبيت شيء.$\r$\n$\r$\nاختر مجلداً لا يحتوي على هذه العلامة ثم حاول مرة أخرى."
!define TXT_UNINSTALL_ASK "هل تريد إزالة مئذنة (Mithnah) من هذا الجهاز؟$\r$\n$\r$\nستبقى إعداداتك ومحتواك المحفوظ كما هي."
; UX-A10, ruling 858 point 3: the sentence of the done box (the box, and where it is shown, are lane U's; defined here with the other texts).
!define TXT_DONE "تم تثبيت مئذنة (Mithnah). يبدأ التطبيق الآن، وقد تظهر شاشته بعد بضع ثوانٍ."
!define TXT_CARD_SHORTCUT "بطاقة مئذنة للطباعة"

Page instfiles
UninstPage instfiles

Var InstArgs
Var Tmp
; diagnostics of the firewall confirmation, written to install-info.ini [install] (the lifecycle test prints them)
Var FwShowExit
Var FwShowCount
Var FwCmdLen
; how many one-half-second attempts RemoveTree makes before it gives up (11 = 5 s for the update leftovers, 20 = 10 s for app\ and the uninstaller)
Var TreeTries

; ---- helpers shared by installer and uninstaller (a macro, because uninstaller functions need the un. prefix) -----------------------
!macro StopMithnahMacro un
  Function ${un}StopMithnah
    ; 1. Ask the launcher politely (launcher/README.md section 4): set its stop event; it tells the app to quit without the PIN prompt, waits up to
    ;    5 s, terminates the app if needed and exits. Its single-instance mutex disappears when it is gone: wait for that (at most 10 s).
    System::Call 'kernel32::OpenEventW(i 0x2, i 0, w "Local\MithnahLauncher.Stop") p .r1'
    ${If} $1 != 0
      System::Call 'kernel32::SetEvent(p r1)'
      System::Call 'kernel32::CloseHandle(p r1)'
      StrCpy $2 0
      ${Do}
        System::Call 'kernel32::OpenMutexW(i 0x100000, i 0, w "Local\MithnahLauncher") p .r3'
        ${If} $3 == 0
          ${Break}
        ${EndIf}
        System::Call 'kernel32::CloseHandle(p r3)'
        IntOp $2 $2 + 1
        ${If} $2 >= 40
          ${Break}
        ${EndIf}
        Sleep 250
      ${Loop}
    ${EndIf}
    ; 2. Whatever is still there (an older launcher without the event, a hung app): the launcher first (it would restart the app), then the app (both of
    ;    its folders, app.old\ runs after a rollback). Ruling 163: a process is ended only when its executable IS one of OUR files in THIS install folder;
    ;    never by image name (another copy of Mithnah, or any other program called mithnah.exe, is not ours to end). Not finding one is the normal case.
    Push $0
    StrCpy $0 "$INSTDIR\launcher.exe"
    Call ${un}KillExeByPath
    StrCpy $0 "$INSTDIR\app\mithnah.exe"
    Call ${un}KillExeByPath
    StrCpy $0 "$INSTDIR\app.old\mithnah.exe"
    Call ${un}KillExeByPath
    Pop $0
  FunctionEnd

  ; Ends every process whose executable file is exactly $0 (full path, any case). in: $0. Uses the process list (Toolhelp) and each process's own
  ; image path (psapi GetModuleFileNameExW); a process of another user, which cannot be opened, is not ours either. Waits up to 3 s for each to end.
  Function ${un}KillExeByPath
    Push $1
    Push $2
    Push $3
    Push $4
    Push $5
    Push $6
    Push $7
    System::Call 'kernel32::CreateToolhelp32Snapshot(i 2, i 0) p .r1'
    ${If} $1 != -1
      System::Alloc 600
      Pop $2
      System::Call '*$2(i 556)'
      System::Call 'kernel32::Process32FirstW(p r1, p r2) i .r3'
      ${DoWhile} $3 != 0
        System::Call '*$2(i, i, i .r4)'
        System::Call 'kernel32::OpenProcess(i 0x0411, i 0, i r4) p .r5'
        ${If} $5 != 0
          System::Call 'psapi::GetModuleFileNameExW(p r5, p 0, w .r6, i ${NSIS_MAX_STRLEN}) i .r7'
          ${If} $7 != 0
          ${AndIf} "$6" == "$0"
            System::Call 'kernel32::TerminateProcess(p r5, i 1)'
            System::Call 'kernel32::WaitForSingleObject(p r5, i 3000)'
          ${EndIf}
          System::Call 'kernel32::CloseHandle(p r5)'
        ${EndIf}
        System::Call 'kernel32::Process32NextW(p r1, p r2) i .r3'
      ${Loop}
      System::Free $2
      System::Call 'kernel32::CloseHandle(p r1)'
    ${EndIf}
    Pop $7
    Pop $6
    Pop $5
    Pop $4
    Pop $3
    Pop $2
    Pop $1
  FunctionEnd

  ; Removes a folder as a whole; retries ($TreeTries half-second attempts) while the OS still holds the files of a process that was just killed.
  ; Result in $Tmp: 0 = gone, 1 = still there.
  Function ${un}RemoveTree
    ; in: $0 = full path of a folder
    StrCpy $1 0
    ${Do}
      ClearErrors
      RMDir /r "$0"
      ${IfNot} ${FileExists} "$0"
        StrCpy $Tmp 0
        Return
      ${EndIf}
      IntOp $1 $1 + 1
      ${If} $1 >= $TreeTries
        StrCpy $Tmp 1
        Return
      ${EndIf}
      Sleep 500
    ${Loop}
  FunctionEnd

  ; $Tmp = yes when $INSTDIR holds a percent sign (cmd.exe would expand %NAME% in a line that holds the folder), else no.
  Function ${un}InstdirHasPercent
    Push $0
    Push $1
    Push $2
    StrCpy $Tmp "no"
    StrLen $0 "$INSTDIR"
    StrCpy $1 0
    ${DoWhile} $1 < $0
      StrCpy $2 "$INSTDIR" 1 $1
      ${If} "$2" == "%"
        StrCpy $Tmp "yes"
        ${Break}
      ${EndIf}
      IntOp $1 $1 + 1
    ${Loop}
    Pop $2
    Pop $1
    Pop $0
  FunctionEnd

  ; Runs netsh elevated (one UAC prompt). in: $0 = the command line after "cmd.exe /c". Error flag set = declined or not started.
  Function ${un}RunElevatedCmd
    ClearErrors
    ExecShellWait "runas" "$SYSDIR\cmd.exe" '/c $0' SW_HIDE
  FunctionEnd
!macroend
!insertmacro StopMithnahMacro ""
!insertmacro StopMithnahMacro "un."

; Decides whether $INSTDIR may be installed into. Out: $Tmp = ok | refused. Nothing is changed here.
;   ok: the folder does not exist or is empty; it is the default folder; it holds our marker; the registry says it is the folder of
;       our earlier install; or it looks like an earlier install of ours (before the marker existed).
Function CheckInstallDir
  Push $0
  Push $1
  Push $2
  StrCpy $Tmp "ok"
  ; Ruling 163: the install folder reaches cmd.exe (the firewall lines), which would expand %NAME% in it. A folder with a percent sign is refused, before
  ; anything is touched (exit code 5).
  Call InstdirHasPercent
  ${If} $Tmp == "yes"
    StrCpy $Tmp "percent"
    Goto done
  ${EndIf}
  StrCpy $Tmp "ok"
  ${IfNot} ${FileExists} "$INSTDIR\*.*"
    Goto done
  ${EndIf}
  ${If} "$INSTDIR" == "$LOCALAPPDATA\Programs\Mithnah"
    Goto done
  ${EndIf}
  ${If} ${FileExists} "$INSTDIR\${MARKER}"
    Goto done
  ${EndIf}
  ReadRegStr $0 HKCU "${UNINST_KEY}" "InstallLocation"
  ${If} $0 != ""
  ${AndIf} "$0" == "$INSTDIR"
    Goto done
  ${EndIf}
  ${If} ${FileExists} "$INSTDIR\launcher.exe"
  ${AndIf} ${FileExists} "$INSTDIR\app\mithnah.exe"
  ${AndIf} ${FileExists} "$INSTDIR\uninstall.exe"
    Goto done
  ${EndIf}
  FindFirst $0 $1 "$INSTDIR\*.*"
  ${DoWhile} $1 != ""
    ${If} $1 != "."
    ${AndIf} $1 != ".."
      StrCpy $Tmp "refused"
      ${Break}
    ${EndIf}
    FindNext $0 $1
  ${Loop}
  FindClose $0
  done:
  Pop $2
  Pop $1
  Pop $0
FunctionEnd

Function .onInit
  ${GetParameters} $InstArgs
  Call CheckInstallDir
  ${If} $Tmp == "refused"
    ${IfNot} ${Silent}
      MessageBox MB_OK|MB_ICONSTOP|MB_RIGHT|MB_RTLREADING "${TXT_FOLDER_REFUSED}"
    ${EndIf}
    SetErrorLevel 3
    Abort
  ${EndIf}
  ${If} $Tmp == "percent"
    ${IfNot} ${Silent}
      MessageBox MB_OK|MB_ICONSTOP|MB_RIGHT|MB_RTLREADING "${TXT_FOLDER_PERCENT}"
    ${EndIf}
    SetErrorLevel 5
    Abort
  ${EndIf}
FunctionEnd

; Adds (after deleting) the firewall rules. Out: $Tmp = ok | declined | unconfirmed
; TWO rules with the same name, one per program path: app\mithnah.exe (the running version) and app.old\mithnah.exe (PHASE7-RULINGS-1 ruling 8):
; after a rolled-back update the launcher starts the old version IN PLACE from app.old\ (launcher/README.md section 6), and the firewall
; matches rules by program path, so without the second rule the phone remote would be silently blocked until the next successful update.
; Both are deleted by name + program first, so an upgrade never duplicates them. Both are removed by the uninstaller.
Function AddFirewallRule
  ; ONE cmd line, one UAC prompt: `for %p in (<program> <program>) do (netsh delete ... program=%p & netsh add ... program=%p)`. The loop keeps the line
  ; short: NSIS cuts every string at NSIS_MAX_STRLEN = 1024 characters WITHOUT an error, and four spelled-out netsh commands are already ~1030
  ; characters with the default install folder (the single-rule version was ~510). This form is ~540 with the default folder and ~840 with a
  ; 200-character one (tools/ci/test/test_nsis_firewall.py expands it and fails above 1000). cmd strips the outer pair of quotes (/c "..."), %p keeps
  ; the quotes of its set item, so program=%p is program="<path>". In command-line mode cmd leaves an unmatched %p as it is.
  StrCpy $0 '${FW_ADD_LINE}'
  StrCpy $0 '"$0"'
  StrLen $FwCmdLen $0
  Call RunElevatedCmd
  ${If} ${Errors}
    StrCpy $Tmp "declined"
    Return
  ${EndIf}
  Call ConfirmFirewallRules
  ${If} $FwShowExit == 0
    StrCpy $Tmp "ok"
  ${Else}
    StrCpy $Tmp "unconfirmed"
  ${EndIf}
FunctionEnd

; In: $R0 = a program path. Out: $R0 = "disabled" when the rules of our name for that program include a disabled one and no enabled one, else "".
; netsh's listing says «Enabled: Yes» in Windows' own language, so the registry string of each rule is read instead (v2.x|...|Active=FALSE|...|App=...|
; Name=...|): its words are never translated. A rule that cannot be read or has another shape is left to the check by netsh (never "disabled" by guess).
Function RuleDisabled
  Push $R1
  Push $R2
  Push $R3
  Push $R4
  Push $R5
  Push $R6
  StrCpy $R1 0    ; index of the value
  StrCpy $R5 ""   ; "1": a disabled rule of ours for this program was seen
  StrCpy $R6 ""   ; "1": an enabled one was seen
  ${Do}
    ClearErrors
    EnumRegValue $R2 HKLM "${FIREWALL_STORE_KEY}" $R1
    ${If} ${Errors}
    ${OrIf} $R2 == ""
      ${ExitDo}
    ${EndIf}
    IntOp $R1 $R1 + 1
    ReadRegStr $R3 HKLM "${FIREWALL_STORE_KEY}" $R2
    ; ${WordFind} (case-insensitive) sets the error flag when the word is not there
    ClearErrors
    ${WordFind} $R3 "|Name=${FW_RULE}|" "E+1{" $R4
    ${IfNot} ${Errors}
      ${WordFind} $R3 "|App=$R0|" "E+1{" $R4
      ${IfNot} ${Errors}
        ${WordFind} $R3 "|Active=FALSE|" "E+1{" $R4
        ${IfNot} ${Errors}
          StrCpy $R5 "1"
        ${Else}
          StrCpy $R6 "1"
        ${EndIf}
      ${EndIf}
    ${EndIf}
  ${Loop}
  StrCpy $R0 ""
  ${If} $R5 == "1"
  ${AndIf} $R6 != "1"
    StrCpy $R0 "disabled"
  ${EndIf}
  Pop $R6
  Pop $R5
  Pop $R4
  Pop $R3
  Pop $R2
  Pop $R1
FunctionEnd

; Looks at the rules that exist NOW (nothing is added or changed). Out: $FwShowExit = 0 when both rules (app\ and app.old\) exist and neither is
; disabled ("disabled" or another non-zero value else); the diagnostics $FwShowCount. install-info.ini is never the source of this: a rule a user or a firewall reset removed since the earlier install must not be
; reported as "ok" (the pairing screen shows its hint from that value).
Function ConfirmFirewallRules
  ; Reading the rules needs no elevation on current Windows; if the read itself is refused the outcome stays honest (not 0).
  ; The DECISION is an exit code and nothing else (CI run 49031354625: the same pipeline printed "2" by hand, but the text that nsExec::ExecToStack captured
  ; came back as 0 - nsExec runs IsTextUnicode over the captured bytes, and a very short "2" + CRLF can be taken for UTF-16, so no output of a child may be parsed):
  ; find /c counts the lines of netsh's listing that hold our (ASCII, never localized) rule name = how many rules exist, findstr succeeds (exit 0) only
  ; when that number starts with 2-9 or has two digits (2, 3 ... 9, 10 ...), i.e. at least two rules. The exit code of a pipeline is the last command's.
  StrCpy $0 '"$SYSDIR\cmd.exe" ${FW_CONFIRM_ARGS}'
  nsExec::Exec '$0'
  Pop $1
  StrCpy $FwShowExit $1
  ; a rule that exists and is switched off lets no phone in: it counts as missing, so the step asks again and AddFirewallRule writes it anew
  ${If} $FwShowExit == 0
    Push $R0
    StrCpy $R0 "$INSTDIR\app\mithnah.exe"
    Call RuleDisabled
    ${If} $R0 == ""
      StrCpy $R0 "$INSTDIR\app.old\mithnah.exe"
      Call RuleDisabled
    ${EndIf}
    ${If} $R0 != ""
      StrCpy $FwShowExit $R0
    ${EndIf}
    Pop $R0
  ${EndIf}
  ; Diagnostics ONLY (never decides): the same count written to a file and read back with FileRead (no pipe capture involved), for install-info.ini.
  Delete "$TEMP\mithnah-fw-count.txt"
  StrCpy $0 '"$SYSDIR\cmd.exe" ${FW_COUNT_ARGS}'
  nsExec::Exec '$0'
  Pop $2
  StrCpy $FwShowCount "-"
  ClearErrors
  FileOpen $2 "$TEMP\mithnah-fw-count.txt" r
  ${IfNot} ${Errors}
    FileRead $2 $3
    FileClose $2
    IntOp $FwShowCount $3 + 0
  ${EndIf}
  Delete "$TEMP\mithnah-fw-count.txt"
FunctionEnd

Section "Install"
  ; The marker comes first: from here on this folder is ours, so an interrupted install can be repeated.
  CreateDirectory "$INSTDIR"
  FileOpen $0 "$INSTDIR\${MARKER}" w
  FileWrite $0 "mithnah-install 1$\r$\nversion ${VERSION}$\r$\n"
  FileClose $0
  Call StopMithnah

  ; 1. The leftovers of an interrupted update FIRST (ruling 51), 5 s of retries each; app\ is not touched until all are gone, so a refusal leaves the old
  ;    app exactly as it was and able to start. Order: the staged tree and the failed one (inert), then update\ (journal, snapshot, staging), then app.old
  ;    last: a journal that is still there could point at it for a rollback.
  Push $0
  StrCpy $TreeTries 11
  StrCpy $0 "$INSTDIR\app.new"
  Call RemoveTree
  ${If} $Tmp == 0
    StrCpy $0 "$INSTDIR\app.failed"
    Call RemoveTree
  ${EndIf}
  ${If} $Tmp == 0
    StrCpy $0 "$INSTDIR\update"
    Call RemoveTree
  ${EndIf}
  ${If} $Tmp == 0
    StrCpy $0 "$INSTDIR\app.old"
    Call RemoveTree
  ${EndIf}
  ${If} $Tmp != 0
    ${IfNot} ${Silent}
      MessageBox MB_OK|MB_ICONSTOP|MB_RIGHT|MB_RTLREADING "${TXT_LEFTOVERS}"
    ${EndIf}
    SetErrorLevel 4
    Abort
  ${EndIf}
  ; 2. app\ goes as a whole (an overlay would leave stale DLLs).
  StrCpy $TreeTries 20
  StrCpy $0 "$INSTDIR\app"
  Call RemoveTree
  ${If} $Tmp == 1
    ${IfNot} ${Silent}
      MessageBox MB_OK|MB_ICONSTOP|MB_RIGHT|MB_RTLREADING "${TXT_CANNOT_CLOSE}"
    ${EndIf}
    SetErrorLevel 2
    Abort
  ${EndIf}
  Pop $0

  SetOutPath "$INSTDIR"
  File /r "${SRCDIR}\*.*"
  ; UX-A1 (ruling 863): the printable card the release also publishes; the full guide inside the installer is 1.0.5
  CreateDirectory "$INSTDIR\docs"
  File "/oname=$INSTDIR\docs\card-ar.html" "${__FILEDIR__}\..\..\docs\card\card-ar.html"
  WriteUninstaller "$INSTDIR\uninstall.exe"
  CreateShortCut "$SMPROGRAMS\Mithnah.lnk" "$INSTDIR\launcher.exe" "" "$INSTDIR\launcher.exe" 0
  CreateShortCut "$SMPROGRAMS\${TXT_CARD_SHORTCUT}.lnk" "$INSTDIR\docs\card-ar.html"

  ; Autostart. The Run value names of the old Electron app ("mithnah" is the same value as "Mithnah": value names are case-insensitive) and
  ; of its Squirrel predecessor are removed so nothing starts the old app.
  DeleteRegValue HKCU "${RUN_KEY}" "com.squirrel.Mithnah.Mithnah"
  WriteRegStr HKCU "${RUN_KEY}" "Mithnah" '"$INSTDIR\launcher.exe"'

  WriteRegStr HKCU "${UNINST_KEY}" "DisplayName" "Mithnah"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINST_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKCU "${UNINST_KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegStr HKCU "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\launcher.exe"
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoRepair" 1

  ; Firewall: an interactive install looks at the rules first and asks only when they are missing (M7: a reinstall over rules that exist asks nothing and
  ; raises no UAC); a silent install only with /FIREWALL, which re-adds them as before. Never fails the install.
  StrCpy $Tmp "skipped"
  StrCpy $FwShowExit "-"
  StrCpy $FwShowCount "-"
  StrCpy $FwCmdLen "-"
  ClearErrors
  ${GetOptions} $InstArgs "/FIREWALL" $1
  ${If} ${Errors}
    ${IfNot} ${Silent}
      Call ConfirmFirewallRules
      ${If} $FwShowExit == 0
        StrCpy $Tmp "ok"
      ${Else}
        MessageBox MB_YESNO|MB_ICONQUESTION|MB_RIGHT|MB_RTLREADING "${TXT_FW_ASK}" IDNO fw_done
        Call AddFirewallRule
        ${If} $Tmp != "ok"
          MessageBox MB_OK|MB_ICONINFORMATION|MB_RIGHT|MB_RTLREADING "${TXT_FW_DECLINED}"
        ${EndIf}
      ${EndIf}
    ${EndIf}
  ${Else}
    Call AddFirewallRule
  ${EndIf}
  fw_done:
  ; A run that did not (successfully) add the rules (no /FIREWALL, "No", or a declined UAC prompt) says what is TRUE now, by looking at the rules, not by
  ; copying the earlier value of the ini: both rules still there (an earlier install added them; a declined prompt leaves them alone) = "ok", so the
  ; pairing screen shows no hint and the uninstaller removes them; no rules = "skipped" (nothing asked) or "declined" (the prompt was refused).
  ${If} $Tmp == "skipped"
  ${OrIf} $Tmp == "declined"
    Call ConfirmFirewallRules
    ${If} $FwShowExit == 0
      StrCpy $Tmp "ok"
    ${EndIf}
  ${EndIf}
  WriteINIStr "$INSTDIR\install-info.ini" "install" "version" "${VERSION}"
  WriteINIStr "$INSTDIR\install-info.ini" "install" "firewall" "$Tmp"
  ; firewall_show_exit: exit code of the confirming netsh|find, or "disabled", which the uninstaller reads. The other two are diagnostics only (the app reads
  ; just version and firewall): how many rules it counted, length of the elevated line
  WriteINIStr "$INSTDIR\install-info.ini" "install" "firewall_show_exit" "$FwShowExit"
  WriteINIStr "$INSTDIR\install-info.ini" "install" "firewall_rule_count" "$FwShowCount"
  WriteINIStr "$INSTDIR\install-info.ini" "install" "firewall_cmd_len" "$FwCmdLen"

  ; An interactive install says it is done, and starts the program (non-elevated, like the installer) only after that box's OK, so "it starts now" is
  ; true when it is read and the full-screen app cannot cover the box (UX-A10, rulings 858 p3 and 863); a silent one shows nothing and leaves the start
  ; to its caller.
  ${IfNot} ${Silent}
    MessageBox MB_OK|MB_ICONINFORMATION|MB_RIGHT|MB_RTLREADING "${TXT_DONE}"
    Exec '"$INSTDIR\launcher.exe"'
  ${EndIf}
SectionEnd

Function un.onInit
  ${un.GetParameters} $InstArgs
  ${IfNot} ${Silent}
    MessageBox MB_YESNO|MB_ICONQUESTION|MB_RIGHT|MB_RTLREADING "${TXT_UNINSTALL_ASK}" IDYES +2
    Abort
  ${EndIf}
FunctionEnd

Section "Uninstall"
  Call un.StopMithnah
  ; Remove only what we installed. User data in %APPDATA%\Mithnah stays.
  Delete "$SMPROGRAMS\Mithnah.lnk"
  Delete "$SMPROGRAMS\${TXT_CARD_SHORTCUT}.lnk"
  DeleteRegValue HKCU "${RUN_KEY}" "Mithnah"
  ; The folders below are removed as a whole, so only in a folder that is ours (marker, or the launcher we installed): an uninstall.exe that was
  ; copied into somebody else's folder removes nothing there.
  ${IfNot} ${FileExists} "$INSTDIR\${MARKER}"
  ${AndIfNot} ${FileExists} "$INSTDIR\launcher.exe"
    Goto un_folders_done
  ${EndIf}
  Push $0
  StrCpy $TreeTries 20
  StrCpy $0 "$INSTDIR\app"
  Call un.RemoveTree
  StrCpy $0 "$INSTDIR\app.new"
  Call un.RemoveTree
  StrCpy $0 "$INSTDIR\app.old"
  Call un.RemoveTree
  StrCpy $0 "$INSTDIR\app.failed"
  Call un.RemoveTree
  StrCpy $0 "$INSTDIR\update"
  Call un.RemoveTree
  Pop $0
  un_folders_done:

  ; The firewall rule needs elevation to remove (one UAC prompt). /FIREWALL on the command line: always try (the rule may have been added by an
  ; earlier run whose state file is gone, and deleting a rule that does not exist is harmless). Otherwise only when this installation added it
  ; AND somebody is looking at the screen; declining just leaves a harmless rule for a program that no longer exists.
  ReadINIStr $2 "$INSTDIR\install-info.ini" "install" "firewall"
  ; rules of an earlier install that somebody switched off are recorded as not there (ConfirmFirewallRules), yet they are ours to remove
  ReadINIStr $1 "$INSTDIR\install-info.ini" "install" "firewall_show_exit"
  ${If} $1 == "disabled"
    StrCpy $2 "ok"
  ${EndIf}
  ClearErrors
  ${un.GetOptions} $InstArgs "/FIREWALL" $1
  ${IfNot} ${Errors}
    Call un.RemoveFirewallRule
  ${ElseIf} $2 == "ok"
    ${IfNot} ${Silent}
      Call un.RemoveFirewallRule
    ${EndIf}
  ${EndIf}

  Delete "$INSTDIR\install-info.ini"
  Delete "$INSTDIR\launcher.exe"
  Delete "$INSTDIR\uninstall.exe"
  Delete "$INSTDIR\${MARKER}"
  Delete "$INSTDIR\docs\card-ar.html"
  RMDir "$INSTDIR\docs"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${UNINST_KEY}"
SectionEnd

Function un.RemoveFirewallRule
  ; a folder with a percent sign cannot be put into a cmd line safely (an install made before the installer refused such folders): leave the rule
  Call un.InstdirHasPercent
  ${If} $Tmp == "yes"
    Return
  ${EndIf}
  ; both rules (app\ and app.old\) in one elevated command line, same loop form as AddFirewallRule (string length: see there)
  StrCpy $0 '${FW_DELETE_LINE}'
  StrCpy $0 '"$0"'
  Call un.RunElevatedCmd
FunctionEnd
