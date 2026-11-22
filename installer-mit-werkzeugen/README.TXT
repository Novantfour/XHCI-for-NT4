FreeBSD USB for Windows NT 4.0 -- installer
===========================================

(German: LIESMICH.TXT)

Language
--------
The NSIS installer asks for the language (Deutsch / English) at the start.
The choice applies to all programs of the driver: it is stored in
HKLM\SOFTWARE\UsbNt, value "Sprache" ("de" or "en").  Without that value
the programs follow the regional settings of the user (German -> German,
everything else -> English).  To switch later, change the value and
restart the program.  Driver messages on the serial port are German.

Installing: run USBSETUP.EXE (as administrator).
  1. Choose the driver (USBNT = all controllers, recommended).
  2. "Install".  First a check window lists everything that does not get
     along with the driver -- checked entries are disabled, their old state
     is saved:
       Mouse driver  third-party mouse/keyboard filters (Logitech
                     MouseWare, IntelliPoint ...).  Logitech held clicks of
                     the USB mouse for ~3 s.  Preselected.
       Startup       their programs (em_exec.exe, point32.exe ...).
                     Preselected.
       USB driver    another USB stack.  Preselected.
       PS/2          i8042prt.  NOT preselected.  Without a PS/2 keyboard
                     it writes harmless events 15/17/19/20/26; only
                     disable it if neither a PS/2 keyboard nor a PS/2 mouse
                     is needed.
  3. Restart.
"Try out" loads the driver only until the next restart.
"Remove" takes everything back -- including what the check window disabled.
Diagnostic output: default "Off" (COM1/COM2 for troubleshooting only).

What gets installed
-------------------
  USBNT.SYS (or UHCINT/OHCINT/EHCINT/XHCINT)   the driver
  Keyboard, mouse (buttons 1-8, wheel), storage, printers (also IPP over
  USB), media and special keys.
  Gamepads and Xbox controllers: separate package (installer-xbox, XBOXINST).
  USB audio (sound cards, headsets): separate package (installer-audio,
  AUDIOINST).
  Control Panel:
    Mouse          -> "USB mouse buttons" tab   (USBMAUSX.DLL)
    Keyboard       -> "Special keys" tab        (USBTASTX.DLL)
    USB Mouse      -> like the tab, as its own icon (USBMAUS.CPL)
    Device Manager -> PCI and USB devices (DEVMGR.CPL; also DEVMGR.EXE)
                 USB like lsusb: devices under their hub, vendor, product,
                 ID, speed, interfaces with driver; "Diagnostics" writes an
                 lsusb list.  "PCI.IDS..." shows the state of the device
                 names and updates them: from the Internet (default
                 https://pci-ids.ucw.cz/v2.2/pci.ids; changeable under
                 HKLM\SOFTWARE\Geraetemanager, value PciIdsUrl) or from a
                 file downloaded elsewhere.  The old one stays as
                 PCI.IDS.ALT.
    PCIHOLE.EXE + CACERT.PEM -> HTTPS for "PCI.IDS...": TLS 1.2 (wolfSSL),
                 checks the certificate chain AND the host name; without
                 CACERT.PEM it does not download.  Without PCIHOLE, the
                 Device Manager tries the same address with http://.
  PCI.IDS is included; USBINST copies it to system32 if there is none yet.
  USBTASTEN.EXE (in Startup): icon in the notification area.
    - shows the USB drives: plain USB symbol = no drive, green check = one
      drive, eject symbol = being removed / can be unplugged, number = several
    - "Safely remove USB drive": writes everything, waits (with a progress
      window) until no program uses the drive any more, dismounts the file
      system, waits for the last reads and writes, and then says
      "can now be unplugged".  The window closes when the stick is pulled.
    - carries out special-key assignments (volume, programs).

On the command line (USBINST.EXE)
---------------------------------
  The command words are German and the same in both languages:
  usbinst                     state
  usbinst pruefen             list conflicting mouse/USB drivers, PS/2 (check)
  usbinst abschalten <found>  e.g. dienst:LMouFilt  run:hklm:MouseWare (disable)
  usbinst wieder              restore what was disabled
  usbinst probe|ein [type] [-seriell 0|1|2]   try out | install
  usbinst aus                 remove
  usbinst taste 4 strg+c      mouse button 4 = Ctrl+C
  usbgeraet auswerfen E:      (rundll32 usbgeraet.dll) safely remove E:

If something goes wrong at boot: press the SPACEBAR during startup and
choose "Last Known Good Configuration".

Tested on NT 4.0 SP6a (QEMU).

Virus scanners
--------------
Some scanners flag drivers like this one heuristically ("Heur", "Gen:",
"susgen", "Malicious (moderate confidence)"): a kernel driver without a
Microsoft signature that injects keyboard and mouse input (special and
mouse keys) and an installer that can disable third-party mouse drivers
(USBINST pruefen/abschalten) -- all features malware has as well.  None of
it accesses the network (except PCIHOLE when you ask it to update
PCI.IDS).  The complete source code and build scripts are in the full
package; build it yourself and compare the checksums if you like.

USBNT.INF -- installing via INF
  Right-click USBNT.INF -> Install, then restart.
  USBINST.EXE remains the better way: it checks, saves and looks for free
  entries; the INF writes fixed values.  What it does NOT do is described
  in its header.
