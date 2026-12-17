; windows-installer.nsi — instalador para Windows 7 en adelante de una app de Sculptor Observatorium.
; © 2026 Santiago Roland, Sculptor Astro Soft. GNU General Public License, versión 3 o posterior.
;
; Común a las apps de la familia: no tiene nada propio de esta app; todo llega por -D. Se arma en Linux con
; NSIS (apt install nsis) a partir de la carpeta que deja observatorium/windows/make-app.sh:
;
;   makensis -DAPP=heliographia -DNAME=Heliographia -DVERSION=0.1 -DVERNUM=0.1.0.0 \
;            -DSRC=…/windows/build/i686/heliographia-win7-i686 -DICON=art/icon/heliographia.ico \
;            -DOUTFILE=heliographia-win7-setup.exe tools/windows-installer.nsi
;
; Instala en «Archivos de programa\Sculptor Observatorium\<Nombre>», con acceso en el menú Inicio (carpeta
; «Sculptor Observatorium») y, si se elige, en el escritorio. Queda en «Agregar o quitar programas». El
; desinstalador sigue la regla de la familia (uninstall.sh): borra lo instalado y después PREGUNTA si se
; borran los archivos del usuario (%LOCALAPPDATA%\<app>), por omisión no; nunca toca
; %LOCALAPPDATA%\sculptor-astro-soft (el idioma y el perfil que comparten todas las apps).

!ifndef APP | NAME | VERSION | SRC | OUTFILE
  !error "Faltan -DAPP, -DNAME, -DVERSION, -DSRC u -DOUTFILE"
!endif
!ifndef VERNUM
  !define VERNUM "0.0.0.0"
!endif

Unicode true
SetCompressor /SOLID lzma
ManifestSupportedOS all
RequestExecutionLevel admin

!define SUITE "Sculptor Observatorium"
!define PUBLISHER "Sculptor Astro Soft"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Sculptor Observatorium ${NAME}"
!define DIR_KEY "Software\Sculptor Astro Soft\${NAME}"

Name "${NAME}"
Caption "${NAME} ${VERSION}"
OutFile "${OUTFILE}"
InstallDir "$PROGRAMFILES\${SUITE}\${NAME}"
InstallDirRegKey HKLM "${DIR_KEY}" "InstallDir"
BrandingText "${PUBLISHER} · ${SUITE}"

VIProductVersion "${VERNUM}"
VIAddVersionKey /LANG=0 "ProductName" "${NAME}"
VIAddVersionKey /LANG=0 "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=0 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=0 "CompanyName" "${PUBLISHER}"
VIAddVersionKey /LANG=0 "LegalCopyright" "© 2026 Santiago Roland, ${PUBLISHER}. GPL v3 o posterior."
VIAddVersionKey /LANG=0 "FileDescription" "${NAME} ${VERSION} — instalador"

!include "MUI2.nsh"
!include "FileFunc.nsh"

!ifdef ICON
  !define MUI_ICON "${ICON}"
  !define MUI_UNICON "${ICON}"
!endif
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\bin\${APP}.exe"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${SRC}\LICENSE.txt"
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

; Los idiomas de las apps: español, inglés, francés y portugués. El instalador elige el de Windows.
!insertmacro MUI_LANGUAGE "Spanish"
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "French"
!insertmacro MUI_LANGUAGE "Portuguese"

LangString SecApp ${LANG_SPANISH} "${NAME} (obligatorio)"
LangString SecApp ${LANG_ENGLISH} "${NAME} (required)"
LangString SecApp ${LANG_FRENCH} "${NAME} (obligatoire)"
LangString SecApp ${LANG_PORTUGUESE} "${NAME} (obrigatório)"
LangString SecDesk ${LANG_SPANISH} "Acceso en el escritorio"
LangString SecDesk ${LANG_ENGLISH} "Desktop shortcut"
LangString SecDesk ${LANG_FRENCH} "Raccourci sur le bureau"
LangString SecDesk ${LANG_PORTUGUESE} "Atalho na área de trabalho"
LangString AskUser ${LANG_SPANISH} "¿Borrar también tus archivos de ${NAME}?$\r$\n$\r$\n$LOCALAPPDATA\${APP}$\r$\n$\r$\nSon tus observaciones, preferencias y datos. No se pueden recuperar. Si los conservás, siguen ahí al volver a instalar ${NAME}."
LangString AskUser ${LANG_ENGLISH} "Also delete your ${NAME} files?$\r$\n$\r$\n$LOCALAPPDATA\${APP}$\r$\n$\r$\nThey are your observations, preferences and data. They cannot be recovered. If you keep them, they will still be there if you install ${NAME} again."
LangString AskUser ${LANG_FRENCH} "Supprimer aussi vos fichiers de ${NAME} ?$\r$\n$\r$\n$LOCALAPPDATA\${APP}$\r$\n$\r$\nCe sont vos observations, préférences et données. Ils ne peuvent pas être récupérés. Si vous les gardez, ils seront toujours là si vous réinstallez ${NAME}."
LangString AskUser ${LANG_PORTUGUESE} "Apagar também os seus arquivos do ${NAME}?$\r$\n$\r$\n$LOCALAPPDATA\${APP}$\r$\n$\r$\nSão as suas observações, preferências e dados. Não podem ser recuperados. Se os mantiver, continuarão lá ao instalar o ${NAME} de novo."

Section "!$(SecApp)" SEC_APP
  SectionIn RO
  SetShellVarContext all
  ; Una versión anterior en la misma carpeta: se desinstala en silencio (sin tocar los archivos del usuario),
  ; así no quedan archivos viejos mezclados con los nuevos.
  IfFileExists "$INSTDIR\uninstall.exe" 0 +2
    ExecWait '"$INSTDIR\uninstall.exe" /S _?=$INSTDIR'

  SetOutPath "$INSTDIR"
  File /r /x "LEEME.txt" "${SRC}\*.*"

  WriteUninstaller "$INSTDIR\uninstall.exe"
  CreateDirectory "$SMPROGRAMS\${SUITE}"
  CreateShortcut "$SMPROGRAMS\${SUITE}\${NAME}.lnk" "$INSTDIR\bin\${APP}.exe" "" "$INSTDIR\bin\${APP}.exe" 0

  WriteRegStr HKLM "${DIR_KEY}" "InstallDir" "$INSTDIR"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayName" "${NAME}"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINST_KEY}" "Publisher" "${PUBLISHER}"
  WriteRegStr HKLM "${UNINST_KEY}" "URLInfoAbout" "https://sculptor-astro.net/escritorio/${APP}.html"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\bin\${APP}.exe"
  WriteRegStr HKLM "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINST_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKLM "${UNINST_KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  IntFmt $0 "0x%08X" $0
  WriteRegDWORD HKLM "${UNINST_KEY}" "EstimatedSize" "$0"
SectionEnd

Section "$(SecDesk)" SEC_DESK
  SetShellVarContext all
  CreateShortcut "$DESKTOP\${NAME}.lnk" "$INSTDIR\bin\${APP}.exe" "" "$INSTDIR\bin\${APP}.exe" 0
SectionEnd

Section "Uninstall"
  SetShellVarContext all
  Delete "$DESKTOP\${NAME}.lnk"
  Delete "$SMPROGRAMS\${SUITE}\${NAME}.lnk"
  RMDir "$SMPROGRAMS\${SUITE}"            ; solo si quedó vacía (otras apps de la suite)
  ; Solo lo que instaló (por si la carpeta elegida tenía otras cosas): lo que arma make-app.sh.
  RMDir /r "$INSTDIR\bin"
  RMDir /r "$INSTDIR\lib"
  RMDir /r "$INSTDIR\etc"
  RMDir /r "$INSTDIR\share"
  RMDir /r "$INSTDIR\tests"
  Delete "$INSTDIR\README.md.txt"
  Delete "$INSTDIR\LICENSE.txt"
  Delete "$INSTDIR\pruebas.cmd"
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"
  RMDir "$INSTDIR\.."                      ; «Sculptor Observatorium», solo si quedó vacía
  DeleteRegKey HKLM "${UNINST_KEY}"
  DeleteRegKey HKLM "${DIR_KEY}"
  DeleteRegKey /ifempty HKLM "Software\Sculptor Astro Soft"

  ; Los archivos del usuario: los de quien desinstala. Por omisión (y en silencio, /S) se conservan.
  SetShellVarContext current
  IfFileExists "$LOCALAPPDATA\${APP}\*.*" 0 done
    MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2 "$(AskUser)" /SD IDNO IDNO done
    RMDir /r "$LOCALAPPDATA\${APP}"
  done:
SectionEnd
