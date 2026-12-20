# Fassung 2026.12.18.4

USB-CD/DVD-Laufwerke verhalten sich unter NT 4.0 jetzt wie ein normales
SCSI-CD-Laufwerk: SCSI-Pass-through (gepuffert und DIRECT, mit Sense),
Rohlesen und Q-Kanal am Laufwerk, dazu ein Port-Geraet `\\.\ScsiN:`, ein
Eintrag unter `HKLM\HARDWARE\DEVICEMAP\Scsi`, die `IOCTL_STORAGE_*`-Codes
und `GET_CAPABILITIES`.  Behoben: Bugcheck bei Pass-through mit ungueltigem
Datenzeiger (betraf die Zwischenstaende 2026.12.18.1 bis .3).
Alle fuenf Treiber, NSIS-Installer.  Siehe AENDERUNGEN.md.

Die geprueften Bytes von usbnt.sys trugen noch die Dateifassung
"2026.12.18.1" (Bauvorgabe); diese Dateien sind mit FASSUNG=2026.12.18.4
neu gebaut.  Der Code ist gleich, verschoben sind nur einige
Zeichenkettenadressen.

    ebefacfc4a48570d2b21f80ebca043d0  usbnt.sys
    e96e8d36aa632e6c80e963e6d378f28b  uhcint.sys
    990067e4d690eba7d98570a35ca9352b  ohcint.sys
    b4164a60be62fa59e2d74887fba32c2d  ehcint.sys
    989155646df7521e69ea7788f13d819d  xhcint.sys
    59515f617359f611694a4294ec7bfb2e  pciscan.sys   (unveraendert seit .76)
