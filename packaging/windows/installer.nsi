; Gravinator for Windows 10 and 11 (64 bit). Installs for the current user, no administrator rights needed.
; makensis -DVERSION=1.0 -DEXE=<gravinator.exe> -DOUT=<setup.exe> installer.nsi
Unicode true
!include MUI2.nsh
!include WinVer.nsh
!include x64.nsh
!include FileFunc.nsh
!include Sections.nsh
Var Update
!define KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Gravinator"
Name "Gravinator"
OutFile "${OUT}"
InstallDir "$LOCALAPPDATA\Programs\Gravinator"
InstallDirRegKey HKCU "${KEY}" "InstallLocation"
RequestExecutionLevel user
SetCompressor /SOLID lzma
ManifestDPIAware true
!ifndef VERSION4 ; four numbers, for 1.0.1 pass -DVERSION4=1.0.1.0
  !define VERSION4 "${VERSION}.0.0"
!endif
VIProductVersion "${VERSION4}"
VIAddVersionKey "ProductName" "Gravinator"
VIAddVersionKey "FileDescription" "Gravinator Setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "© 2026 Sascha Pape"
!define MUI_ICON "gravinator.ico"
!define MUI_UNICON "gravinator.ico"
!define MUI_ABORTWARNING
!define MUI_COMPONENTSPAGE_NODESC
!define MUI_FINISHPAGE_RUN "$INSTDIR\gravinator.exe"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "German"
LangString TProg ${LANG_GERMAN} "Gravinator (erforderlich)"
LangString TProg ${LANG_ENGLISH} "Gravinator (required)"
LangString TDesk ${LANG_GERMAN} "Symbol auf dem Desktop"
LangString TDesk ${LANG_ENGLISH} "Desktop icon"
LangString TOld ${LANG_GERMAN} "Gravinator benötigt Windows 10 oder 11 in der 64-Bit-Ausgabe."
LangString TOld ${LANG_ENGLISH} "Gravinator needs the 64-bit edition of Windows 10 or 11."
LangString TRun ${LANG_GERMAN} "Gravinator läuft noch. Bitte eine laufende Gravur beenden, das Programm schließen und dann auf Wiederholen klicken."
LangString TRun ${LANG_ENGLISH} "Gravinator is still running. Please finish any engraving, close the program and then click Retry."
LangString TWipe ${LANG_GERMAN} "Auch Einstellungen, Materialliste und Firmware-Sicherungen löschen?$\r$\n$\r$\nDeine Projekte (.gravi) und Bilder bleiben immer erhalten."
LangString TWipe ${LANG_ENGLISH} "Also delete settings, material list and firmware backups?$\r$\n$\r$\nYour projects (.gravi) and pictures always stay."
LangString TType ${LANG_GERMAN} "Gravinator-Projekt"
LangString TType ${LANG_ENGLISH} "Gravinator project"

!macro WaitClosed UN
Function ${UN}WaitClosed
  StrCpy $1 0
  again:
  System::Call 'kernel32::OpenMutexW(i 0x100000, i 0, w "GravinatorRunning") p .r0'
  ${If} $0 P<> 0
    System::Call 'kernel32::CloseHandle(p r0)'
    ${If} $1 < 40 ; a program that is just closing gets 10 seconds
      IntOp $1 $1 + 1
      Sleep 250
      Goto again
    ${EndIf}
    IfSilent 0 +2
      Abort
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(TRun)" IDRETRY again
    Abort
  ${EndIf}
FunctionEnd
!macroend
!insertmacro WaitClosed ""
!insertmacro WaitClosed "un."

Function un.onInit
  Sleep 1500 ; when started from the program's own menu it needs a moment to end
  Call un.WaitClosed
FunctionEnd

Section "$(TProg)"
  SectionIn RO
  SetOutPath "$INSTDIR"
  File "/oname=gravinator.exe" "${EXE}"
  SetOutPath "$INSTDIR\models"
  File "..\..\models\depth.bin"
  SetOutPath "$INSTDIR"
  File "/oname=LICENSE.txt" "..\..\LICENSE"
  File "..\LICENSES-THIRD-PARTY.txt"
  File "/oname=THIRD-PARTY.txt" "..\..\THIRD-PARTY.md"
  File "/oname=README.txt" "..\..\README.md"
  File "/oname=LIESMICH.txt" "..\..\README.de.md"
  WriteUninstaller "$INSTDIR\uninstall.exe"
  CreateShortcut "$SMPROGRAMS\Gravinator.lnk" "$INSTDIR\gravinator.exe"
  WriteRegStr HKCU "Software\Classes\.gravi" "" "Gravinator.Project"
  WriteRegStr HKCU "Software\Classes\Gravinator.Project" "" "$(TType)"
  WriteRegStr HKCU "Software\Classes\Gravinator.Project\DefaultIcon" "" "$INSTDIR\gravinator.exe,0"
  WriteRegStr HKCU "Software\Classes\Gravinator.Project\shell\open\command" "" '"$INSTDIR\gravinator.exe" "%1"'
  WriteRegStr HKCU "${KEY}" "DisplayName" "Gravinator"
  WriteRegStr HKCU "${KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${KEY}" "Publisher" "Sascha Pape"
  WriteRegStr HKCU "${KEY}" "DisplayIcon" "$INSTDIR\gravinator.exe"
  WriteRegStr HKCU "${KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKCU "${KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegDWORD HKCU "${KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${KEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  WriteRegDWORD HKCU "${KEY}" "EstimatedSize" $0
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd
Section "$(TDesk)" SecDesk
  CreateShortcut "$DESKTOP\Gravinator.lnk" "$INSTDIR\gravinator.exe"
SectionEnd

Function .onInit
  ${IfNot} ${AtLeastWin10}
  ${OrIfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "$(TOld)" /SD IDOK
    Abort
  ${EndIf}
  Call WaitClosed
  ; /S /UPDATE: started by the program itself. Keeps the user's choice about the desktop icon and starts the new version.
  ${GetParameters} $0
  ClearErrors
  ${GetOptions} $0 "/UPDATE" $1
  ${IfNot} ${Errors}
    StrCpy $Update 1
    ${IfNot} ${FileExists} "$DESKTOP\Gravinator.lnk"
      !insertmacro UnselectSection ${SecDesk}
    ${EndIf}
  ${EndIf}
FunctionEnd
Function .onInstSuccess
  ${If} $Update == 1
    Exec '"$INSTDIR\gravinator.exe"'
  ${EndIf}
FunctionEnd

Section "Uninstall"
  Delete "$INSTDIR\gravinator.exe"
  Delete "$INSTDIR\models\depth.bin"
  RMDir "$INSTDIR\models"
  Delete "$INSTDIR\LICENSE.txt"
  Delete "$INSTDIR\LICENSES-THIRD-PARTY.txt"
  Delete "$INSTDIR\THIRD-PARTY.txt"
  Delete "$INSTDIR\README.txt"
  Delete "$INSTDIR\LIESMICH.txt"
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR" ; only if empty
  Delete "$SMPROGRAMS\Gravinator.lnk"
  Delete "$DESKTOP\Gravinator.lnk"
  DeleteRegKey HKCU "Software\Classes\Gravinator.Project"
  ReadRegStr $0 HKCU "Software\Classes\.gravi" ""
  ${If} $0 == "Gravinator.Project"
    DeleteRegKey HKCU "Software\Classes\.gravi"
  ${EndIf}
  DeleteRegKey HKCU "${KEY}"
  MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2 "$(TWipe)" /SD IDNO IDNO keep
    DeleteRegKey HKCU "Software\gravinator\gravinator"
    DeleteRegKey /ifempty HKCU "Software\gravinator"
    RMDir /r "$APPDATA\gravinator\gravinator"
    RMDir "$APPDATA\gravinator"
  keep:
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd
