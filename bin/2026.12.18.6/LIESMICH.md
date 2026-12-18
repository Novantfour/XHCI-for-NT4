# Fassung 2026.12.18.6

- `usbnt-setup-2026.12.18.6.exe` – NSIS-Installer, jetzt mit dem
  wahlweisen Bestandteil „Gamepads (Xbox-Controller)“ (Vorgabe aus).
  Die fünf USB-Treiber sind unverändert die aus `bin/2026.12.04.76`.
- `usbxbox.sys` – Gamepad-Treiber (Xbox-One-Vibration hält an, sauberes
  Abziehen, HID-Gamepads mit mehreren Berichten).
- `xboxinst.exe` – Einrichtung der Gamepads, jetzt Deutsch/Englisch.

Geprüft in QEMU (NT 4.0 SP6, xHCI, emulierter Xbox-One-S-Controller):
Installer mit angehakten Gamepads → Neustart → joytest zeigt Achsen und
Knöpfe → Deinstallation stellt den Joystick-Eintrag zurück, Dienst
usbxbox zum Löschen vorgemerkt.
