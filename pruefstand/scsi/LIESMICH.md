# Pruefprogramme: CD-Laufwerk von Programmen aus (SCSI-Pass-through)

Kleine Win32-Konsolenprogramme fuer NT 4.0, gebaut mit mingw-w64 MIT CRT
(msvcrt.dll von NT 4.0 reicht) -- reine Pruefwerkzeuge, kein Teil des
Pakets (Regel 6 gilt fuer die ausgelieferten Werkzeuge in quelle/werkzeug).

    i686-w64-mingw32-gcc -Os -s -static-libgcc -o sptitest.exe sptitest.c \
        -Wl,--subsystem,console:4.0 -Wl,--major-os-version,4

| Programm | Prueft |
|---|---|
| `sptitest F [boese]` | Oeffnen mit Schreibrecht, `IOCTL_SCSI_GET_ADDRESS`, `IOCTL_CDROM_READ_Q_CHANNEL`, `IOCTL_CDROM_RAW_READ` (3 Modi), Pass-through gepuffert und `_DIRECT` (INQUIRY, READ SUB-CHANNEL, READ CD mit Q, roh + P-W, Sense bei LBA hinter dem Ende), WRITE(10), ERASE(10) ohne Daten und WRITE(16) mit DataIn = 1 muessen abgewiesen werden (Fehler 5), TEST UNIT READY muss gehen. `boese`: `_DIRECT` mit ungueltigem Zeiger (muss Fehler 1784 liefern, kein Bugcheck). |
| `scsiports` | `\\.\Scsi0:`..`15:` mit `IOCTL_SCSI_GET_INQUIRY_DATA` und `GET_CAPABILITIES`; an einem ZERODISC-Laufwerk zusaetzlich INQUIRY, READ SUB-CHANNEL, READ CD roh + P-W ueber den Port und ein nicht vorhandenes Ziel; dazu `GET_ADDRESS` aller CD-Laufwerke |
| `fensterinhalt <titel>` | Kindfenster eines Fensters mit Text, Lage, Haekchen (Installer fernbedienen ohne Bildschirmfoto) |

Ergebnis 2026.12.18.1 an der echten Maschine (ZeroDisc als USB-CD, F:):
siehe AENDERUNGEN.md.
