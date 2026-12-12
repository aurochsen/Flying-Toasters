; Flying Toasters installer. Build with: makensis installer.nsi
Unicode true
!include "MUI2.nsh"
!include "x64.nsh"
!include "FileFunc.nsh"

Name "Flying Toasters"
OutFile "FlyingToastersSetup.exe"
InstallDir "$PROGRAMFILES64\Flying Toasters"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
BrandingText "Flying Toasters"

!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\FlyingToasters"

!define MUI_ABORTWARNING
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TITLE "Installation complete"
!define MUI_FINISHPAGE_TEXT "Flying Toasters is installed.$\r$\n$\r$\nTick the box below to make it your screen saver and open its settings."
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_TEXT "Set as my screen saver and open settings"
!define MUI_FINISHPAGE_RUN_FUNCTION ActivateSaver
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Function .onInit
    ${IfNot} ${RunningX64}
        MessageBox MB_OK|MB_ICONSTOP "This screen saver is 64-bit and needs a 64-bit version of Windows."
        Abort
    ${EndIf}
    SetRegView 64
FunctionEnd

Function un.onInit
    SetRegView 64
FunctionEnd

Function ActivateSaver
    ${DisableX64FSRedirection}
    ExecShell "" "rundll32.exe" "desk.cpl,InstallScreenSaver $WINDIR\System32\FlyingToasters.scr"
    ${EnableX64FSRedirection}
FunctionEnd

Section "Install"
    ${DisableX64FSRedirection}
    SetOutPath "$WINDIR\System32"
    File "FlyingToasters.scr"
    ${EnableX64FSRedirection}

    SetOutPath "$INSTDIR"
    WriteUninstaller "$INSTDIR\Uninstall.exe"

    WriteRegStr HKLM "${UNINST_KEY}" "DisplayName" "Flying Toasters screen saver"
    WriteRegStr HKLM "${UNINST_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
    WriteRegStr HKLM "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKLM "${UNINST_KEY}" "DisplayVersion" "1.0"
    WriteRegDWORD HKLM "${UNINST_KEY}" "NoModify" 1
    WriteRegDWORD HKLM "${UNINST_KEY}" "NoRepair" 1
SectionEnd

Section "Uninstall"
    ${DisableX64FSRedirection}
    Delete "$WINDIR\System32\FlyingToasters.scr"
    ${EnableX64FSRedirection}
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR"
    DeleteRegKey HKLM "${UNINST_KEY}"
    DeleteRegKey HKCU "Software\FlyingToasters"
    ; if the saver is still the active one, turn the saver off rather than point at a missing file
    ReadRegStr $0 HKCU "Control Panel\Desktop" "SCRNSAVE.EXE"
    ${If} $0 == "$WINDIR\System32\FlyingToasters.scr"
        DeleteRegValue HKCU "Control Panel\Desktop" "SCRNSAVE.EXE"
        WriteRegStr HKCU "Control Panel\Desktop" "ScreenSaveActive" "0"
    ${EndIf}
SectionEnd
