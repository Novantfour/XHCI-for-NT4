/* scsiports.exe -- listet \\.\Scsi0: .. \\.\Scsi15: mit den Geraeten
 * (IOCTL_SCSI_GET_INQUIRY_DATA) und GET_ADDRESS von C:..Z: (CD-Laufwerke). */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define IOCTL_SCSI_GET_INQUIRY_DATA 0x0004100C
#define IOCTL_SCSI_GET_ADDRESS      0x00041018
#define IOCTL_SCSI_PASS_THROUGH     0x0004D004
#define IOCTL_SCSI_GET_CAPABILITIES 0x00041010

typedef struct {
    USHORT Length; UCHAR ScsiStatus, PathId, TargetId, Lun, CdbLength, SenseInfoLength, DataIn;
    ULONG DataTransferLength, TimeOutValue; ULONG_PTR DataBufferOffset; ULONG SenseInfoOffset;
    UCHAR Cdb[16];
} SPT;
typedef struct { SPT spt; ULONG fill; UCHAR sense[32]; UCHAR daten[2448]; } SPTB;

static void port_befehl(HANDLE h, UCHAR pfad, UCHAR ziel, UCHAR lun, const char *was,
                        const UCHAR *cdb, int len, ULONG tl)
{
    SPTB b; DWORD n = 0; ULONG i;
    memset(&b, 0, sizeof b);
    b.spt.Length = sizeof(SPT); b.spt.PathId = pfad; b.spt.TargetId = ziel; b.spt.Lun = lun;
    b.spt.CdbLength = (UCHAR)len; b.spt.SenseInfoLength = 32; b.spt.DataIn = 1;
    b.spt.DataTransferLength = tl; b.spt.TimeOutValue = 10;
    b.spt.SenseInfoOffset = (ULONG)((char *)b.sense - (char *)&b);
    b.spt.DataBufferOffset = (ULONG)((char *)b.daten - (char *)&b);
    memcpy(b.spt.Cdb, cdb, len);
    if (!DeviceIoControl(h, IOCTL_SCSI_PASS_THROUGH, &b, sizeof b, &b, sizeof b, &n, NULL)) {
        printf("      %-24s Fehler %lu\n", was, GetLastError());
        return;
    }
    printf("      %-24s Status %u, %lu Byte:", was, b.spt.ScsiStatus, b.spt.DataTransferLength);
    for (i = 0; i < b.spt.DataTransferLength && i < 16; i++) printf(" %02X", b.daten[i]);
    printf("\n");
}

int main(void)
{
    static UCHAR puf[8192];
    char pfad[32];
    int n, b;
    DWORD r;
    for (n = 0; n < 16; n++) {
        HANDLE h;
        sprintf(pfad, "\\\\.\\Scsi%d:", n);
        h = CreateFileA(pfad, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            if (GetLastError() != 2) printf("%s oeffnen: Fehler %lu\n", pfad, GetLastError());
            continue;
        }
        if (DeviceIoControl(h, IOCTL_SCSI_GET_INQUIRY_DATA, NULL, 0, puf, sizeof puf, &r, NULL)) {
            UCHAR busse = puf[0];
            printf("%s: %u Bus(se)\n", pfad, busse);
            {
                ULONG cap[6]; DWORD m;
                if (DeviceIoControl(h, IOCTL_SCSI_GET_CAPABILITIES, NULL, 0, cap, sizeof cap, &m, NULL))
                    printf("   Faehigkeiten: max %lu Byte, %lu Seiten\n", cap[1], cap[2]);
            }
            for (b = 0; b < busse; b++) {
                ULONG off = *(ULONG *)(puf + 4 + b * 8 + 4);
                while (off && off < r) {
                    UCHAR *e = puf + off;   /* SCSI_INQUIRY_DATA: Path,Target,Lun,Claimed, ULONG Len, ULONG Next, Daten */
                    UCHAR *q = e + 12;
                    printf("   Pfad %u Ziel %u LUN %u belegt=%u Typ %u  %.8s %.16s\n", e[0], e[1], e[2], e[3],
                           q[0] & 31, q + 8, q + 16);
                    if ((q[0] & 31) == 5 && !strncmp((const char *)q + 8, "ZERODISC", 8)) {
                        UCHAR inq[6] = { 0x12, 0, 0, 0, 36, 0 };
                        UCHAR sub[10] = { 0x42, 0x02, 0x40, 0x01, 0, 0, 0, 0, 16, 0 };
                        UCHAR rpw[12] = { 0xBE, 0, 0, 0, 0, 16, 0, 0, 1, 0xF8, 0x01, 0 };
                        port_befehl(h, e[0], e[1], e[2], "INQUIRY", inq, 6, 36);
                        port_befehl(h, e[0], e[1], e[2], "READ SUB-CHANNEL", sub, 10, 16);
                        port_befehl(h, e[0], e[1], e[2], "READ CD roh + P-W", rpw, 12, 2448);
                        port_befehl(h, e[0], 1, e[2], "Ziel 1 (gibt es nicht)", inq, 6, 36);
                    }
                    off = *(ULONG *)(e + 8);
                }
            }
        } else printf("%s: GET_INQUIRY_DATA Fehler %lu\n", pfad, GetLastError());
        CloseHandle(h);
    }
    for (b = 'C'; b <= 'Z'; b++) {
        char w[4] = { (char)b, ':', '\\', 0 };
        HANDLE h;
        if (GetDriveTypeA(w) != DRIVE_CDROM) continue;
        sprintf(pfad, "\\\\.\\%c:", b);
        h = CreateFileA(pfad, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) { printf("%c: oeffnen Fehler %lu\n", b, GetLastError()); continue; }
        if (DeviceIoControl(h, IOCTL_SCSI_GET_ADDRESS, NULL, 0, puf, 32, &r, NULL))
            printf("%c: CD, Port %u Pfad %u Ziel %u LUN %u\n", b, puf[4], puf[5], puf[6], puf[7]);
        else printf("%c: CD, GET_ADDRESS Fehler %lu\n", b, GetLastError());
        CloseHandle(h);
    }
    return 0;
}
