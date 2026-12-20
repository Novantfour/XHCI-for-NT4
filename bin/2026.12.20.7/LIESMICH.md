# Fassung 2026.12.20.7

Zusammenführung: SCSI-Pass-through für USB-CD-Laufwerke (PR #1,
Fassungen 2026.12.18.1–.5) und Gamepads im NSIS-Installer (2026.12.18.6).

- `usbnt.sys`, `uhcint.sys`, `ohcint.sys`, `ehcint.sys`, `xhcint.sys` –
  mit Pass-through (`IOCTL_SCSI_PASS_THROUGH[_DIRECT]`, `\\.\ScsiN:`,
  Rohlesen, Q-Kanal; schreibende Befehle werden abgewiesen)
- `usbxbox.sys` – Gamepad-Treiber, gleicher Quelltext wie 2026.12.18.6
- `pciscan.sys` – unverändert
- `usbnt-setup-2026.12.20.7.exe` – NSIS-Installer mit allem, Gamepads
  wahlweise

Geprüft in QEMU (NT 4.0 SP6, xHCI): emulierter Xbox-One-Controller und
USB-CD gleichzeitig; joytest liest Knopf A und rechten Stick, sptitest:
INQUIRY über `\\.\Scsi1:` geht, WRITE(10)/ERASE(10)/WRITE(16) werden mit
Fehler 5 abgewiesen.  Die übrigen Pass-through-Befehle scheitern in QEMU
an dessen usb-storage-Nachbildung (bekannt, siehe 2026.12.18.5), nicht am
Treiber.  An echter Hardware noch nicht erprobt.
