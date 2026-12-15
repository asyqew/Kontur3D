Unicode true
!include "MUI2.nsh"

!include "LogicLib.nsh"
!include "x64.nsh"
!define STREAM "{B3CE426E-97EF-46C8-A847-F183F2C37162}"
!define ITEM "{71EF995A-ACE8-4561-B416-CC3E4650F319}"
!define HANDLER "ShellEx\{E357FCCD-A995-4576-B01F-234630154E96}"
!define SHIM "KonturThumbnail-1.1.0.dll"
Name "Контур 3D 1.1.0"
VIProductVersion "1.1.0.0"
VIAddVersionKey "ProductName" "Контур 3D"
VIAddVersionKey "FileDescription" "Контур 3D • Установка и обновление"
VIAddVersionKey "FileVersion" "1.1.0"
VIAddVersionKey "LegalCopyright" "Kontur 3D"
OutFile "${OUTPUT}"
InstallDir "$LOCALAPPDATA\Programs\Kontur3D"
InstallDirRegKey HKCU "Software\Kontur3D" "InstallDir"
RequestExecutionLevel user
SetCompressor /SOLID lzma
!define MUI_ICON "kontur.ico"
!define MUI_UNICON "kontur.ico"
!define MUI_ABORTWARNING

!define MUI_FINISHPAGE_RUN "$INSTDIR\Kontur3D.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Открыть Контур 3D"
!define MUI_FINISHPAGE_RUN_NOTCHECKED
!define MUI_FINISHPAGE_SHOWREADME
!define MUI_FINISHPAGE_SHOWREADME_TEXT "Открыть параметры приложений по умолчанию"
!define MUI_FINISHPAGE_SHOWREADME_FUNCTION DefaultApps
!define MUI_FINISHPAGE_SHOWREADME_NOTCHECKED

!define MUI_PAGE_CUSTOMFUNCTION_PRE DirectoryPage
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "Russian"

Function DefaultApps
    ExecShell "open" "ms-settings:defaultapps"
FunctionEnd

Function .onInit
    ${IfNot} ${RunningX64}
        MessageBox MB_OK "Требуется 64-разрядная версия Windows." /SD IDOK
        Abort
    ${EndIf}
FunctionEnd

Function DirectoryPage
    ReadRegStr $0 HKCU "Software\Kontur3D" "InstallDir"
    ${If} $0 != ""
    ${AndIf} ${FileExists} "$0\Kontur3D.exe"
        StrCpy $INSTDIR "$0"
        MessageBox MB_OKCANCEL "Обновить Контур 3D до версии 1.1.0?$\r$\n$INSTDIR" /SD IDOK IDOK update
        Quit
        update:
        Abort
    ${EndIf}
FunctionEnd

!macro CheckClosed
    retry:
    ${If} ${FileExists} "$INSTDIR\Kontur3D.exe"
        System::Call 'kernel32::CreateFileW(w "$INSTDIR\Kontur3D.exe", i 0x40000000, i 0, p 0, i 3, i 0, p 0) p.r0'
        ${If} $0 == -1
            MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Закройте Контур 3D и повторите попытку. Если окно уже закрыто, проверьте доступ к папке." /SD IDCANCEL IDRETRY retry
            Abort
        ${EndIf}
        System::Call 'kernel32::CloseHandle(p r0)'
    ${EndIf}
!macroend

!macro Provider ID
    WriteRegStr HKCU "Software\Classes\CLSID\${ID}\InProcServer32" "" "$INSTDIR\${SHIM}"
    WriteRegStr HKCU "Software\Classes\CLSID\${ID}\InProcServer32" "ThreadingModel" "Apartment"
!macroend

!macro RemoveProvider ID
    ReadRegStr $0 HKCU "Software\Classes\CLSID\${ID}\InProcServer32" ""
    ${If} $0 == "$INSTDIR\${SHIM}"
        DeleteRegKey HKCU "Software\Classes\CLSID\${ID}"
    ${EndIf}
!macroend

!macro Associate EXT LABEL ID
    WriteRegStr HKCU "Software\Classes\Kontur3D.${EXT}\${HANDLER}" "" "${ID}"
    ReadRegStr $0 HKCR ".${EXT}\${HANDLER}" ""
    ReadRegStr $1 HKCR "SystemFileAssociations\.${EXT}\${HANDLER}" ""
    ${If} $0 == ""
    ${AndIf} $1 == ""
        WriteRegStr HKCU "Software\Classes\SystemFileAssociations\.${EXT}\${HANDLER}" "" "${ID}"
    ${EndIf}
    WriteRegStr HKCU "Software\Classes\Kontur3D.${EXT}" "" "${LABEL}"
    WriteRegStr HKCU "Software\Classes\Kontur3D.${EXT}\DefaultIcon" "" '"$INSTDIR\Kontur3D.exe",0'
    WriteRegStr HKCU "Software\Classes\Kontur3D.${EXT}\shell\open\command" "" '"$INSTDIR\Kontur3D.exe" "%1"'
    WriteRegStr HKCU "Software\Classes\.${EXT}\OpenWithProgids" "Kontur3D.${EXT}" ""
    WriteRegStr HKCU "Software\Classes\Applications\Kontur3D.exe\SupportedTypes" ".${EXT}" ""
    WriteRegStr HKCU "Software\Kontur3D\Capabilities\FileAssociations" ".${EXT}" "Kontur3D.${EXT}"
!macroend

!macro Unassociate EXT ID
    ReadRegStr $0 HKCU "Software\Classes\SystemFileAssociations\.${EXT}\${HANDLER}" ""
    ReadRegStr $1 HKCU "Software\Classes\CLSID\${ID}\InProcServer32" ""
    ${If} $0 == "${ID}"
    ${AndIf} $1 == "$INSTDIR\${SHIM}"
        DeleteRegKey HKCU "Software\Classes\SystemFileAssociations\.${EXT}\${HANDLER}"
    ${EndIf}
    DeleteRegKey HKCU "Software\Classes\Kontur3D.${EXT}"
    DeleteRegValue HKCU "Software\Classes\.${EXT}\OpenWithProgids" "Kontur3D.${EXT}"
!macroend

Section
    !insertmacro CheckClosed
    SetOutPath "$INSTDIR"
    File /r /x "${SHIM}" "${PAYLOAD}\*"
    SetOverwrite off
    File "${PAYLOAD}\${SHIM}"
    SetOverwrite on
    SetRegView 64
    !insertmacro Provider "${STREAM}"
    !insertmacro Provider "${ITEM}"
    WriteRegDWORD HKCU "Software\Classes\CLSID\${ITEM}" "DisableProcessIsolation" 1
    SetRegView 32
    WriteUninstaller "$INSTDIR\Uninstall.exe"
    WriteRegStr HKCU "Software\Kontur3D" "InstallDir" "$INSTDIR"
    WriteRegStr HKCU "Software\Kontur3D\Capabilities" "ApplicationName" "Контур 3D"
    WriteRegStr HKCU "Software\Kontur3D\Capabilities" "ApplicationDescription" "Просмотр моделей OBJ, PLY, STL, FBX, GLB, glTF и STEP"
    WriteRegStr HKCU "Software\Kontur3D\Capabilities" "ApplicationIcon" '"$INSTDIR\Kontur3D.exe",0'
    WriteRegStr HKCU "Software\RegisteredApplications" "Kontur3D" "Software\Kontur3D\Capabilities"
    WriteRegStr HKCU "Software\Classes\Applications\Kontur3D.exe" "FriendlyAppName" "Контур 3D"
    WriteRegStr HKCU "Software\Classes\Applications\Kontur3D.exe\shell\open\command" "" '"$INSTDIR\Kontur3D.exe" "%1"'
    SetRegView 64
    !insertmacro Associate "obj" "Модель OBJ" "${ITEM}"
    !insertmacro Associate "ply" "Модель PLY" "${STREAM}"
    !insertmacro Associate "stl" "Модель STL" "${STREAM}"
    !insertmacro Associate "fbx" "Модель FBX" "${ITEM}"
    !insertmacro Associate "glb" "Модель GLB" "${ITEM}"
    !insertmacro Associate "gltf" "Модель glTF" "${ITEM}"
    !insertmacro Associate "step" "Модель STEP" "${STREAM}"
    !insertmacro Associate "stp" "Модель STEP" "${STREAM}"
    SetRegView 32
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Kontur3D" "DisplayName" "Контур 3D"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Kontur3D" "DisplayVersion" "1.1.0"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Kontur3D" "UninstallString" '"$INSTDIR\Uninstall.exe"'
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Kontur3D" "DisplayIcon" "$INSTDIR\Kontur3D.exe"
    WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Kontur3D" "NoModify" 1
    WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Kontur3D" "NoRepair" 1
    CreateShortcut "$SMPROGRAMS\Контур 3D.lnk" "$INSTDIR\Kontur3D.exe"
    System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd

Section "Uninstall"
    !insertmacro CheckClosed
    SetRegView 64
    !insertmacro Unassociate "obj" "${ITEM}"
    !insertmacro Unassociate "ply" "${STREAM}"
    !insertmacro Unassociate "stl" "${STREAM}"
    !insertmacro Unassociate "fbx" "${ITEM}"
    !insertmacro Unassociate "glb" "${ITEM}"
    !insertmacro Unassociate "gltf" "${ITEM}"
    !insertmacro Unassociate "step" "${STREAM}"
    !insertmacro Unassociate "stp" "${STREAM}"
    !insertmacro RemoveProvider "${ITEM}"
    !insertmacro RemoveProvider "${STREAM}"
    SetRegView 32
    DeleteRegKey HKCU "Software\Classes\Applications\Kontur3D.exe"
    DeleteRegValue HKCU "Software\RegisteredApplications" "Kontur3D"
    DeleteRegKey HKCU "Software\Kontur3D"
    DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Kontur3D"
    Delete "$SMPROGRAMS\Контур 3D.lnk"
    !include "${PAYLOAD}\..\remove.nsh"
    RMDir "$INSTDIR\step"
    RMDir "$INSTDIR\licenses"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR"
    System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd
