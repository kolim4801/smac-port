Unicode true
RequestExecutionLevel user
SetCompressor /SOLID lzma
!include "MUI2.nsh"
!ifndef VERSION
!define VERSION "1.0.4"
!endif
!ifndef STAGE
!error "STAGE is required"
!endif
!ifndef OUTPUT
!error "OUTPUT is required"
!endif
Name "Alpha Centauri Native Port (${VERSION})"
OutFile "${OUTPUT}"
InstallDir "$LOCALAPPDATA\SMAC-Port"
InstallDirRegKey HKCU "Software\SMAC-Port" "InstallDir"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\bin\smacport-setup-gui.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Launch Alpha Centauri Setup Wizard now (recommended)"
!define MUI_FINISHPAGE_SHOWREADME "$INSTDIR\SETUP-WINDOWS.txt"
!define MUI_FINISHPAGE_SHOWREADME_TEXT "View 1-click setup guide"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${STAGE}\LICENSE"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
Section "Alpha Centauri Native Port & Setup Wizard"
  SetOutPath "$INSTDIR\bin"
  File "${STAGE}\bin\*.*"
  SetOutPath "$INSTDIR\manifests"
  File "${STAGE}\manifests\*.*"
  SetOutPath "$INSTDIR"
  File "${STAGE}\Play.bat"
  File "${STAGE}\Setup.bat"
  File "${STAGE}\SETUP-WINDOWS.txt"
  File "${STAGE}\README.md"
  File "${STAGE}\LICENSE"
  File "${STAGE}\LICENSE-docs"
  File "${STAGE}\LEGAL.md"
  CreateDirectory "$SMPROGRAMS\Alpha Centauri Native Port"
  CreateShortCut "$SMPROGRAMS\Alpha Centauri Native Port\Alpha Centauri Native Port Setup & Settings.lnk" "$INSTDIR\bin\smacport-setup-gui.exe"
  CreateShortCut "$SMPROGRAMS\Alpha Centauri Native Port\Uninstall.lnk" "$INSTDIR\Uninstall.exe"
  CreateShortCut "$DESKTOP\SMAC Port Setup Wizard.lnk" "$INSTDIR\bin\smacport-setup-gui.exe"
  WriteRegStr HKCU "Software\SMAC-Port" "InstallDir" "$INSTDIR"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\SMAC-Port" "DisplayName" "Alpha Centauri Native Port"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\SMAC-Port" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\SMAC-Port" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\SMAC-Port" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\SMAC-Port" "Publisher" "Good Old Games Dev"
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\SMAC-Port" "NoModify" 1
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\SMAC-Port" "NoRepair" 1
  WriteUninstaller "$INSTDIR\Uninstall.exe"
SectionEnd
Section "Uninstall"
  Delete "$DESKTOP\SMAC Port Setup Wizard.lnk"
  Delete "$DESKTOP\Alpha Centauri Native Port.lnk"
  Delete "$SMPROGRAMS\Alpha Centauri Native Port\Alpha Centauri Native Port.lnk"
  Delete "$SMPROGRAMS\Alpha Centauri Native Port\Alpha Centauri Native Port Setup & Settings.lnk"
  Delete "$SMPROGRAMS\Alpha Centauri Native Port\Alpha Centauri Setup & Settings.lnk"
  Delete "$SMPROGRAMS\Alpha Centauri Native Port\Uninstall.lnk"
  RMDir "$SMPROGRAMS\Alpha Centauri Native Port"
  RMDir /r "$SMPROGRAMS\SMAC Port"
  RMDir /r "$INSTDIR\bin"
  RMDir /r "$INSTDIR\manifests"
  Delete "$INSTDIR\Play.bat"
  Delete "$INSTDIR\Setup.bat"
  Delete "$INSTDIR\Play Alpha Centauri Native Port.bat"
  Delete "$INSTDIR\Alpha Centauri Native Port Setup.bat"
  Delete "$INSTDIR\SETUP-WINDOWS.txt"
  Delete "$INSTDIR\README.md"
  Delete "$INSTDIR\LICENSE"
  Delete "$INSTDIR\LICENSE-docs"
  Delete "$INSTDIR\LEGAL.md"
  Delete "$INSTDIR\smacport.ini"
  Delete "$INSTDIR\.gogsetup-launcher.ini"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "Software\SMAC-Port"
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\SMAC-Port"
SectionEnd
