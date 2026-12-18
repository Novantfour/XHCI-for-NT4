/* sptitest.exe <laufwerk|ScsiN:> [boese]   z. B. sptitest F, sptitest Scsi3:
 * Prueft die Wege zum CD-Laufwerk unter NT 4.0: Oeffnen mit Schreibrecht,
 * SCSI-Pass-through (gepuffert und DIRECT, mit Sense), Adresse, Q-Kanal,
 * Rohlesen.  Nur lesende Befehle; ein Schreibbefehl wird absichtlich
 * geschickt und muss abgewiesen werden.  "boese": zusaetzlich DIRECT mit
 * ungueltigem Zeiger (muss Fehler 1784 liefern, kein Absturz). */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define IOCTL_SCSI_PASS_THROUGH        0x0004D004
#define IOCTL_SCSI_PASS_THROUGH_DIRECT 0x0004D014
#define IOCTL_SCSI_GET_ADDRESS         0x00041018
#define IOCTL_CDROM_READ_Q_CHANNEL     0x0002402C
#define IOCTL_CDROM_RAW_READ           0x0002403E
#define IOCTL_CDROM_READ_TOC           0x00024000

typedef struct {
    USHORT Length; UCHAR ScsiStatus, PathId, TargetId, Lun, CdbLength, SenseInfoLength, DataIn;
    ULONG DataTransferLength, TimeOutValue; ULONG_PTR DataBuffer; ULONG SenseInfoOffset;
    UCHAR Cdb[16];
} SPT;
typedef struct { SPT spt; ULONG fill; UCHAR sense[32]; UCHAR daten[2448 + 64]; } SPTB;

static HANDLE h;

static void zeige(const UCHAR *d, ULONG n)
{
    ULONG i;
    printf("    ");
    for (i = 0; i < n && i < 24; i++) printf("%02X ", d[i]);
    printf("\n");
}

static void ergebnis(const char *was, BOOL ok, DWORD n)
{
    if (ok) printf("%-38s OK, %lu Byte\n", was, n);
    else    printf("%-38s FEHLER %lu\n", was, GetLastError());
}

static void spt(const char *was, const UCHAR *cdb, int len, ULONG tl, int direkt, int rein, void *zeiger)
{
    SPTB b; DWORD n = 0; BOOL ok;
    memset(&b, 0, sizeof b);
    b.spt.Length = sizeof(SPT); b.spt.CdbLength = (UCHAR)len; b.spt.SenseInfoLength = 32;
    b.spt.DataIn = (UCHAR)rein; b.spt.DataTransferLength = tl; b.spt.TimeOutValue = 10;
    b.spt.SenseInfoOffset = (ULONG)((char *)b.sense - (char *)&b);
    b.spt.DataBuffer = direkt ? (ULONG_PTR)(zeiger ? zeiger : b.daten)
                              : (ULONG_PTR)((char *)b.daten - (char *)&b);
    memcpy(b.spt.Cdb, cdb, len);
    ok = DeviceIoControl(h, direkt ? IOCTL_SCSI_PASS_THROUGH_DIRECT : IOCTL_SCSI_PASS_THROUGH,
                         &b, sizeof b, &b, sizeof b, &n, NULL);
    ergebnis(was, ok, n);
    if (ok) {
        printf("    ScsiStatus=%u Daten=%lu Sense=%u", b.spt.ScsiStatus, b.spt.DataTransferLength,
               b.spt.SenseInfoLength);
        if (b.spt.ScsiStatus) printf(" -> %02X/%02X/%02X", b.sense[2] & 15, b.sense[12], b.sense[13]);
        printf("\n");
        if (b.spt.DataTransferLength) zeige(b.daten, b.spt.DataTransferLength);
    }
}

int main(int argc, char **argv)
{
    char pfad[24];
    UCHAR puf[2352 * 2 + 64], ein[32];
    DWORD n;
    BOOL ok;
    if (argc < 2) { printf("sptitest <laufwerksbuchstabe> [boese]\n"); return 2; }
    if (strlen(argv[1]) > 2) sprintf(pfad, "\\\\.\\%.10s", argv[1]);   /* z. B. Scsi3: */
    else sprintf(pfad, "\\\\.\\%c:", argv[1][0]);
    h = CreateFileA(pfad, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        printf("%s mit Lesen+Schreiben: FEHLER %lu, versuche nur Lesen\n", pfad, GetLastError());
        h = CreateFileA(pfad, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    } else printf("%s mit Lesen+Schreiben geoeffnet\n", pfad);
    if (h == INVALID_HANDLE_VALUE) { printf("%s oeffnen: FEHLER %lu\n", pfad, GetLastError()); return 1; }

    ok = DeviceIoControl(h, IOCTL_CDROM_READ_TOC, NULL, 0, puf, 804, &n, NULL);
    ergebnis("IOCTL_CDROM_READ_TOC (Vergleich)", ok, n);
    ok = DeviceIoControl(h, IOCTL_SCSI_GET_ADDRESS, NULL, 0, puf, 32, &n, NULL);
    ergebnis("IOCTL_SCSI_GET_ADDRESS", ok, n);
    if (ok) zeige(puf, n);
    memset(ein, 0, sizeof ein); ein[0] = 1;
    ok = DeviceIoControl(h, IOCTL_CDROM_READ_Q_CHANNEL, ein, 2, puf, 16, &n, NULL);
    ergebnis("IOCTL_CDROM_READ_Q_CHANNEL (Position)", ok, n);
    if (ok) zeige(puf, n);
    {
        int m;
        for (m = 0; m < 3; m++) {   /* 0 YellowMode2, 1 XAForm2, 2 CDDA */
            char t[64];
            memset(ein, 0, sizeof ein);
            *(LONGLONG *)ein = 16 * 2048; *(ULONG *)(ein + 8) = 2; *(ULONG *)(ein + 12) = m;
            ok = DeviceIoControl(h, IOCTL_CDROM_RAW_READ, ein, 16, puf, 2352 * 2, &n, NULL);
            sprintf(t, "IOCTL_CDROM_RAW_READ 16+2 Modus %d", m);
            ergebnis(t, ok, n);
            if (ok) zeige(puf, n);
        }
    }
    {
        UCHAR inq[6] = { 0x12, 0, 0, 0, 36, 0 };
        UCHAR sub[10] = { 0x42, 0x02, 0x40, 0x01, 0, 0, 0, 0, 16, 0 };
        UCHAR rcd[12] = { 0xBE, 0, 0, 0, 0, 16, 0, 0, 1, 0x10, 0x02, 0 };   /* Daten + Q formatiert */
        UCHAR rpw[12] = { 0xBE, 0, 0, 0, 0, 16, 0, 0, 1, 0xF8, 0x01, 0 };   /* roh + P-W */
        UCHAR bad[10] = { 0x28, 0, 0x7F, 0xFF, 0xFF, 0xF0, 0, 0, 1, 0 };   /* LBA hinter dem Ende */
        UCHAR wr[10]  = { 0x2A, 0, 0, 0, 0, 16, 0, 0, 1, 0 };
        spt("SPTI INQUIRY", inq, 6, 36, 0, 1, 0);
        spt("SPTI READ SUB-CHANNEL (42)", sub, 10, 16, 0, 1, 0);
        spt("SPTI READ CD + Q (BE)", rcd, 12, 2048 + 16, 0, 1, 0);
        spt("SPTI DIRECT READ CD roh + P-W (BE)", rpw, 12, 2448, 1, 1, 0);
        spt("SPTI READ(10) hinter dem Ende (Sense)", bad, 10, 2048, 0, 1, 0);
        spt("SPTI WRITE(10) (muss abgewiesen werden)", wr, 10, 2048, 0, 0, 0);
        {
            /*  Seit 2026.12.18.5: auch ohne Datenphase und mit falscher
             *  Richtungsangabe abgewiesen (Fehler 5).  */
            UCHAR er[10]  = { 0x2C, 0, 0, 0, 0, 0, 0, 0, 0, 0 };              /* ERASE(10) */
            UCHAR w16[16] = { 0x8A, 0, 0, 0, 0, 0, 0, 0, 0, 16, 0, 0, 0, 1, 0, 0 };
            UCHAR tur[6]  = { 0x00, 0, 0, 0, 0, 0 };                          /* TEST UNIT READY */
            spt("SPTI ERASE(10) ohne Daten (abweisen)", er, 10, 0, 0, 1, 0);
            spt("SPTI WRITE(16) als 'rein' (abweisen)", w16, 16, 2048, 0, 1, 0);
            spt("SPTI TEST UNIT READY (muss gehen)", tur, 6, 0, 0, 1, 0);
        }
        if (argc > 2 && !strcmp(argv[2], "boese"))
            spt("SPTI DIRECT ungueltiger Zeiger", inq, 6, 36, 1, 1, (void *)0x00000010);
    }
    CloseHandle(h);
    return 0;
}
