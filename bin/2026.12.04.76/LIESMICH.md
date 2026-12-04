# Fassung 2026.12.04.76

USB-Laufwerke beim Systemstart: kein doppelter Laufwerksbuchstabe mehr, und
ein beim Booten angesteckter Stick oder ein USB-CD-Laufwerk nimmt dem
eingebauten CD-Laufwerk nicht mehr D: weg. usbnt wartet mit seinen
Buchstaben, bis NT (IoAssignDriveLetters) die eigenen vergeben hat.
Behoben dabei: Zugriff auf HalDispatchTable (Stop 0x1E beim Einhaengen) und
falsche CdRom-Nummer (beim Abziehen haette usbnt den Buchstaben des
eingebauten CD-Laufwerks geloescht). Alle fuenf Treiber, NSIS-Installer.
Siehe AENDERUNGEN.md.
