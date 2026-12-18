Unicode true
!include "MUI2.nsh"

!include "LogicLib.nsh"
!include "x64.nsh"
!define STREAM "{B3CE426E-97EF-46C8-A847-F183F2C37162}"
!define ITEM "{71EF995A-ACE8-4561-B416-CC3E4650F319}"
!define HANDLER "ShellEx\{E357FCCD-A995-4576-B01F-234630154E96}"
!define SHIM "KonturThumbnail-1.1.0.dll"
Name "$(AppTitle) 1.4.1"
VIProductVersion "1.4.1.0"
VIAddVersionKey "ProductName" "Kontur 3D"
VIAddVersionKey "FileDescription" "Kontur 3D Setup"
VIAddVersionKey "FileVersion" "1.4.1"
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
!define MUI_FINISHPAGE_RUN_TEXT "$(LaunchViewer)"
!define MUI_FINISHPAGE_RUN_NOTCHECKED
!define MUI_FINISHPAGE_SHOWREADME
!define MUI_FINISHPAGE_SHOWREADME_TEXT "$(Defaults)"
!define MUI_FINISHPAGE_SHOWREADME_FUNCTION DefaultApps
!define MUI_FINISHPAGE_SHOWREADME_NOTCHECKED

!define MUI_PAGE_CUSTOMFUNCTION_PRE DirectoryPage
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Russian"

LangString LaunchViewer ${LANG_ENGLISH} "Launch Kontur 3D"
LangString LaunchViewer ${LANG_RUSSIAN} "Открыть Контур 3D"
LangString Defaults ${LANG_ENGLISH} "Open default app settings"
LangString Defaults ${LANG_RUSSIAN} "Открыть параметры приложений по умолчанию"
LangString Requires64 ${LANG_ENGLISH} "Kontur 3D requires 64-bit Windows."
LangString Requires64 ${LANG_RUSSIAN} "Требуется 64-разрядная версия Windows."
LangString Upgrade ${LANG_ENGLISH} "Update Kontur 3D to version 1.4.1?"
LangString Upgrade ${LANG_RUSSIAN} "Обновить Контур 3D до версии 1.4.1?"
LangString CloseViewer ${LANG_ENGLISH} "Close Kontur 3D and retry. If it is already closed, check your folder permissions."
LangString CloseViewer ${LANG_RUSSIAN} "Закройте Контур 3D и повторите попытку. Если окно уже закрыто, проверьте доступ к папке."
LangString AppDescription ${LANG_ENGLISH} "View OBJ, PLY, STL, FBX, GLB, glTF and STEP models"
LangString AppDescription ${LANG_RUSSIAN} "Просмотр моделей OBJ, PLY, STL, FBX, GLB, glTF и STEP"
LangString ModelOBJ ${LANG_ENGLISH} "OBJ model"
LangString ModelOBJ ${LANG_RUSSIAN} "Модель OBJ"
LangString ModelPLY ${LANG_ENGLISH} "PLY model"
LangString ModelPLY ${LANG_RUSSIAN} "Модель PLY"
LangString ModelSTL ${LANG_ENGLISH} "STL model"
LangString ModelSTL ${LANG_RUSSIAN} "Модель STL"
LangString ModelFBX ${LANG_ENGLISH} "FBX model"
LangString ModelFBX ${LANG_RUSSIAN} "Модель FBX"
LangString ModelGLB ${LANG_ENGLISH} "GLB model"
LangString ModelGLB ${LANG_RUSSIAN} "Модель GLB"
LangString ModelglTF ${LANG_ENGLISH} "glTF model"
LangString ModelglTF ${LANG_RUSSIAN} "Модель glTF"
LangString ModelSTEP ${LANG_ENGLISH} "STEP model"
LangString ModelSTEP ${LANG_RUSSIAN} "Модель STEP"
LangString AppTitle ${LANG_ENGLISH} "Kontur 3D"
LangString AppTitle ${LANG_RUSSIAN} "Контур 3D"

Function DefaultApps
    ExecShell "open" "ms-settings:defaultapps"
FunctionEnd

!macro DetectLanguage
    System::Call 'kernel32::GetUserDefaultUILanguage() i.r0'
    IntOp $0 $0 & 0x3ff
    StrCpy $LANGUAGE ${LANG_ENGLISH}
    ${If} $0 == 25
        StrCpy $LANGUAGE ${LANG_RUSSIAN}
    ${EndIf}
!macroend

Function un.onInit
    !insertmacro DetectLanguage
FunctionEnd

Function .onInit
    !insertmacro DetectLanguage
    ${IfNot} ${RunningX64}
        MessageBox MB_OK "$(Requires64)" /SD IDOK
        Abort
    ${EndIf}
FunctionEnd

Function DirectoryPage
    ReadRegStr $0 HKCU "Software\Kontur3D" "InstallDir"
    ${If} $0 != ""
    ${AndIf} ${FileExists} "$0\Kontur3D.exe"
        StrCpy $INSTDIR "$0"
        MessageBox MB_OKCANCEL "$(Upgrade)$\r$\n$INSTDIR" /SD IDOK IDOK update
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
            MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(CloseViewer)" /SD IDCANCEL IDRETRY retry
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
    ReadRegStr $9 HKCU "Software\Kontur3D" "InstallDir"
    WriteUninstaller "$INSTDIR\Uninstall.exe"
    WriteRegStr HKCU "Software\Kontur3D" "InstallDir" "$INSTDIR"
    WriteRegStr HKCU "Software\Kontur3D\Capabilities" "ApplicationName" "$(AppTitle)"
    WriteRegStr HKCU "Software\Kontur3D\Capabilities" "ApplicationDescription" "$(AppDescription)"
    WriteRegStr HKCU "Software\Kontur3D\Capabilities" "ApplicationIcon" '"$INSTDIR\Kontur3D.exe",0'
    WriteRegStr HKCU "Software\RegisteredApplications" "Kontur3D" "Software\Kontur3D\Capabilities"
    WriteRegStr HKCU "Software\Classes\Applications\Kontur3D.exe" "FriendlyAppName" "$(AppTitle)"
    WriteRegStr HKCU "Software\Classes\Applications\Kontur3D.exe\shell\open\command" "" '"$INSTDIR\Kontur3D.exe" "%1"'
    SetRegView 64
    !insertmacro Associate "obj" "$(ModelOBJ)" "${ITEM}"
    !insertmacro Associate "ply" "$(ModelPLY)" "${STREAM}"
    !insertmacro Associate "stl" "$(ModelSTL)" "${STREAM}"
    !insertmacro Associate "fbx" "$(ModelFBX)" "${ITEM}"
    !insertmacro Associate "glb" "$(ModelGLB)" "${ITEM}"
    !insertmacro Associate "gltf" "$(ModelglTF)" "${ITEM}"
    !insertmacro Associate "step" "$(ModelSTEP)" "${STREAM}"
    !insertmacro Associate "stp" "$(ModelSTEP)" "${STREAM}"
    SetRegView 32
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Kontur3D" "DisplayName" "$(AppTitle)"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Kontur3D" "DisplayVersion" "1.4.1"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Kontur3D" "UninstallString" '"$INSTDIR\Uninstall.exe"'
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Kontur3D" "DisplayIcon" "$INSTDIR\Kontur3D.exe"
    WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Kontur3D" "NoModify" 1
    WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Kontur3D" "NoRepair" 1
    ReadRegStr $0 HKCU "Software\Kontur3D" "ShortcutName"
    ${If} $0 == ""
    ${AndIf} $9 == "$INSTDIR"
        StrCpy $0 "Контур 3D"
    ${EndIf}
    ${If} $0 != "$(AppTitle)"
        ${If} $0 == "Контур 3D"
        ${OrIf} $0 == "Kontur 3D"
            Delete "$SMPROGRAMS\$0.lnk"
        ${EndIf}
    ${EndIf}
    WriteRegStr HKCU "Software\Kontur3D" "ShortcutName" "$(AppTitle)"
    CreateShortcut "$SMPROGRAMS\$(AppTitle).lnk" "$INSTDIR\Kontur3D.exe"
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
    ReadRegStr $0 HKCU "Software\Kontur3D" "ShortcutName"
    ${If} $0 == "Контур 3D"
    ${OrIf} $0 == "Kontur 3D"
        Delete "$SMPROGRAMS\$0.lnk"
    ${EndIf}
    DeleteRegKey HKCU "Software\Kontur3D"
    DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Kontur3D"

    !include "${PAYLOAD}\..\remove.nsh"
    RMDir "$INSTDIR\step"
    RMDir "$INSTDIR\licenses"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR"
    System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd
