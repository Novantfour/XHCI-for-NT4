/* ereignis.exe [Log] [Minuten] -- Ereignisse der letzten N Minuten (Vorgabe System, 60) */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
int main(int argc, char **argv)
{
    const char *log = argc > 1 ? argv[1] : "System";
    DWORD min = argc > 2 ? (DWORD)atoi(argv[2]) : 60, ab = (DWORD)time(NULL) - min * 60;
    HANDLE h = OpenEventLogA(NULL, log);
    static BYTE puf[65536];
    DWORD gelesen, noetig;
    if (!h) { printf("OpenEventLog %lu\n", GetLastError()); return 1; }
    while (ReadEventLogA(h, EVENTLOG_BACKWARDS_READ | EVENTLOG_SEQUENTIAL_READ, 0, puf, sizeof puf, &gelesen, &noetig)) {
        BYTE *p = puf;
        while (p < puf + gelesen) {
            EVENTLOGRECORD *r = (EVENTLOGRECORD *)p;
            if (r->TimeGenerated < ab) { CloseEventLog(h); return 0; }
            {
                time_t t = r->TimeGenerated; struct tm *z = localtime(&t);
                char *q = (char *)(r + 1), *s = (char *)r + r->StringOffset; WORD i;
                printf("%02d:%02d:%02d %-6s %-20s ID %lu:", z->tm_hour, z->tm_min, z->tm_sec,
                       r->EventType == 1 ? "FEHLER" : r->EventType == 2 ? "WARN" : "INFO", q,
                       r->EventID & 0xFFFF);
                for (i = 0; i < r->NumStrings && i < 6; i++) { printf(" [%.120s]", s); s += strlen(s) + 1; }
                if (r->DataLength >= 4 && r->DataLength <= 64) {
                    DWORD k; printf(" Daten:");
                    for (k = 0; k < r->DataLength; k++) printf("%02X", ((BYTE *)r + r->DataOffset)[k]);
                }
                printf("\n");
            }
            p += r->Length;
        }
    }
    CloseEventLog(h);
    return 0;
}
