/* scsiports.exe -- listet \\.\Scsi0: .. \\.\Scsi15: mit den Geraeten
 * (IOCTL_SCSI_GET_INQUIRY_DATA) und GET_ADDRESS von C:..Z: (CD-Laufwerke). */
#include <windows.h>
#include <stdio.h>

#define IOCTL_SCSI_GET_INQUIRY_DATA 0x0004100C
#define IOCTL_SCSI_GET_ADDRESS      0x00041018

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
            for (b = 0; b < busse; b++) {
                ULONG off = *(ULONG *)(puf + 4 + b * 8 + 4);
                while (off && off < r) {
                    UCHAR *e = puf + off;   /* SCSI_INQUIRY_DATA: Path,Target,Lun,Claimed, ULONG Len, ULONG Next, Daten */
                    UCHAR *q = e + 12;
                    printf("   Pfad %u Ziel %u LUN %u belegt=%u Typ %u  %.8s %.16s\n", e[0], e[1], e[2], e[3],
                           q[0] & 31, q + 8, q + 16);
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
