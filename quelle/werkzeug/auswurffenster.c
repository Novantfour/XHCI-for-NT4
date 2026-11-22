/*
 *  auswurffenster.c -- Wartanzeige "USB-Geraet sicher entfernen" fuer
 *  USBTASTEN.EXE (siehe auswurffenster.h).
 *
 *  Ein Fenster je Laufwerk.  Ein Faden fuehrt usb_auswerfen_warten aus
 *  und schreibt nur Schritt und Sekunden in den Zustand; das Fenster
 *  zeichnet sich im 80-ms-Takt neu (Drehkreis am laufenden Schritt,
 *  Laufbalken).  Fertig ist erst, wenn der Treiber "ausgeworfen:" meldet
 *  -- er schickt das, wenn alle Lese- und Schreibauftraege durch sind,
 *  der Stick seinen Puffer geschrieben hat und kein Befehl mehr an ihn
 *  geht.  Dann gruener Haken und "kann herausgezogen werden"; wird der
 *  Stick gezogen, schliesst sich das Fenster von selbst.
 *
 *  Lebensdauer: Der Faden beruehrt den Zustand nach seinem letzten
 *  PostMessage (WM_AW_ENDE) nicht mehr; vorher wird das Fenster nie
 *  zerstoert (auch nicht beim Abziehen).  Das Fenster laesst sich erst
 *  schliessen, wenn der Faden fertig ist; "Abbrechen" setzt nur die
 *  Marke, die usb_auswerfen_warten abfragt.  Freigegeben wird in
 *  WM_NCDESTROY.
 *
 *  Nur Win32 von NT 4.0 (user32, gdi32), keine C-Laufzeit.
 */

#include <windows.h>
#include "auswurf.h"
#include "auswurffenster.h"
#include "sprache.h"

#define WM_AW_ENDE      (WM_APP + 20)   /* wp: Ergebnis von usb_auswerfen_warten */
#define WM_AW_TREIBER   (WM_APP + 21)   /* wp: 1 = Dateisystem war nicht abgemeldet */
#define TAKT            1
#define ID_KNOPF        100

#define BREITE          430
#define ZEILE_BALKEN    198     /* Laufbalken unter dem Hinweis (bis 3 Zeilen) */
#define ZEILE_KNOPF     226
#define HOEHE           292

/*  Zustand des Fensters  */
#define Z_LAEUFT        0   /* Faden arbeitet */
#define Z_TREIBER       1   /* Faden fertig, Meldung des Treibers steht aus */
#define Z_FERTIG        2   /* kann gezogen werden */
#define Z_FEHLER        3   /* nichts ausgeworfen bzw. Warnung */

typedef struct {
    auswurf_rueck  r;               /* zuerst: wird auf AUSWURF gecastet */
    HWND           h;
    HWND           knopf;
    char           lw;
    volatile LONG  schritt;
    volatile LONG  sekunden;
    volatile LONG  abbruch;
    volatile LONG  faden_laeuft;
    int            zustand;
    int            warn;
    DWORD          takt;            /* Bildnummer der Animation */
    DWORD          schritt_seit;    /* GetTickCount beim Schrittwechsel */
    DWORD          treiber_seit;
    char           name[64];
    char           meldung[400];
} AUSWURF;

static HINSTANCE      gInst;
static HWND           gOffen[26];
static char           gName[26][64];
static HFONT          gFett, gNormal;
static ATOM           gKlasse;

/* ---------------- Faden ---------------- */

static void
r_schritt (auswurf_rueck *r, int s, int sek)
{
    AUSWURF *a = (AUSWURF *)r;
    (void)sek;
    if (s != a->schritt) {
        a->schritt_seit = GetTickCount();
    }
    InterlockedExchange((LONG *)&a->schritt, s);
}

static int
r_abbrechen (auswurf_rueck *r)
{
    return ((AUSWURF *)r)->abbruch != 0;
}

static DWORD WINAPI
faden (LPVOID p)
{
    AUSWURF *a = (AUSWURF *)p;
    HWND     h = a->h;
    int      e;

    e = usb_auswerfen_warten(a->lw, a->meldung, sizeof(a->meldung), 0, &a->r);
    InterlockedExchange((LONG *)&a->faden_laeuft, 0);
    PostMessageA(h, WM_AW_ENDE, (WPARAM)e, 0);      /* danach: a nicht mehr anfassen */
    return 0;
}

/* ---------------- Zeichnen ---------------- */

static void
text (HDC dc, int x, int y, int b, int hoehe, const char *t, HFONT f, COLORREF farbe)
{
    RECT r;
    SelectObject(dc, f);
    SetTextColor(dc, farbe);
    r.left = x; r.top = y; r.right = x + b; r.bottom = y + hoehe;
    DrawTextA(dc, t, -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
}

static void
kreis (HDC dc, int x, int y, int r, COLORREF farbe)
{
    HBRUSH b  = CreateSolidBrush(farbe);
    HPEN   p  = CreatePen(PS_SOLID, 1, farbe);
    HGDIOBJ ab = SelectObject(dc, b), ap = SelectObject(dc, p);
    Ellipse(dc, x - r, y - r, x + r + 1, y + r + 1);
    SelectObject(dc, ab); SelectObject(dc, ap);
    DeleteObject(b); DeleteObject(p);
}

/*  Gruener Haken (erledigter Schritt), Mitte x,y.  */
static void
haken (HDC dc, int x, int y)
{
    HPEN    p  = CreatePen(PS_SOLID, 2, RGB(30, 140, 50));
    HGDIOBJ ap = SelectObject(dc, p);
    MoveToEx(dc, x - 5, y, NULL);
    LineTo(dc, x - 2, y + 3);
    LineTo(dc, x + 5, y - 4);
    SelectObject(dc, ap);
    DeleteObject(p);
}

/*  Drehkreis: acht Punkte, der hellste wandert im Uhrzeigersinn.  */
static void
drehkreis (HDC dc, int x, int y, DWORD takt)
{
    static const signed char px[8] = { 0, 4, 6, 4, 0, -4, -6, -4 };
    static const signed char py[8] = { -6, -4, 0, 4, 6, 4, 0, -4 };
    int i;
    for (i = 0; i < 8; i += 1) {
        int alter = (int)((takt - (DWORD)i) & 7);          /* 0 = vorne */
        int g = 40 + alter * 24;
        kreis(dc, x + px[i], y + py[i], alter == 0 ? 2 : 1, RGB(g, g, g + 20));
    }
}

/*  Laufbalken: Bloecke wandern von links nach rechts (NT 4.0 hat keinen
 *  "Marquee"-Fortschrittsbalken).  voll: gruener, gefuellter Balken.  */
static void
balken (HDC dc, int x, int y, int b, int hoehe, DWORD takt, int voll)
{
    RECT   r;
    HBRUSH f;
    int    i;

    r.left = x; r.top = y; r.right = x + b; r.bottom = y + hoehe;
    DrawEdge(dc, &r, EDGE_SUNKEN, BF_RECT);
    InflateRect(&r, -2, -2);
    FillRect(dc, &r, (HBRUSH)GetStockObject(WHITE_BRUSH));
    if (voll) {
        f = CreateSolidBrush(RGB(52, 170, 74));
        FillRect(dc, &r, f);
        DeleteObject(f);
        return;
    }
    f = CreateSolidBrush(RGB(0, 0, 128));
    {
        int weg  = (r.right - r.left) + 60;
        int kopf = (int)((takt * 6) % (DWORD)weg);
        for (i = 0; i < 5; i += 1) {
            RECT k;
            k.left   = r.left + kopf - 60 + i * 12;
            k.right  = k.left + 9;
            k.top    = r.top + 1;
            k.bottom = r.bottom - 1;
            if (k.left < r.left)   k.left  = r.left;
            if (k.right > r.right) k.right = r.right;
            if (k.right > k.left) {
                FillRect(dc, &k, f);
            }
        }
    }
    DeleteObject(f);
}

static void
zeichnen (AUSWURF *a, HDC dc)
{
    static const char *schritte_de[4] = {
        "Gepufferte Daten auf das Laufwerk schreiben",
        "Warten, bis kein Programm mehr darauf zugreift",
        "Dateisystem abmelden",
        "Letzte Lese- und Schreibvorg\xe4nge abwarten, Ger\xe4t anhalten",
    };
    static const char *schritte_en[4] = {
        "Write buffered data to the drive",
        "Wait until no program is using it any more",
        "Dismount the file system",
        "Wait for the last reads and writes, stop the device",
    };
    const char **schritte = sprache_en() ? schritte_en : schritte_de;
    RECT     rc;
    HICON    ic;
    char     t[300];
    int      i, s = (int)a->schritt, y;
    COLORREF grau = GetSysColor(COLOR_GRAYTEXT), schwarz = GetSysColor(COLOR_BTNTEXT);

    /*  Sekunden nach der Uhr, nicht nach den Durchlaeufen der
     *  Sperrschleife (deren Dauer schwankt mit Sperrversuch und
     *  Ausschreiben).  */
    a->sekunden = (LONG)((GetTickCount() - a->schritt_seit) / 1000);

    GetClientRect(a->h, &rc);
    FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
    SetBkMode(dc, TRANSPARENT);

    /*  Symbol: Auswurf, blinkend solange gearbeitet wird; Haken; Warnung  */
    if (a->zustand == Z_FERTIG) {
        ic = (HICON)LoadImageA(gInst, MAKEINTRESOURCEA(2), IMAGE_ICON, 32, 32, LR_SHARED);
    } else if (a->zustand == Z_FEHLER) {
        ic = LoadIconA(NULL, IDI_EXCLAMATION);
    } else {
        ic = (HICON)LoadImageA(gInst, MAKEINTRESOURCEA(((a->takt / 6) & 1) ? 4 : 3),
                               IMAGE_ICON, 32, 32, LR_SHARED);
    }
    if (ic) {
        DrawIconEx(dc, 16, 16, ic, 32, 32, 0, NULL, DI_NORMAL);
    }

    /*  Ueberschrift  */
    if (a->zustand == Z_FERTIG) {
        wsprintfA(t, TX("%c: kann jetzt herausgezogen werden", "%c: can now be unplugged"), a->lw);
    } else if (a->zustand == Z_FEHLER) {
        wsprintfA(t, TX("%c: noch NICHT herausziehen", "%c: do NOT unplug yet"), a->lw);
        if (a->warn) wsprintfA(t, TX("%c: angehalten -- mit Warnung", "%c: stopped -- with a warning"), a->lw);
    } else {
        wsprintfA(t, TX("USB-Laufwerk %c: wird sicher entfernt ...", "Safely removing USB drive %c: ..."), a->lw);
    }
    text(dc, 64, 14, BREITE - 80, 18, t, gFett, schwarz);
    if (a->name[0]) {
        text(dc, 64, 31, BREITE - 80, 16, a->name, gNormal, grau);
    }

    /*  Schritte: erledigt (Haken), laufend (Drehkreis), offen (Punkt)  */
    y = 56;
    for (i = 0; i < 4; i += 1) {
        int nr = i + 1;
        int erledigt = (a->zustand == Z_FERTIG) || nr < s ||
                       (a->zustand == Z_TREIBER && nr < 4);
        int laeuft   = !erledigt && nr == s &&
                       (a->zustand == Z_LAEUFT || a->zustand == Z_TREIBER);
        if (a->zustand == Z_FEHLER) {
            laeuft = 0;
        }
        if (erledigt) {
            haken(dc, 72, y + 7);
        } else if (laeuft) {
            drehkreis(dc, 72, y + 7, a->takt);
        } else {
            kreis(dc, 72, y + 7, 1, grau);
        }
        lstrcpynA(t, schritte[i], sizeof(t));
        if (nr == AUSWURF_SCHRITT_BELEGT && laeuft && a->sekunden > 0) {
            wsprintfA(t, "%s (%d s)", schritte[i], (int)a->sekunden);
        }
        text(dc, 86, y, BREITE - 100, 16, t, (laeuft ? gFett : gNormal),
             (erledigt || laeuft) ? schwarz : grau);
        y += 19;
    }

    /*  Hinweis- bzw. Ergebnistext  */
    y += 6;
    t[0] = '\0';
    if (a->zustand == Z_FERTIG) {
        lstrcpynA(t, TX("Alle Daten sind geschrieben, das Dateisystem ist abgemeldet, und "
                        "es laufen keine Lese- oder Schreibvorg\xe4nge mehr. Dieses Fenster "
                        "schlie\xdft sich, sobald der Stick gezogen ist.",
                        "All data has been written, the file system is dismounted and no "
                        "reads or writes are running any more. This window closes as "
                        "soon as the stick is unplugged."), sizeof(t));
    } else if (a->zustand == Z_FEHLER) {
        lstrcpynA(t, a->meldung, sizeof(t));
    } else if (s == AUSWURF_SCHRITT_BELEGT && a->sekunden >= 8) {
        wsprintfA(t, TX("Das Laufwerk wird noch benutzt. Bitte Dateien, Programme und "
                        "Explorer-Fenster schlie\xdf" "en, die auf %c: zugreifen -- es geht "
                        "dann von selbst weiter. Noch NICHT herausziehen.",
                        "The drive is still in use. Please close files, programs and "
                        "Explorer windows that access %c: -- it then continues by "
                        "itself. Do NOT unplug yet."), a->lw);
    } else {
        lstrcpynA(t, TX("Bitte warten, noch NICHT herausziehen.", "Please wait, do NOT unplug yet."), sizeof(t));
    }
    text(dc, 64, y, BREITE - 80, 54, t, gNormal,
         (a->zustand == Z_FEHLER || (s == AUSWURF_SCHRITT_BELEGT && a->sekunden >= 8))
             ? RGB(128, 0, 0) : schwarz);              /* VGA-Dunkelrot, auch bei 16 Farben */

    if (a->zustand != Z_FEHLER) {
        balken(dc, 64, ZEILE_BALKEN, BREITE - 80, 14, a->takt, a->zustand == Z_FERTIG);
    }
}

/* ---------------- Fenster ---------------- */

static void
knopf_setzen (AUSWURF *a)
{
    if (a->zustand == Z_FERTIG || a->zustand == Z_FEHLER) {
        SetWindowTextA(a->knopf, "OK");
        EnableWindow(a->knopf, TRUE);
    } else if (a->abbruch) {
        SetWindowTextA(a->knopf, TX("Wird abgebrochen ...", "Cancelling ..."));
        EnableWindow(a->knopf, FALSE);
    } else {
        SetWindowTextA(a->knopf, TX("Abbrechen", "Cancel"));
        /*  Abbrechen geht nur, solange noch nichts abgemeldet ist.  */
        EnableWindow(a->knopf, a->zustand == Z_LAEUFT && a->schritt <= AUSWURF_SCHRITT_BELEGT);
    }
}

static void
fertig (AUSWURF *a, int warn)
{
    if (warn) {
        a->zustand = Z_FEHLER;
        a->warn    = 1;
        lstrcpynA(a->meldung, TX("Der Stick ist angehalten, aber das Dateisystem war nicht "
                                 "abgemeldet. Was ein Programm noch nicht gespeichert hatte, "
                                 "kann fehlen. Herausziehen ist jetzt m\xf6glich.",
                                 "The stick is stopped, but the file system was not "
                                 "dismounted. Anything a program had not saved yet may be "
                                 "missing. It can be unplugged now."), sizeof(a->meldung));
    } else {
        a->zustand = Z_FERTIG;
    }
    if (gName[a->lw - 'A'][0]) {
        lstrcpynA(a->name, gName[a->lw - 'A'], sizeof(a->name));
    }
    knopf_setzen(a);
    MessageBeep(warn ? MB_ICONEXCLAMATION : MB_ICONASTERISK);
    SetForegroundWindow(a->h);
}

static LRESULT CALLBACK
fensterfunktion (HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    AUSWURF *a = (AUSWURF *)GetWindowLongA(h, GWL_USERDATA);

    switch (msg) {
    case WM_CREATE:
        a = (AUSWURF *)((CREATESTRUCTA *)lp)->lpCreateParams;
        SetWindowLongA(h, GWL_USERDATA, (LONG)a);
        a->h = h;
        a->knopf = CreateWindowExA(0, "BUTTON", TX("Abbrechen", "Cancel"),
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                   BREITE - 120, ZEILE_KNOPF, 96, 24, h,
                                   (HMENU)ID_KNOPF, gInst, NULL);
        SendMessageA(a->knopf, WM_SETFONT, (WPARAM)gNormal, 0);
        SetTimer(h, TAKT, 80, NULL);
        return 0;

    case WM_TIMER:
        a->takt += 1;
        if (a->zustand == Z_TREIBER && GetTickCount() - a->treiber_seit > 10000) {
            /*  Treiber hat den Auswurf bestaetigt (IOCTL fertig), die
             *  Meldung kam aber nicht an (alter Treiber, Abholer haengt).  */
            fertig(a, 0);
        }
        if ((a->zustand == Z_FERTIG || (a->zustand == Z_FEHLER && a->warn)) &&
            !a->faden_laeuft && !usb_laufwerk(a->lw, 0, 0)) {
            DestroyWindow(h);                      /* gezogen */
            return 0;
        }
        knopf_setzen(a);
        InvalidateRect(h, NULL, FALSE);
        return 0;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC         dc = BeginPaint(h, &ps);
        RECT        rc;
        HDC         m;
        HBITMAP     b;
        HGDIOBJ     alt;

        GetClientRect(h, &rc);
        m   = CreateCompatibleDC(dc);
        b   = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        alt = SelectObject(m, b);
        zeichnen(a, m);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, m, 0, 0, SRCCOPY);
        SelectObject(m, alt);
        DeleteObject(b);
        DeleteDC(m);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;

    case WM_AW_ENDE:
        switch ((int)wp) {
        case AUSWURF_OK:
            if (a->zustand == Z_LAEUFT) {
                a->zustand      = Z_TREIBER;
                a->schritt      = AUSWURF_SCHRITT_TREIBER;
                a->treiber_seit = GetTickCount();
            }
            break;
        case AUSWURF_ABGEBROCHEN:
            DestroyWindow(h);
            return 0;
        case AUSWURF_ABGEZOGEN:
            a->zustand = Z_FEHLER;
            lstrcpynA(a->meldung, TX("Der Stick wurde gezogen, bevor alles abgeschlossen war. "
                                     "Was noch nicht geschrieben war, kann fehlen.",
                                     "The stick was unplugged before everything was finished. "
                                     "Anything not yet written may be missing."), sizeof(a->meldung));
            break;
        default:
            a->zustand = Z_FEHLER;
            break;
        }
        knopf_setzen(a);
        return 0;

    case WM_AW_TREIBER:
        if (a->zustand != Z_FERTIG) {
            fertig(a, (int)wp);
        }
        return 0;

    case WM_COMMAND:
        if (LOWORD(wp) == ID_KNOPF || LOWORD(wp) == IDCANCEL || LOWORD(wp) == IDOK) {
            if (a->zustand == Z_FERTIG || a->zustand == Z_FEHLER) {
                if (!a->faden_laeuft) DestroyWindow(h);
            } else if (LOWORD(wp) == IDOK) {
                /*  Eingabe bricht nicht ab -- nur Esc oder der Knopf.  */
            } else if (a->schritt <= AUSWURF_SCHRITT_BELEGT) {
                InterlockedExchange((LONG *)&a->abbruch, 1);
                knopf_setzen(a);
            }
        }
        return 0;

    case WM_CLOSE:
        SendMessageA(h, WM_COMMAND, ID_KNOPF, 0);
        return 0;

    case WM_DESTROY:
        KillTimer(h, TAKT);
        if (gOffen[a->lw - 'A'] == h) {
            gOffen[a->lw - 'A'] = NULL;
        }
        return 0;

    case WM_NCDESTROY:
        if (a) {
            HeapFree(GetProcessHeap(), 0, a);
            SetWindowLongA(h, GWL_USERDATA, 0);
        }
        break;
    }
    return DefWindowProcA(h, msg, wp, lp);
}

/* ---------------- Schnittstelle ---------------- */

void
auswurf_fenster_oeffnen (HINSTANCE inst, char lw)
{
    AUSWURF *a;
    DWORD    tid;
    HANDLE   f;
    int      x, y;

    if (lw < 'A' || lw > 'Z') {
        return;
    }
    if (gOffen[lw - 'A'] && IsWindow(gOffen[lw - 'A'])) {
        SetForegroundWindow(gOffen[lw - 'A']);     /* laeuft schon */
        return;
    }
    gInst = inst;
    if (!gKlasse) {
        WNDCLASSA k;
        ZeroMemory(&k, sizeof(k));
        k.lpfnWndProc   = fensterfunktion;
        k.hInstance     = inst;
        k.hIcon         = LoadIconA(inst, MAKEINTRESOURCEA(3));
        k.hCursor       = LoadCursorA(NULL, IDC_ARROW);
        k.lpszClassName = "UsbAuswurfFenster";
        gKlasse = RegisterClassA(&k);
        gNormal = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        gFett   = CreateFontA(-11, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                              DEFAULT_PITCH | FF_SWISS, "MS Sans Serif");
    }

    a = (AUSWURF *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*a));
    if (a == NULL) {
        return;
    }
    a->r.schritt   = r_schritt;
    a->r.abbrechen = r_abbrechen;
    a->lw          = lw;
    a->schritt     = AUSWURF_SCHRITT_SCHREIBEN;
    a->schritt_seit = GetTickCount();
    a->faden_laeuft = 1;
    gName[lw - 'A'][0] = '\0';

    x = (GetSystemMetrics(SM_CXSCREEN) - BREITE) / 2;
    y = (GetSystemMetrics(SM_CYSCREEN) - HOEHE) / 3;
    if (!CreateWindowExA(WS_EX_TOPMOST | WS_EX_DLGMODALFRAME, "UsbAuswurfFenster",
                         TX("USB-Ger\xe4t sicher entfernen", "Safely Remove USB Device"),
                         WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                         x, y, BREITE, HOEHE, NULL, NULL, inst, a)) {
        HeapFree(GetProcessHeap(), 0, a);
        return;
    }
    gOffen[lw - 'A'] = a->h;
    SetForegroundWindow(a->h);

    f = CreateThread(NULL, 0, faden, a, 0, &tid);
    if (f == NULL) {
        a->faden_laeuft = 0;
        a->zustand = Z_FEHLER;
        lstrcpynA(a->meldung, TX("Interner Fehler: kein Faden.", "Internal error: no thread."), sizeof(a->meldung));
        knopf_setzen(a);
    } else {
        CloseHandle(f);
    }
}

int
auswurf_fenster_treiber (char lw, const char *name, int warn)
{
    HWND h;

    if (lw < 'A' || lw > 'Z') {
        return 0;
    }
    h = gOffen[lw - 'A'];
    if (h == NULL || !IsWindow(h)) {
        return 0;
    }
    lstrcpynA(gName[lw - 'A'], name, sizeof(gName[0]));
    return PostMessageA(h, WM_AW_TREIBER, (WPARAM)(warn != 0), 0) ? 1 : 0;
}

int
auswurf_fenster_laufend (void)
{
    int i, n = 0;
    for (i = 0; i < 26; i += 1) {
        HWND h = gOffen[i];
        if (h && IsWindow(h)) {
            AUSWURF *a = (AUSWURF *)GetWindowLongA(h, GWL_USERDATA);
            if (a && (a->zustand == Z_LAEUFT || a->zustand == Z_TREIBER)) {
                n += 1;
            }
        }
    }
    return n;
}

int
auswurf_fenster_nachricht (MSG *m)
{
    HWND h = m->hwnd;
    while (h && GetParent(h)) h = GetParent(h);
    if (h && gKlasse) {
        char k[32];
        if (GetClassNameA(h, k, sizeof(k)) && lstrcmpA(k, "UsbAuswurfFenster") == 0) {
            /*  Eingabe und Esc ohne Dialogvorlage  */
            if (m->message == WM_KEYDOWN && (m->wParam == VK_ESCAPE || m->wParam == VK_RETURN)) {
                SendMessageA(h, WM_COMMAND, m->wParam == VK_RETURN ? IDOK : IDCANCEL, 0);
                return 1;
            }
        }
    }
    return 0;
}
