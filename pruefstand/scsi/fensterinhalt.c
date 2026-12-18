/* fensterinhalt.exe <titelteil>
 * Listet alle Kindfenster eines sichtbaren Hauptfensters: Klasse, Text,
 * Lage auf dem Bildschirm (Mitte), sichtbar/aktiv, Haekchenzustand.
 * Fuer Windows NT 4.0, nur user32 + msvcrt. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static const char *g_teil;
static HWND g_ziel;
static int g_tiefe;

static BOOL CALLBACK such(HWND h, LPARAM lp)
{
    char t[256];
    (void)lp;
    if (!IsWindowVisible(h)) return TRUE;
    GetWindowTextA(h, t, sizeof t);
    if (strstr(t, g_teil)) {
        char k[64];
        GetClassNameA(h, k, sizeof k);
        /* Assistent bevorzugen (kleineres Fenster mit Kindern) */
        if (!g_ziel || GetWindow(h, GW_CHILD)) g_ziel = h;
    }
    return TRUE;
}

static void zeige(HWND h, int tiefe)
{
    HWND c;
    for (c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        char k[64], t[512];
        RECT r;
        LONG st = GetWindowLongA(c, GWL_STYLE);
        int i;
        GetClassNameA(c, k, sizeof k);
        t[0] = 0;
        SendMessageA(c, WM_GETTEXT, sizeof t, (LPARAM)t);
        for (i = 0; t[i]; i++) if (t[i] == '\r' || t[i] == '\n') t[i] = ' ';
        GetWindowRect(c, &r);
        printf("%*s[%s] \"%s\" mitte=%ld,%ld groesse=%ldx%ld%s%s",
               tiefe * 2, "", k, t, (r.left + r.right) / 2, (r.top + r.bottom) / 2,
               r.right - r.left, r.bottom - r.top,
               IsWindowVisible(c) ? "" : " UNSICHTBAR",
               IsWindowEnabled(c) ? "" : " GESPERRT");
        if (!lstrcmpiA(k, "Button")) {
            LONG art = st & 0x0F;
            if (art == BS_CHECKBOX || art == BS_AUTOCHECKBOX || art == BS_RADIOBUTTON ||
                art == BS_AUTORADIOBUTTON || art == BS_3STATE || art == BS_AUTO3STATE)
                printf(" haken=%ld", (long)SendMessageA(c, BM_GETCHECK, 0, 0));
            if (art == BS_DEFPUSHBUTTON) printf(" VORGABE");
        }
        if (!lstrcmpiA(k, "ComboBox")) {
            long n = (long)SendMessageA(c, CB_GETCOUNT, 0, 0);
            printf(" eintraege=%ld gewaehlt=%ld", n, (long)SendMessageA(c, CB_GETCURSEL, 0, 0));
        }
        if (!lstrcmpiA(k, "ListBox")) {
            long n = (long)SendMessageA(c, LB_GETCOUNT, 0, 0), j;
            printf(" eintraege=%ld", n);
            for (j = 0; j < n && j < 20; j++) {
                char e[256];
                if (SendMessageA(c, LB_GETTEXTLEN, j, 0) < (LRESULT)sizeof e) {
                    SendMessageA(c, LB_GETTEXT, j, (LPARAM)e);
                    printf("\n%*s  - %s", tiefe * 2, "", e);
                }
            }
        }
        if (!lstrcmpiA(k, "msctls_progress32"))
            printf(" fortschritt=%ld", (long)SendMessageA(c, 0x0408 /*PBM_GETPOS*/, 0, 0));
        printf("\n");
        if (tiefe < 6) zeige(c, tiefe + 1);
    }
}

int main(int argc, char **argv)
{
    char t[256], k[64];
    RECT r;
    if (argc < 2) { printf("fensterinhalt <titelteil>\n"); return 2; }
    g_teil = argv[1];
    EnumWindows(such, 0);
    if (!g_ziel) { printf("kein sichtbares Fenster mit \"%s\"\n", g_teil); return 1; }
    GetWindowTextA(g_ziel, t, sizeof t);
    GetClassNameA(g_ziel, k, sizeof k);
    GetWindowRect(g_ziel, &r);
    printf("FENSTER [%s] \"%s\" %ld,%ld-%ld,%ld%s\n", k, t, r.left, r.top, r.right, r.bottom,
           GetForegroundWindow() == g_ziel ? " VORNE" : "");
    (void)g_tiefe;
    zeige(g_ziel, 1);
    return 0;
}
