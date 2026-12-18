/* umassdiag.exe <laufwerk> [null]
 * Liest die Diagnose-Zaehlung von usbnt.sys (ntumass.c, ab 2026.12.18.3):
 * welche Steuercodes am CD-Laufwerk und am SCSI-Port angekommen sind (mit
 * Anzahl und letztem Status), welche SCSI-Befehle durchgereicht wurden und
 * wie oft das Laufwerk bzw. der Port geoeffnet wurde.  "null" stellt die
 * Zaehler vorher auf 0. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define NTUM_DIAG_HOLEN  0x00222340   /* CTL_CODE(0x22, 0x8D0, METHOD_BUFFERED, FILE_ANY_ACCESS) */
#define NTUM_DIAG_NULL   0x00222344

typedef struct { ULONG Code, Wo, Anzahl; LONG Letzter; } EINTRAG;
typedef struct {
    ULONG Fassung, Codes, Verloren, Oeffnen[2];
    EINTRAG E[64];
    ULONG Cdb[256];
} DIAG;

static const char *name(ULONG c)
{
    switch (c) {
    case 0x00024000: return "IOCTL_CDROM_READ_TOC";
    case 0x00024038: return "IOCTL_CDROM_GET_LAST_SESSION";
    case 0x0002404C: return "IOCTL_CDROM_GET_DRIVE_GEOMETRY";
    case 0x00024800: return "IOCTL_CDROM_CHECK_VERIFY";
    case 0x00024804: return "IOCTL_CDROM_MEDIA_REMOVAL";
    case 0x00024808: return "IOCTL_CDROM_EJECT_MEDIA";
    case 0x0002402C: return "IOCTL_CDROM_READ_Q_CHANNEL";
    case 0x0002403E: return "IOCTL_CDROM_RAW_READ";
    case 0x00024034: return "IOCTL_CDROM_GET_CONTROL";
    case 0x00024010: return "IOCTL_CDROM_PLAY_AUDIO_MSF";
    case 0x00024014: return "IOCTL_CDROM_SEEK_AUDIO_MSF";
    case 0x00024028: return "IOCTL_CDROM_GET_VOLUME";
    case 0x00024044: return "IOCTL_CDROM_SET_VOLUME";
    case 0x0004D004: return "IOCTL_SCSI_PASS_THROUGH";
    case 0x0004D014: return "IOCTL_SCSI_PASS_THROUGH_DIRECT";
    case 0x00041018: return "IOCTL_SCSI_GET_ADDRESS";
    case 0x0004100C: return "IOCTL_SCSI_GET_INQUIRY_DATA";
    case 0x00041010: return "IOCTL_SCSI_GET_CAPABILITIES";
    case 0x0004101C: return "IOCTL_SCSI_RESCAN_BUS";
    case 0x0004D008: return "IOCTL_SCSI_MINIPORT";
    case 0x00070000: return "IOCTL_DISK_GET_DRIVE_GEOMETRY";
    case 0x00074004: return "IOCTL_DISK_GET_PARTITION_INFO";
    case 0x00070024: return "IOCTL_DISK_IS_WRITABLE";
    case 0x00074800: return "IOCTL_DISK_CHECK_VERIFY";
    case 0x002D4808: return "IOCTL_STORAGE_EJECT_MEDIA";
    case 0x002D4800: return "IOCTL_STORAGE_CHECK_VERIFY";
    case 0x002D1400: return "IOCTL_STORAGE_QUERY_PROPERTY";
    case 0x002D1080: return "IOCTL_STORAGE_GET_DEVICE_NUMBER";
    case 0x00090018: return "FSCTL_LOCK_VOLUME";
    }
    return "?";
}

int main(int argc, char **argv)
{
    char pfad[16];
    HANDLE h;
    DIAG d;
    DWORD n;
    ULONG i;
    static const char *wo[] = { "Laufwerk", "Port", "Platte" };
    if (argc < 2) { printf("umassdiag <laufwerksbuchstabe> [null]\n"); return 2; }
    sprintf(pfad, "\\\\.\\%c:", argv[1][0]);
    h = CreateFileA(pfad, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) { printf("%s oeffnen: Fehler %lu\n", pfad, GetLastError()); return 1; }
    if (argc > 2 && !strcmp(argv[2], "null")) {
        if (!DeviceIoControl(h, NTUM_DIAG_NULL, NULL, 0, NULL, 0, &n, NULL)) {
            printf("Nullstellen: Fehler %lu (Treiber ohne Diagnose?)\n", GetLastError()); return 1;
        }
        printf("Zaehler auf 0 gestellt.\n");
        return 0;
    }
    memset(&d, 0, sizeof d);
    if (!DeviceIoControl(h, NTUM_DIAG_HOLEN, NULL, 0, &d, sizeof d, &n, NULL)) {
        printf("Abfrage: Fehler %lu (Treiber ohne Diagnose?)\n", GetLastError()); return 1;
    }
    /* Die Abfrage selbst wird nicht gezaehlt; unser eigenes Oeffnen von \\.\X:
       geht ueber CDFS und erreicht das Geraet nicht. */
    printf("Geoeffnet: Laufwerk %lu, Port %lu\n", d.Oeffnen[0], d.Oeffnen[1]);
    printf("Steuercodes (%lu, ohne Platz: %lu):\n", d.Codes, d.Verloren);
    for (i = 0; i < d.Codes && i < 64; i++)
        printf("  %-8s %08lX %-32s %6lu x  letzter Status %08lX\n", wo[d.E[i].Wo < 3 ? d.E[i].Wo : 2],
               d.E[i].Code, name(d.E[i].Code), d.E[i].Anzahl, (ULONG)d.E[i].Letzter);
    printf("Durchgereichte SCSI-Befehle:\n");
    for (i = 0; i < 256; i++)
        if (d.Cdb[i]) printf("  %02lX  %lu x\n", i, d.Cdb[i]);
    CloseHandle(h);
    return 0;
}
