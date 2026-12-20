; usbnt.nsi -- NSIS-Installer fuer FreeBSD-USB unter Windows NT 4.0
;
; Zweisprachig (Deutsch/English): Auswahl beim Start; die Wahl landet in
; HKLM\SOFTWARE\UsbNt "Sprache" und gilt fuer alle Programme des Treibers.
;
; Bauen:   sh installer-nsis/bau-nsis.sh  (Fassung aus FASSUNG, Vorgabe unten)
;
; Der Installer richtet NICHTS selbst in der Registry ein.  Er ruft
; USBINST.EXE -- dieselbe gepruefte Logik wie USBSETUP.EXE:
;   usbinst pruefen               fremde Maus-/Tastatur-/USB-Treiber finden
;   usbinst abschalten <fund>     angehakte Funde abschalten (alter Wert gesichert)
;   usbinst ein <art> -seriell n  Treiber, Dienst, Klassenwerte, Werkzeuge
;   usbinst taste 4|5 <belegung>  Maustasten 4 und 5
;   usbinst aus                   (Deinstallation) alles zurueck, auch Abgeschaltetes
; Aendert sich dort etwas, gilt es hier automatisch mit.

Unicode false                        ; NT 4.0: ANSI-Installer
SetCompressor /SOLID lzma
RequestExecutionLevel admin

!ifndef FASSUNG
  !define FASSUNG "2026.12.20.7"
!endif
!ifndef TREIBER                      ; Ordner mit usbnt/uhcint/ohcint/ehcint/xhcint.sys
  !define TREIBER "..\bin\${FASSUNG}"
!endif
!ifndef PAKET                        ; Ordner mit USBINST.EXE und den Werkzeugen
  !define PAKET "..\installer-mit-werkzeugen"
!endif
!ifndef XBOX                         ; Gamepad-Paket: USBXBOX.SYS, XBOXINST, usbjoy
  !define XBOX "..\installer-xbox"
!endif

!define NAME      "FreeBSD-USB für NT 4.0"    ; Uninstall-Eintrag (sprachneutral genug)
!define KURZ      "UsbNt"
!define UNINST    "Software\Microsoft\Windows\CurrentVersion\Uninstall\${KURZ}"

Name    "$(T_NAME)"
OutFile "usbnt-setup-${FASSUNG}.exe"
InstallDir "$PROGRAMFILES\FreeBSD-USB"
InstallDirRegKey HKLM "${UNINST}" "InstallLocation"
ShowInstDetails show
ShowUninstDetails show
BrandingText "FreeBSD-USB ${FASSUNG}"

VIProductVersion "${FASSUNG}"
VIAddVersionKey /LANG=1031 "ProductName"     "${NAME}"
VIAddVersionKey /LANG=1031 "FileDescription" "Installer FreeBSD-USB für NT 4.0"
VIAddVersionKey /LANG=1031 "FileVersion"     "${FASSUNG}"
VIAddVersionKey /LANG=1031 "ProductVersion"  "${FASSUNG}"
VIAddVersionKey /LANG=1031 "LegalCopyright"  "BSD-Lizenz (FreeBSD-USB-Stapel)"
VIAddVersionKey /LANG=1033 "ProductName"     "FreeBSD USB for NT 4.0"
VIAddVersionKey /LANG=1033 "FileDescription" "Installer FreeBSD USB for NT 4.0"
VIAddVersionKey /LANG=1033 "FileVersion"     "${FASSUNG}"
VIAddVersionKey /LANG=1033 "ProductVersion"  "${FASSUNG}"
VIAddVersionKey /LANG=1033 "LegalCopyright"  "BSD license (FreeBSD USB stack)"

!include "MUI2.nsh"
!include "nsDialogs.nsh"
!include "LogicLib.nsh"
!include "Sections.nsh"
!include "FileFunc.nsh"
!include "TextFunc.nsh"
!include "WordFunc.nsh"
!include "WinVer.nsh"

!define MUI_ICON   "..\quelle\werkzeug\res\usbsetup.ico"
!define MUI_UNICON "..\quelle\werkzeug\res\usbsetup.ico"
!define MUI_ABORTWARNING

; Sprachauswahl beim Start; die Wahl gilt auch fuer alle Programme des
; Treibers (HKLM\SOFTWARE\UsbNt "Sprache", gelesen von sprache.h).
!define MUI_LANGDLL_ALLLANGUAGES
!define MUI_LANGDLL_REGISTRY_ROOT      HKLM
!define MUI_LANGDLL_REGISTRY_KEY       "SOFTWARE\UsbNt"
!define MUI_LANGDLL_REGISTRY_VALUENAME "Installer Language"
!define MUI_LANGDLL_WINDOWTITLE        "FreeBSD-USB ${FASSUNG}"
!define MUI_LANGDLL_INFO               "Sprache / Language:"

!define MUI_WELCOMEPAGE_TITLE "FreeBSD-USB ${FASSUNG}"
!define MUI_WELCOMEPAGE_TEXT "$(T_WILLKOMMEN)"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_COMPONENTS
Page custom EinstellungenZeigen EinstellungenVerlassen
Page custom FundeZeigen FundeVerlassen
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TEXT "$(T_FERTIG)"
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_UNPAGE_FINISH

!insertmacro MUI_LANGUAGE "German"
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_RESERVEFILE_LANGDLL

; --------------------------------------------------------------------
;  Texte (Deutsch / English)
; --------------------------------------------------------------------
LangString T_NAME ${LANG_GERMAN}  "FreeBSD-USB für NT 4.0"
LangString T_NAME ${LANG_ENGLISH} "FreeBSD USB for NT 4.0"
LangString T_WILLKOMMEN ${LANG_GERMAN}  "Dieser Assistent richtet den USB-Treiber für Windows NT 4.0 ein: UHCI, OHCI, EHCI und xHCI, dazu Tastatur, Maus, Massenspeicher, CD/DVD und Drucker.$\r$\n$\r$\nVorher wird geprüft, ob fremde Maus-, Tastatur- oder USB-Treiber eingerichtet sind, die sich mit diesem Treiber nicht vertragen.$\r$\n$\r$\nDanach ist ein Neustart nötig.$\r$\n$\r$\nGeht beim Start etwas schief: beim Booten LEERTASTE drücken und die letzte als funktionierend bekannte Konfiguration wählen."
LangString T_WILLKOMMEN ${LANG_ENGLISH} "This wizard installs the USB driver for Windows NT 4.0: UHCI, OHCI, EHCI and xHCI, plus keyboard, mouse, mass storage, CD/DVD and printers.$\r$\n$\r$\nFirst it checks whether third-party mouse, keyboard or USB drivers are installed that do not get along with this driver.$\r$\n$\r$\nA restart is required afterwards.$\r$\n$\r$\nIf something goes wrong at startup: press the SPACEBAR while booting and choose the Last Known Good Configuration."
LangString T_FERTIG ${LANG_GERMAN}  "Der Treiber ist eingerichtet und wird beim nächsten Start geladen."
LangString T_FERTIG ${LANG_ENGLISH} "The driver is installed and will be loaded at the next start."

LangString SEC_TREIBER ${LANG_GERMAN}  "USB-Treiber"
LangString SEC_TREIBER ${LANG_ENGLISH} "USB driver"
LangString SEC_PCI ${LANG_GERMAN}  "PCI-Scan und Gerätemanager"
LangString SEC_PCI ${LANG_ENGLISH} "PCI scan and Device Manager"
LangString SEC_WERKZEUGE ${LANG_GERMAN}  "Zusatzprogramme"
LangString SEC_WERKZEUGE ${LANG_ENGLISH} "Additional programs"
LangString D_TREIBER ${LANG_GERMAN}  "Der Treiber in allen fünf Fassungen (die gewählte wird eingerichtet), USBINST/USBSETUP, Reiter für Maus- und Sondertasten."
LangString D_TREIBER ${LANG_ENGLISH} "The driver in all five variants (the chosen one is installed), USBINST/USBSETUP, tabs for mouse buttons and special keys."
LangString D_PCI ${LANG_GERMAN}  "PCISCAN.SYS (Dienst PciScan, startet automatisch) und der Gerätemanager mit PCI-Namen. Ohne ihn zeigt der Gerätemanager keine PCI-Geräte."
LangString D_PCI ${LANG_ENGLISH} "PCISCAN.SYS (PciScan service, starts automatically) and the Device Manager with PCI names. Without it the Device Manager shows no PCI devices."
LangString SEC_XBOX ${LANG_GERMAN}  "Gamepads (Xbox-Controller)"
LangString SEC_XBOX ${LANG_ENGLISH} "Gamepads (Xbox controllers)"
LangString D_XBOX ${LANG_GERMAN}  "Xbox 360, Xbox One und Series X|S (Kabel) sowie HID-Gamepads als Windows-Joystick, mit Vibration. Nur mit USBNT (alle Controller)."
LangString D_XBOX ${LANG_ENGLISH} "Xbox 360, Xbox One and Series X|S (wired) plus HID gamepads as Windows joysticks, with rumble. Only with USBNT (all controllers)."
LangString M_XBOX_EINZELN ${LANG_GERMAN}  "Gamepads nicht eingerichtet: USBXBOX.SYS braucht USBNT (alle Controller), nicht die Einzelbauform. Der USB-Treiber selbst ist eingerichtet."
LangString M_XBOX_EINZELN ${LANG_ENGLISH} "Gamepads not installed: USBXBOX.SYS needs USBNT (all controllers), not a single-type driver. The USB driver itself is installed."
LangString M_XBOX_FEHLER ${LANG_GERMAN}  "XBOXINST meldet einen Fehler ($R0). Einzelheiten in der Liste. Der USB-Treiber selbst ist eingerichtet."
LangString M_XBOX_FEHLER ${LANG_ENGLISH} "XBOXINST reports an error ($R0). Details in the list. The USB driver itself is installed."
LangString D_WERKZEUGE ${LANG_GERMAN}  "USBTASTEN (USB-Laufwerk sicher entfernen, Medien- und Sondertasten), USBTEST, USBGERAET, USBDRUCK. Der Treiber braucht sie nicht."
LangString D_WERKZEUGE ${LANG_ENGLISH} "USBTASTEN (safely remove USB drives, media and special keys), USBTEST, USBGERAET, USBDRUCK. The driver does not need them."

LangString M_NUR_NT ${LANG_GERMAN}  "Dieser Treiber ist für Windows NT 4.0."
LangString M_NUR_NT ${LANG_ENGLISH} "This driver is for Windows NT 4.0."
LangString M_ADMIN ${LANG_GERMAN}  "Bitte als Administrator anmelden."
LangString M_ADMIN ${LANG_ENGLISH} "Please log on as an administrator."
LangString M_ABSCHALTEN ${LANG_GERMAN}  "Abschalten:"
LangString M_ABSCHALTEN ${LANG_ENGLISH} "Disabling:"
LangString M_USBINST_FEHLER ${LANG_GERMAN}  "USBINST meldet Fehler"
LangString M_USBINST_FEHLER ${LANG_ENGLISH} "USBINST reports an error"
LangString M_GESCHEITERT ${LANG_GERMAN}  "Das Einrichten ist gescheitert (USBINST: $R0).$\r$\nEinzelheiten stehen in der Liste oben.$\r$\nAn der Registry wurde nichts weiter verändert."
LangString M_GESCHEITERT ${LANG_ENGLISH} "Installation failed (USBINST: $R0).$\r$\nDetails are in the list above.$\r$\nNothing else was changed in the registry."
LangString M_AUS_FEHLER ${LANG_GERMAN}  "USBINST aus meldet einen Fehler ($0). Einzelheiten in der Liste."
LangString M_AUS_FEHLER ${LANG_ENGLISH} "USBINST aus reports an error ($0). Details in the list."

LangString L_EINRICHTEN ${LANG_GERMAN}  "USB einrichten (USBSETUP)"
LangString L_EINRICHTEN ${LANG_ENGLISH} "USB Setup (USBSETUP)"
LangString L_DEVMGR ${LANG_GERMAN}  "Gerätemanager"
LangString L_DEVMGR ${LANG_ENGLISH} "Device Manager"
LangString L_LIESMICH ${LANG_GERMAN}  "Liesmich"
LangString L_LIESMICH ${LANG_ENGLISH} "Readme"
LangString L_DEINST ${LANG_GERMAN}  "Deinstallieren"
LangString L_DEINST ${LANG_ENGLISH} "Uninstall"
LangString F_LIESMICH ${LANG_GERMAN}  "LIESMICH.TXT"
LangString F_LIESMICH ${LANG_ENGLISH} "README.TXT"

LangString E_TITEL ${LANG_GERMAN}  "Einstellungen"
LangString E_TITEL ${LANG_ENGLISH} "Settings"
LangString E_UNTER ${LANG_GERMAN}  "Welche Controller, Diagnose und Maustasten"
LangString E_UNTER ${LANG_ENGLISH} "Which controllers, diagnostics and mouse buttons"
LangString E_TREIBER ${LANG_GERMAN}  "Treiber"
LangString E_TREIBER ${LANG_ENGLISH} "Driver"
LangString E_ART0 ${LANG_GERMAN}  "USBNT -- alle Controller (empfohlen)"
LangString E_ART0 ${LANG_ENGLISH} "USBNT -- all controllers (recommended)"
LangString E_ART1 ${LANG_GERMAN}  "UHCINT -- nur UHCI (USB 1.1, Intel/VIA)"
LangString E_ART1 ${LANG_ENGLISH} "UHCINT -- UHCI only (USB 1.1, Intel/VIA)"
LangString E_ART2 ${LANG_GERMAN}  "OHCINT -- nur OHCI (USB 1.1, AMD/SiS/ALi/NEC)"
LangString E_ART2 ${LANG_ENGLISH} "OHCINT -- OHCI only (USB 1.1, AMD/SiS/ALi/NEC)"
LangString E_ART3 ${LANG_GERMAN}  "EHCINT -- nur EHCI (USB 2.0)"
LangString E_ART3 ${LANG_ENGLISH} "EHCINT -- EHCI only (USB 2.0)"
LangString E_ART4 ${LANG_GERMAN}  "XHCINT -- nur xHCI (USB 3.x)"
LangString E_ART4 ${LANG_ENGLISH} "XHCINT -- xHCI only (USB 3.x)"
LangString E_DIAGNOSE ${LANG_GERMAN}  "Diagnoseausgabe:"
LangString E_DIAGNOSE ${LANG_ENGLISH} "Diagnostic output:"
LangString E_SER0 ${LANG_GERMAN}  "Aus (Vorgabe)"
LangString E_SER0 ${LANG_ENGLISH} "Off (default)"
LangString E_SER1 ${LANG_GERMAN}  "COM1 (nur zur Fehlersuche)"
LangString E_SER1 ${LANG_ENGLISH} "COM1 (for troubleshooting only)"
LangString E_SER2 ${LANG_GERMAN}  "COM2 (nur zur Fehlersuche)"
LangString E_SER2 ${LANG_ENGLISH} "COM2 (for troubleshooting only)"
LangString E_TASTE4 ${LANG_GERMAN}  "Maustaste 4:"
LangString E_TASTE4 ${LANG_ENGLISH} "Mouse button 4:"
LangString E_TASTE5 ${LANG_GERMAN}  "Maustaste 5:"
LangString E_TASTE5 ${LANG_ENGLISH} "Mouse button 5:"
LangString E_VBOX ${LANG_GERMAN}  "VirtualBox mit USB 3.0 (xHCI-Schrittmodus aus)"
LangString E_VBOX ${LANG_ENGLISH} "VirtualBox with USB 3.0 (xHCI step mode off)"
LangString K_ZURUECK ${LANG_GERMAN}  "Zurück (Alt+Links)"
LangString K_ZURUECK ${LANG_ENGLISH} "Back (Alt+Left)"
LangString K_VOR ${LANG_GERMAN}  "Vorwärts (Alt+Rechts)"
LangString K_VOR ${LANG_ENGLISH} "Forward (Alt+Right)"
LangString K_MITTE ${LANG_GERMAN}  "Mittlere Maustaste"
LangString K_MITTE ${LANG_ENGLISH} "Middle button"
LangString K_DOPPEL ${LANG_GERMAN}  "Doppelklick"
LangString K_DOPPEL ${LANG_ENGLISH} "Double-click"
LangString K_KOPIE ${LANG_GERMAN}  "Kopieren (Strg+C)"
LangString K_KOPIE ${LANG_ENGLISH} "Copy (Ctrl+C)"
LangString K_EINF ${LANG_GERMAN}  "Einfügen (Strg+V)"
LangString K_EINF ${LANG_ENGLISH} "Paste (Ctrl+V)"
LangString K_AUS ${LANG_GERMAN}  "Aus"
LangString K_AUS ${LANG_ENGLISH} "Off"

LangString F_TITEL ${LANG_GERMAN}  "Unverträgliche Treiber"
LangString F_TITEL ${LANG_ENGLISH} "Conflicting drivers"
LangString F_UNTER ${LANG_GERMAN}  "Angehakte Einträge werden abgeschaltet; der alte Zustand wird gesichert"
LangString F_UNTER ${LANG_ENGLISH} "Checked entries are disabled; their previous state is saved"
LangString F_TEXT ${LANG_GERMAN}  "Diese Treiber und Programme vertragen sich nicht mit dem USB-Treiber. Beim Deinstallieren wird alles Abgeschaltete wiederhergestellt. PS/2 nur abschalten, wenn weder PS/2-Tastatur noch PS/2-Maus gebraucht wird."
LangString F_TEXT ${LANG_ENGLISH} "These drivers and programs do not get along with the USB driver. Uninstalling restores everything that was disabled. Only disable PS/2 if neither a PS/2 keyboard nor a PS/2 mouse is needed."
LangString F_MAUS ${LANG_GERMAN}  "Maustreiber"
LangString F_MAUS ${LANG_ENGLISH} "Mouse driver"
LangString F_AUTOSTART ${LANG_GERMAN}  "Autostart"
LangString F_AUTOSTART ${LANG_ENGLISH} "Startup"
LangString F_USB ${LANG_GERMAN}  "USB-Treiber"
LangString F_USB ${LANG_ENGLISH} "USB driver"

; --------------------------------------------------------------------
;  Auswahl aus der Einstellungsseite
; --------------------------------------------------------------------
Var Art            ; usbnt|uhci|ohci|ehci|xhci (Parameter fuer usbinst)
Var Dienst         ; usbnt|uhcint|...         (Dienstname, fuer XhciSchritt)
Var Seriell        ; 0|1|2
Var Taste4
Var Taste5
Var VBox           ; 1 = XhciSchritt 0 (VirtualBox USB 3.0)

Var hArt0
Var hArt1
Var hArt2
Var hArt3
Var hArt4
Var hSeriell
Var hTaste4
Var hTaste5
Var hVBox

Var FundAnzahl

; --------------------------------------------------------------------
;  Abschnitte
; --------------------------------------------------------------------
Section "$(SEC_TREIBER)" SecTreiber
  SectionIn RO
  SetOutPath "$INSTDIR"
  File "/oname=USBNT.SYS"  "${TREIBER}\usbnt.sys"
  File "/oname=UHCINT.SYS" "${TREIBER}\uhcint.sys"
  File "/oname=OHCINT.SYS" "${TREIBER}\ohcint.sys"
  File "/oname=EHCINT.SYS" "${TREIBER}\ehcint.sys"
  File "/oname=XHCINT.SYS" "${TREIBER}\xhcint.sys"
  File "${PAKET}\USBINST.EXE"
  File "${PAKET}\USBSETUP.EXE"
  File "${PAKET}\USBNT.INF"
  File "${PAKET}\LIESMICH.TXT"
  File "${PAKET}\README.TXT"
  File "${PAKET}\USBMAUS.CPL"
  File "${PAKET}\USBMAUSX.DLL"
  File "${PAKET}\USBTASTX.DLL"
SectionEnd

; PCI-Scan: PCISCAN.SYS liest den PCI-Bus fuer den Geraetemanager.  Liegt
; die Datei neben USBINST, richtet "usbinst ein" den Dienst PciScan ein
; (Start automatisch, seit 2026.11.18).  Ohne diesen Bestandteil zeigt der
; Geraetemanager nur die USB-Geraete.
Section "$(SEC_PCI)" SecPciScan
  SetOutPath "$INSTDIR"
  File "/oname=PCISCAN.SYS" "${TREIBER}\pciscan.sys"
  File "${PAKET}\DEVMGR.EXE"
  File "${PAKET}\DEVMGR.CPL"
  File "${PAKET}\PCI.IDS"
  File "${PAKET}\PCIHOLE.EXE"
  File "${PAKET}\CACERT.PEM"
SectionEnd

; Gamepads (Xbox 360/One/Series, HID): wahlweise, Vorgabe aus.  Die
; Dateien liegen neben USBINST; eingerichtet wird nach "usbinst ein" mit
; XBOXINST (dieselbe Logik wie im Gamepad-Paket: sichert den alten
; Joystick-Treiber und Gameport-Dienst, "xboxinst aus" stellt sie wieder
; her).  USBXBOX.SYS braucht die volle usbnt.sys, nicht die Einzelbauformen.
Section /o "$(SEC_XBOX)" SecXbox
  SetOutPath "$INSTDIR"
  File "${XBOX}\USBXBOX.SYS"
  File "${XBOX}\XBOXINST.EXE"
  File "${XBOX}\USBJOY.DLL"
  File "${XBOX}\USBJOY.CPL"
  File "${XBOX}\JOYTEST.EXE"
SectionEnd

Section "$(SEC_WERKZEUGE)" SecWerkzeuge
  SetOutPath "$INSTDIR"
  File "${PAKET}\USBTASTEN.EXE"
  File "${PAKET}\USBTEST.EXE"
  File "${PAKET}\USBGERAET.DLL"
  File "${PAKET}\USBDRUCK.EXE"
SectionEnd

; Laeuft zuletzt: erst wenn alle Dateien neben USBINST liegen, richtet
; "usbinst ein" sie mit ein.
Section "-Einrichten"
  SetOutPath "$INSTDIR"

  ; 0. Sprache fuer alle Programme des Treibers (sprache.h)
  ${If} $LANGUAGE == ${LANG_ENGLISH}
    WriteRegStr HKLM "SOFTWARE\UsbNt" "Sprache" "en"
  ${Else}
    WriteRegStr HKLM "SOFTWARE\UsbNt" "Sprache" "de"
  ${EndIf}

  ; 1. Angehakte Funde abschalten (alter Zustand wird von usbinst gesichert)
  StrCpy $R9 0
  ${While} $R9 < $FundAnzahl
    ReadINIStr $R0 "$PLUGINSDIR\funde.ini" "f$R9" "kenn"
    ReadINIStr $R1 "$PLUGINSDIR\funde.ini" "f$R9" "an"
    ${If} $R1 == "1"
      DetailPrint "$(M_ABSCHALTEN) $R0"
      nsExec::ExecToLog '"$INSTDIR\USBINST.EXE" abschalten $R0'
      Pop $R2
    ${EndIf}
    IntOp $R9 $R9 + 1
  ${EndWhile}

  ; 2. Einrichten
  DetailPrint "usbinst ein $Art -seriell $Seriell"
  nsExec::ExecToLog '"$INSTDIR\USBINST.EXE" ein $Art -seriell $Seriell'
  Pop $R0
  ${If} $R0 != "0"
    DetailPrint "$(M_USBINST_FEHLER) ($R0)."
    MessageBox MB_ICONSTOP|MB_OK "$(M_GESCHEITERT)"
    Abort
  ${EndIf}

  ; 2a. Gamepads (wahlweise) -- erst jetzt: XBOXINST prueft die eben
  ;     eingerichtete usbnt.sys.  Scheitert es, bleibt der USB-Treiber
  ;     trotzdem eingerichtet; es gibt nur eine Meldung.
  ${If} ${SectionIsSelected} ${SecXbox}
    ${If} $Art == "usbnt"
      DetailPrint "xboxinst ein"
      nsExec::ExecToLog '"$INSTDIR\XBOXINST.EXE" ein'
      Pop $R0
      ${If} $R0 != "0"
        MessageBox MB_ICONEXCLAMATION|MB_OK "$(M_XBOX_FEHLER)"
      ${EndIf}
    ${Else}
      DetailPrint "$(M_XBOX_EINZELN)"
      MessageBox MB_ICONEXCLAMATION|MB_OK "$(M_XBOX_EINZELN)"
    ${EndIf}
  ${EndIf}

  ; 3. Maustasten 4/5
  nsExec::ExecToLog '"$INSTDIR\USBINST.EXE" taste 4 $Taste4'
  Pop $R0
  nsExec::ExecToLog '"$INSTDIR\USBINST.EXE" taste 5 $Taste5'
  Pop $R0

  ; 4. VirtualBox-xHCI (wie USBSETUP: XhciSchritt=0 setzen oder entfernen)
  ${If} $VBox == "1"
    WriteRegDWORD HKLM "SYSTEM\CurrentControlSet\Services\$Dienst\Parameters" "XhciSchritt" 0
    DetailPrint "$Dienst: XhciSchritt = 0 (VirtualBox USB 3.0)"
  ${Else}
    DeleteRegValue HKLM "SYSTEM\CurrentControlSet\Services\$Dienst\Parameters" "XhciSchritt"
  ${EndIf}

  ; 5. Deinstallation eintragen
  WriteUninstaller "$INSTDIR\Deinstallieren.exe"
  WriteRegStr   HKLM "${UNINST}" "DisplayName"     "${NAME}"
  WriteRegStr   HKLM "${UNINST}" "DisplayVersion"  "${FASSUNG}"
  WriteRegStr   HKLM "${UNINST}" "UninstallString" '"$INSTDIR\Deinstallieren.exe"'
  WriteRegStr   HKLM "${UNINST}" "InstallLocation" "$INSTDIR"
  WriteRegStr   HKLM "${UNINST}" "Art"             "$Art"
  WriteRegDWORD HKLM "${UNINST}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST}" "NoRepair" 1

  CreateDirectory "$SMPROGRAMS\FreeBSD-USB"
  CreateShortCut  "$SMPROGRAMS\FreeBSD-USB\$(L_EINRICHTEN).lnk" "$INSTDIR\USBSETUP.EXE"
  ${If} ${FileExists} "$INSTDIR\DEVMGR.EXE"
    CreateShortCut "$SMPROGRAMS\FreeBSD-USB\$(L_DEVMGR).lnk" "$INSTDIR\DEVMGR.EXE"
  ${EndIf}
  CreateShortCut  "$SMPROGRAMS\FreeBSD-USB\$(L_LIESMICH).lnk" "$INSTDIR\$(F_LIESMICH)"
  CreateShortCut  "$SMPROGRAMS\FreeBSD-USB\$(L_DEINST).lnk" "$INSTDIR\Deinstallieren.exe"

  SetRebootFlag true
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecTreiber}   "$(D_TREIBER)"
  !insertmacro MUI_DESCRIPTION_TEXT ${SecPciScan}   "$(D_PCI)"
  !insertmacro MUI_DESCRIPTION_TEXT ${SecXbox}      "$(D_XBOX)"
  !insertmacro MUI_DESCRIPTION_TEXT ${SecWerkzeuge} "$(D_WERKZEUGE)"
!insertmacro MUI_FUNCTION_DESCRIPTION_END

; --------------------------------------------------------------------
;  Start: nur Windows NT, nur Administratoren
; --------------------------------------------------------------------
Function .onInit
  ; Sprache waehlen (Vorgabe: zuletzt gewaehlte, sonst die des Systems)
  !insertmacro MUI_LANGDLL_DISPLAY
  ; Programme, die der Installer selbst startet (usbinst pruefen/ein),
  ; sprechen dieselbe Sprache -- die Registrierung ist da noch nicht
  ; beschrieben.  sprache.h liest USBNT_SPRACHE zuerst.
  ${If} $LANGUAGE == ${LANG_ENGLISH}
    System::Call 'kernel32::SetEnvironmentVariableA(t "USBNT_SPRACHE", t "en")'
  ${Else}
    System::Call 'kernel32::SetEnvironmentVariableA(t "USBNT_SPRACHE", t "de")'
  ${EndIf}

  ${IfNot} ${IsNT}
    MessageBox MB_ICONSTOP|MB_OK "$(M_NUR_NT)"
    Abort
  ${EndIf}
  UserInfo::GetAccountType
  Pop $0
  ${If} $0 != "Admin"
    MessageBox MB_ICONSTOP|MB_OK "$(M_ADMIN)"
    Abort
  ${EndIf}

  StrCpy $Art "usbnt"
  StrCpy $Dienst "usbnt"
  StrCpy $Seriell "0"
  StrCpy $Taste4 "alt+links"
  StrCpy $Taste5 "alt+rechts"
  ; Erneute Installation: die vorige Controllerart vorwaehlen
  ReadRegStr $0 HKLM "${UNINST}" "Art"
  ${Select} $0
    ${Case} "uhci"
      StrCpy $Art "uhci"
      StrCpy $Dienst "uhcint"
    ${Case} "ohci"
      StrCpy $Art "ohci"
      StrCpy $Dienst "ohcint"
    ${Case} "ehci"
      StrCpy $Art "ehci"
      StrCpy $Dienst "ehcint"
    ${Case} "xhci"
      StrCpy $Art "xhci"
      StrCpy $Dienst "xhcint"
  ${EndSelect}
  StrCpy $VBox "0"
  StrCpy $FundAnzahl 0

  InitPluginsDir
  File "/oname=$PLUGINSDIR\USBINST.EXE" "${PAKET}\USBINST.EXE"
FunctionEnd

; --------------------------------------------------------------------
;  Seite "Einstellungen": Controllerart, Bericht, Maustasten, VirtualBox
; --------------------------------------------------------------------
!macro TASTEN_LISTE hwnd
  ${NSD_CB_AddString} ${hwnd} "$(K_ZURUECK)"
  ${NSD_CB_AddString} ${hwnd} "$(K_VOR)"
  ${NSD_CB_AddString} ${hwnd} "$(K_MITTE)"
  ${NSD_CB_AddString} ${hwnd} "$(K_DOPPEL)"
  ${NSD_CB_AddString} ${hwnd} "$(K_KOPIE)"
  ${NSD_CB_AddString} ${hwnd} "$(K_EINF)"
  ${NSD_CB_AddString} ${hwnd} "$(K_AUS)"
!macroend

Function TasteWert            ; Eingang: Anzeigetext auf dem Stapel, Ausgang: Wert
  Exch $0
  ${Select} $0
    ${Case} "$(K_ZURUECK)"
      StrCpy $0 "alt+links"
    ${Case} "$(K_VOR)"
      StrCpy $0 "alt+rechts"
    ${Case} "$(K_MITTE)"
      StrCpy $0 "mitte"
    ${Case} "$(K_DOPPEL)"
      StrCpy $0 "doppelklick"
    ${Case} "$(K_KOPIE)"
      StrCpy $0 "strg+c"
    ${Case} "$(K_EINF)"
      StrCpy $0 "strg+v"
    ${Default}
      StrCpy $0 "aus"
  ${EndSelect}
  Exch $0
FunctionEnd

Function EinstellungenZeigen
  !insertmacro MUI_HEADER_TEXT "$(E_TITEL)" "$(E_UNTER)"
  nsDialogs::Create 1018
  Pop $0

  ${NSD_CreateGroupBox} 0 0 100% 72u "$(E_TREIBER)"
  Pop $0
  ${NSD_CreateRadioButton} 8u 10u 95% 11u "$(E_ART0)"
  Pop $hArt0
  ${NSD_AddStyle} $hArt0 ${WS_GROUP}
  ${NSD_CreateRadioButton} 8u 22u 95% 11u "$(E_ART1)"
  Pop $hArt1
  ${NSD_CreateRadioButton} 8u 34u 95% 11u "$(E_ART2)"
  Pop $hArt2
  ${NSD_CreateRadioButton} 8u 46u 95% 11u "$(E_ART3)"
  Pop $hArt3
  ${NSD_CreateRadioButton} 8u 58u 95% 11u "$(E_ART4)"
  Pop $hArt4
  ${Select} $Art
    ${Case} "uhci"
      ${NSD_Check} $hArt1
    ${Case} "ohci"
      ${NSD_Check} $hArt2
    ${Case} "ehci"
      ${NSD_Check} $hArt3
    ${Case} "xhci"
      ${NSD_Check} $hArt4
    ${Default}
      ${NSD_Check} $hArt0
  ${EndSelect}

  ${NSD_CreateLabel} 0 80u 40% 10u "$(E_DIAGNOSE)"
  Pop $0
  ${NSD_CreateDropList} 42% 78u 58% 60u ""
  Pop $hSeriell
  ${NSD_CB_AddString} $hSeriell "$(E_SER0)"
  ${NSD_CB_AddString} $hSeriell "$(E_SER1)"
  ${NSD_CB_AddString} $hSeriell "$(E_SER2)"
  SendMessage $hSeriell ${CB_SETCURSEL} $Seriell 0

  ${NSD_CreateLabel} 0 95u 40% 10u "$(E_TASTE4)"
  Pop $0
  ${NSD_CreateDropList} 42% 93u 58% 80u ""
  Pop $hTaste4
  !insertmacro TASTEN_LISTE $hTaste4
  ${NSD_CB_SelectString} $hTaste4 "$(K_ZURUECK)"

  ${NSD_CreateLabel} 0 110u 40% 10u "$(E_TASTE5)"
  Pop $0
  ${NSD_CreateDropList} 42% 108u 58% 80u ""
  Pop $hTaste5
  !insertmacro TASTEN_LISTE $hTaste5
  ${NSD_CB_SelectString} $hTaste5 "$(K_VOR)"

  ${NSD_CreateCheckBox} 0 124u 100% 11u "$(E_VBOX)"
  Pop $hVBox
  ${If} $VBox == "1"
    ${NSD_Check} $hVBox
  ${EndIf}

  nsDialogs::Show
FunctionEnd

Function EinstellungenVerlassen
  ${NSD_GetState} $hArt1 $0
  ${NSD_GetState} $hArt2 $1
  ${NSD_GetState} $hArt3 $2
  ${NSD_GetState} $hArt4 $3
  StrCpy $Art "usbnt"
  StrCpy $Dienst "usbnt"
  ${If} $0 == ${BST_CHECKED}
    StrCpy $Art "uhci"
    StrCpy $Dienst "uhcint"
  ${ElseIf} $1 == ${BST_CHECKED}
    StrCpy $Art "ohci"
    StrCpy $Dienst "ohcint"
  ${ElseIf} $2 == ${BST_CHECKED}
    StrCpy $Art "ehci"
    StrCpy $Dienst "ehcint"
  ${ElseIf} $3 == ${BST_CHECKED}
    StrCpy $Art "xhci"
    StrCpy $Dienst "xhcint"
  ${EndIf}

  SendMessage $hSeriell ${CB_GETCURSEL} 0 0 $Seriell
  ${If} $Seriell < 0
    StrCpy $Seriell 0
  ${EndIf}

  ${NSD_GetText} $hTaste4 $0
  Push $0
  Call TasteWert
  Pop $Taste4
  ${NSD_GetText} $hTaste5 $0
  Push $0
  Call TasteWert
  Pop $Taste5

  ${NSD_GetState} $hVBox $0
  ${If} $0 == ${BST_CHECKED}
    StrCpy $VBox "1"
  ${Else}
    StrCpy $VBox "0"
  ${EndIf}
FunctionEnd

; --------------------------------------------------------------------
;  Seite "Unvertraegliche Treiber": Ausgabe von "usbinst pruefen"
;  Zeilen  FUND|<kennung>|<art>|<text>  -- Arten maus, autostart, usb,
;  ps2.  Vorgewaehlt wie in USBSETUP: alles ausser ps2.
; --------------------------------------------------------------------
Function FundeLesen
  StrCpy $FundAnzahl 0
  Delete "$PLUGINSDIR\funde.ini"
  ; Ausgabe in eine Datei (nsExec::ExecToStack schneidet bei 1 KB ab)
  nsExec::Exec '"$SYSDIR\cmd.exe" /c ""$PLUGINSDIR\USBINST.EXE" pruefen > "$PLUGINSDIR\pruefen.txt""'
  Pop $0
  FileOpen $4 "$PLUGINSDIR\pruefen.txt" r
  ${If} $4 == ""
    Return
  ${EndIf}
  ${Do}
    FileRead $4 $1
    ${If} ${Errors}
      ${ExitDo}
    ${EndIf}
    ${TrimNewLines} "$1" $1
    StrCpy $2 $1 5
    ${If} $2 == "FUND|"
    ${AndIf} $FundAnzahl < 12
      ${WordFind} "$1" "|" "+2" $5
      ${WordFind} "$1" "|" "+3" $6
      ${WordFind} "$1" "|" "+4" $7
      WriteINIStr "$PLUGINSDIR\funde.ini" "f$FundAnzahl" "kenn" "$5"
      WriteINIStr "$PLUGINSDIR\funde.ini" "f$FundAnzahl" "art"  "$6"
      WriteINIStr "$PLUGINSDIR\funde.ini" "f$FundAnzahl" "text" "$7"
      ${If} $6 == "ps2"
        WriteINIStr "$PLUGINSDIR\funde.ini" "f$FundAnzahl" "an" "0"
      ${Else}
        WriteINIStr "$PLUGINSDIR\funde.ini" "f$FundAnzahl" "an" "1"
      ${EndIf}
      IntOp $FundAnzahl $FundAnzahl + 1
    ${EndIf}
  ${Loop}
  FileClose $4
FunctionEnd

Function FundeZeigen
  Call FundeLesen
  ${If} $FundAnzahl == 0
    Abort                              ; nichts gefunden: Seite ueberspringen
  ${EndIf}

  !insertmacro MUI_HEADER_TEXT "$(F_TITEL)" "$(F_UNTER)"
  nsDialogs::Create 1018
  Pop $0

  ${NSD_CreateLabel} 0 0 100% 28u "$(F_TEXT)"
  Pop $0

  StrCpy $R9 0
  StrCpy $R8 30                        ; y in Dialogeinheiten
  ${While} $R9 < $FundAnzahl
    ReadINIStr $1 "$PLUGINSDIR\funde.ini" "f$R9" "art"
    ReadINIStr $2 "$PLUGINSDIR\funde.ini" "f$R9" "text"
    ReadINIStr $3 "$PLUGINSDIR\funde.ini" "f$R9" "an"
    ${Select} $1
      ${Case} "maus"
        StrCpy $1 "$(F_MAUS)"
      ${Case} "autostart"
        StrCpy $1 "$(F_AUTOSTART)"
      ${Case} "usb"
        StrCpy $1 "$(F_USB)"
      ${Case} "ps2"
        StrCpy $1 "PS/2"
    ${EndSelect}
    ${NSD_CreateCheckBox} 0 $R8u 100% 11u "$1: $2"
    Pop $0
    WriteINIStr "$PLUGINSDIR\funde.ini" "f$R9" "hwnd" "$0"
    ${If} $3 == "1"
      ${NSD_Check} $0
    ${EndIf}
    IntOp $R8 $R8 + 12
    IntOp $R9 $R9 + 1
  ${EndWhile}

  nsDialogs::Show
FunctionEnd

Function FundeVerlassen
  StrCpy $R9 0
  ${While} $R9 < $FundAnzahl
    ReadINIStr $0 "$PLUGINSDIR\funde.ini" "f$R9" "hwnd"
    ${NSD_GetState} $0 $1
    ${If} $1 == ${BST_CHECKED}
      WriteINIStr "$PLUGINSDIR\funde.ini" "f$R9" "an" "1"
    ${Else}
      WriteINIStr "$PLUGINSDIR\funde.ini" "f$R9" "an" "0"
    ${EndIf}
    IntOp $R9 $R9 + 1
  ${EndWhile}
FunctionEnd

; --------------------------------------------------------------------
;  Deinstallation: usbinst aus nimmt alles zurueck (Dienst, Klassenwerte,
;  Werkzeuge, Tasten, und mit "wieder" auch das Abgeschaltete).
; --------------------------------------------------------------------
Function un.onInit
  !insertmacro MUI_UNGETLANGUAGE
  UserInfo::GetAccountType
  Pop $0
  ${If} $0 != "Admin"
    MessageBox MB_ICONSTOP|MB_OK "$(M_ADMIN)"
    Abort
  ${EndIf}
FunctionEnd

Section "Uninstall"
  ; Gamepads zuerst: XBOXINST aus stellt den alten Joystick-Treiber und
  ; den Gameport-Dienst wieder her.  Nur wenn der Dienst da ist -- ein
  ; getrennt eingerichtetes Gamepad-Paket ohne XBOXINST hier bleibt.
  ${If} ${FileExists} "$INSTDIR\XBOXINST.EXE"
    ClearErrors
    ReadRegDWORD $0 HKLM "SYSTEM\CurrentControlSet\Services\usbxbox" "Start"
    ${IfNot} ${Errors}
      nsExec::ExecToLog '"$INSTDIR\XBOXINST.EXE" aus'
      Pop $0
    ${EndIf}
  ${EndIf}

  ${If} ${FileExists} "$INSTDIR\USBINST.EXE"
    nsExec::ExecToLog '"$INSTDIR\USBINST.EXE" aus'
    Pop $0
    ${If} $0 != "0"
      MessageBox MB_ICONEXCLAMATION|MB_OK "$(M_AUS_FEHLER)"
    ${EndIf}
  ${EndIf}

  Delete "$INSTDIR\*.SYS"
  Delete "$INSTDIR\*.EXE"
  Delete "$INSTDIR\*.DLL"
  Delete "$INSTDIR\*.CPL"
  Delete "$INSTDIR\USBNT.INF"
  Delete "$INSTDIR\LIESMICH.TXT"
  Delete "$INSTDIR\README.TXT"
  Delete "$INSTDIR\PCI.IDS"
  Delete "$INSTDIR\CACERT.PEM"
  Delete "$INSTDIR\PCISCAN.SYS"
  RMDir  "$INSTDIR"
  Delete "$SMPROGRAMS\FreeBSD-USB\*.lnk"
  RMDir  "$SMPROGRAMS\FreeBSD-USB"
  DeleteRegKey HKLM "${UNINST}"
  DeleteRegValue HKLM "SOFTWARE\UsbNt" "Sprache"
  DeleteRegValue HKLM "SOFTWARE\UsbNt" "Installer Language"
  DeleteRegKey /ifempty HKLM "SOFTWARE\UsbNt"
  SetRebootFlag true
SectionEnd
