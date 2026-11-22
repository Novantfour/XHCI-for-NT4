/*
 *  werkzeug/usbgeraet.c -- jedes bereitgestellte USB-Geraet ansehen.
 *
 *  Zugleich das Beispiel dafuer, wie ein Treiber im Benutzermodus die
 *  Schnittstelle aus ober/ntusbgen.h benutzt: Geraet im DEVICEMAP
 *  suchen, oeffnen, INFO lesen, Deskriptoren lesen, Daten lesen.  Ein
 *  Joystick- oder Druckertreiber tut im Kern nichts anderes.
 *
 *      usbgeraet                    alle Geraete, eine Zeile je Stueck
 *      usbgeraet N                  Geraet N ausfuehrlich
 *      usbgeraet N hid              HID-Berichtsdeskriptor (Joystick!)
 *      usbgeraet N lesen EP [n]     n Berichte vom Endpunkt EP lesen
 *      usbgeraet N steuer RT RQ WV WI WL
 *                                   rohe Steueranfrage, Werte hex
 *      usbgeraet N schreiben EP text
 *                                   Text auf einen Bulk-OUT-Endpunkt --
 *                                   so bekommt ein Drucker Rohdaten
 *      usbgeraet N stall EP         Endpunktsperre aufheben
 *      usbgeraet auswerfen X:       USB-Laufwerk sicher entfernen:
 *                                   Cache ausschreiben, sperren, das
 *                                   Dateisystem abloesen
 *      usbgeraet N lesetest [MB]    Massenspeicher: roh ueber Bulk-Only
 *                                   lesen, Durchsatz messen und pruefen,
 *                                   ob jeder Sektor seine Nummer traegt
 *                                   (Pruefstick vom Wirt, siehe vm/)
 *      usbgeraet N alt A            alternative Einstellung A waehlen
 *      usbgeraet N iso EP n [L]     n isochrone Rahmen; bei OUT je L Byte
 *                                   eines Pruefmusters (16-Bit-Werte, die
 *                                   Rahmen und Stelle kodieren)
 *      usbgeraet N schreiben EP -x 55 53 42 43 ...
 *                                   beliebige Bytes, hex -- fuer
 *                                   binaere Geraetebefehle
 *
 *  Nur kernel32 und advapi32, keine Laufzeitbibliothek -- dieselbe
 *  Machart wie die anderen Werkzeuge.
 */

#include <windows.h>
#include "sprache.h"
#include "ntbasis.h"
#include "auswurf.h"
#include "../ober/ntusbgen.h"

static char puffer[sizeof(NTUG_ERGEBNIS) + NTUG_MAX_DATEN];


/* ==================================================================== */

static unsigned long
hex (const char *s)
{
    unsigned long v = 0;

    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
    }

    for (;;) {
        char c = *s;

        if      (c >= '0' && c <= '9') v = v * 16 + (unsigned long)(c - '0');
        else if (c >= 'a' && c <= 'f') v = v * 16 + (unsigned long)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v = v * 16 + (unsigned long)(c - 'A' + 10);
        else break;

        if (v > 0x0FFFFFFFUL) break;      /* Ueberlauf: nicht weiter schieben */
        s += 1;
    }

    return v;
}

/*  Dezimalzahl 0..grenze aus s; bei ungueltiger Eingabe oder ueber der
 *  Grenze wird die Vorgabe zurueckgegeben und *ok (falls != 0) auf 0
 *  gesetzt.  Zentrale Pruefung fuer die Zaehlwerte der Unterbefehle.  */
static unsigned long
zahl_bis (const char *s, unsigned long vorgabe, unsigned long grenze, int *ok)
{
    unsigned long v = 0;
    int           n = 0;

    if (ok != 0) *ok = 1;
    if (s == 0 || *s == '\0') { if (ok) *ok = 0; return vorgabe; }
    for (; *s != '\0'; s += 1) {
        if (*s < '0' || *s > '9') { if (ok) *ok = 0; return vorgabe; }
        v = v * 10 + (unsigned long)(*s - '0');
        if (v > grenze) { if (ok) *ok = 0; return grenze; }
        n += 1;
    }
    if (n == 0) { if (ok) *ok = 0; return vorgabe; }
    return v;
}

static HANDLE
oeffnen (int n)
{
    char name[32];

    strcpy(name, "\\\\.\\UsbDev");
    {
        char z[8];
        int  k = 0, i = (int)strlen(name);

        do { z[k++] = (char)('0' + n % 10); n /= 10; } while (n != 0);
        while (k != 0) { name[i++] = z[--k]; }
        name[i] = '\0';
    }

    return CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL,
                       OPEN_EXISTING, 0, NULL);
}

static NTUG_ERGEBNIS *
rufe (HANDLE h, DWORD code, void *ein, DWORD einlen)
{
    DWORD got = 0;

    if (!DeviceIoControl(h, code, ein, einlen, puffer, sizeof(puffer),
                         &got, NULL) || got < sizeof(NTUG_ERGEBNIS)) {
        printf(TX("  Aufruf gescheitert (Fehler %lu)\n", "  call failed (error %lu)\n"), GetLastError());
        return 0;
    }

    return (NTUG_ERGEBNIS *)puffer;
}

static const char *
klasse (unsigned char k)
{
    switch (k) {
        case 0x00: return TX("(je Schnittstelle)", "(per interface)");
        case 0x01: return "Audio";
        case 0x02: return TX("Kommunikation", "Communications");
        case 0x03: return "HID";
        case 0x05: return TX("Physikalisch", "Physical");
        case 0x06: return TX("Bild (Scanner/Kamera)", "Image (scanner/camera)");
        case 0x07: return TX("Drucker", "Printer");
        case 0x08: return TX("Massenspeicher", "Mass storage");
        case 0x09: return "Hub";
        case 0x0A: return TX("CDC-Daten", "CDC data");
        case 0x0B: return TX("Chipkarte", "Smart card");
        case 0x0E: return "Video";
        case 0xDC: return TX("Diagnose", "Diagnostic");
        case 0xE0: return TX("Funk", "Wireless");
        case 0xEF: return TX("Verschiedenes", "Miscellaneous");
        case 0xFE: return TX("Anwendungsspezifisch", "Application specific");
        case 0xFF: return TX("Herstellereigen", "Vendor specific");
        default:   return "?";
    }
}

static const char *
geschw (unsigned char g)
{
    switch (g) {
        case NTUG_GESCHW_LOW:   return "1,5M";
        case NTUG_GESCHW_FULL:  return "12M";
        case NTUG_GESCHW_HIGH:  return "480M";
        case NTUG_GESCHW_SUPER: return "5G";
        default:                return "?";
    }
}

static void
hexzeilen (const unsigned char *p, unsigned long n)
{
    unsigned long i;

    for (i = 0; i < n; i += 1) {

        if ((i % 16) == 0) {
            printf("    %04lx  ", i);
        }

        printf("%02x ", p[i]);

        if ((i % 16) == 15 || i + 1 == n) {
            printf("\n");
        }
    }
}


/* ==================================================================== *
 *  Liste
 * ==================================================================== */

static int
info_holen (HANDLE h, NTUG_INFO *i)
{
    NTUG_ERGEBNIS *e = rufe(h, IOCTL_NTUG_INFO, NULL, 0);

    if (e == 0 || e->Fehler != 0) {
        return 0;
    }

    memcpy(i, e + 1, sizeof(*i));
    return 1;
}

static void
liste (void)
{
    int n, gefunden = 0;

    printf(TX("\n  nr  hst:prd    if  klasse                  geschw  "
           "ep  produkt\n", "\n  no  vid:pid    if  class                   speed   ep  product\n"));
    printf("  -----------------------------------------------------------"
           "-----------\n");

    for (n = 0; n < 64; n += 1) {

        HANDLE    h = oeffnen(n);
        NTUG_INFO i;

        if (h == INVALID_HANDLE_VALUE) {
            continue;
        }

        if (info_holen(h, &i)) {
            gefunden += 1;
            printf("  %2d  %04x:%04x  %2u  %02x %-20s %-6s  %2u  %s\n",
                   n, i.Hersteller, i.Produkt, i.IfNummer, i.IfKlasse,
                   klasse(i.IfKlasse), geschw(i.Geschwindigkeit),
                   i.AnzahlEp, i.ProduktText[0] ? i.ProduktText : "-");
        }

        CloseHandle(h);
    }

    if (gefunden == 0) {
        printf(TX("  keine.  Tastatur und Maus erscheinen hier nicht -- die\n"
               "  gehen an kbdclass und mouclass.  Alles andere, was\n"
               "  steckt, sollte hier stehen.\n", "  none.  Keyboard and mouse do not appear here -- they\n  go to kbdclass and mouclass.  Everything else that\n  is plugged in should be listed here.\n"));
    }

    printf("\n");
}


/* ==================================================================== *
 *  Ein Geraet ausfuehrlich
 * ==================================================================== */

static void
ausfuehrlich (HANDLE h)
{
    NTUG_INFO      i;
    NTUG_DESK      q;
    NTUG_ERGEBNIS *e;
    unsigned       k;

    if (!info_holen(h, &i)) {
        printf(TX("  INFO nicht lesbar.\n", "  INFO not readable.\n"));
        return;
    }

    printf(TX("\n  Geraet    %04x:%04x  Ausgabe %x.%02x\n", "\n  Device    %04x:%04x  release %x.%02x\n"),
           i.Hersteller, i.Produkt, i.Ausgabe >> 8, i.Ausgabe & 0xFF);
    printf(TX("  Hersteller  %s\n", "  Vendor      %s\n"), i.HerstellerText[0] ? i.HerstellerText : "-");
    printf(TX("  Produkt     %s\n", "  Product     %s\n"), i.ProduktText[0] ? i.ProduktText : "-");
    printf(TX("  Seriennr.   %s\n", "  Serial no.  %s\n"), i.Seriennummer[0] ? i.Seriennummer : "-");
    printf(TX("  Geraeteklasse   %02x/%02x/%02x  %s\n", "  Device class    %02x/%02x/%02x  %s\n"), i.GeraetKlasse,
           i.GeraetUnter, i.GeraetProtokoll, klasse(i.GeraetKlasse));
    printf(TX("  Schnittstelle   %u, Alternative %u, %02x/%02x/%02x  %s\n", "  Interface       %u, alternate %u, %02x/%02x/%02x  %s\n"),
           i.IfNummer, i.IfAlternative, i.IfKlasse, i.IfUnter,
           i.IfProtokoll, klasse(i.IfKlasse));
    printf(TX("  Bus         Adresse %u, Buchse %u, Tiefe %u, %s\n", "  Bus         address %u, port %u, depth %u, %s\n"),
           i.Adresse, i.Anschluss, i.Tiefe, geschw(i.Geschwindigkeit));

    printf(TX("\n  Endpunkte (%u)\n", "\n  Endpoints (%u)\n"), i.AnzahlEp);

    for (k = 0; k < i.AnzahlEp; k += 1) {

        static const char *art_de[] = { "Steuer", "isochron", "Bulk", "Interrupt" };
        static const char *art_en[] = { "Control", "Isochr.", "Bulk", "Interrupt" };
        const char **art = sprache_en() ? art_en : art_de;
        NTUG_ENDPUNKT     *p = &i.Ep[k];

        printf(TX("    %02x  %-3s %-9s  %4u Byte  Intervall %u\n", "    %02x  %-3s %-9s  %4u bytes interval %u\n"),
               p->Adresse, (p->Adresse & 0x80) ? "IN" : "OUT",
               art[p->Art & 3], p->MaxPaket, p->Intervall);
    }

    /*  Den vollstaendigen Konfigurationsdeskriptor roh dazu.  Aus ihm
     *  liest ein Treiber alles, was INFO zusammenfasst -- und alles, was
     *  es nicht tut, etwa die Klassendeskriptoren eines Druckers.  */

    memset(&q, 0, sizeof(q));
    q.Typ    = 2;
    q.Laenge = 1024;
    e = rufe(h, IOCTL_NTUG_DESKRIPTOR, &q, sizeof(q));

    if (e != 0 && e->Fehler == 0) {
        printf(TX("\n  Konfigurationsdeskriptor (%lu Byte)\n", "\n  Configuration descriptor (%lu bytes)\n"), e->Laenge);
        hexzeilen((unsigned char *)(e + 1), e->Laenge);
    } else if (e != 0) {
        printf(TX("\n  Konfigurationsdeskriptor: USB-Fehler %ld\n", "\n  Configuration descriptor: USB error %ld\n"), e->Fehler);
    }

    printf("\n");
}

static void
hid (HANDLE h)
{
    NTUG_DESK      q;
    NTUG_ERGEBNIS *e;

    memset(&q, 0, sizeof(q));
    q.Typ    = 0x22;              /* HID-Bericht */
    q.Laenge = 4096;
    e = rufe(h, IOCTL_NTUG_DESKRIPTOR, &q, sizeof(q));

    if (e == 0) {
        return;
    }

    if (e->Fehler != 0) {
        printf(TX("\n  HID-Berichtsdeskriptor: USB-Fehler %ld\n"
               "  (Ist das ueberhaupt eine HID-Schnittstelle?)\n\n", "\n  HID report descriptor: USB error %ld\n  (Is this a HID interface at all?)\n\n"),
               e->Fehler);
        return;
    }

    printf(TX("\n  HID-Berichtsdeskriptor (%lu Byte)\n"
           "  Hier steht, welches Bit welcher Knopf und welche Achse ist.\n"
           "  Ein Joysticktreiber liest ihn einmal und deutet danach jeden\n"
           "  Bericht von LESEN.\n\n", "\n  HID report descriptor (%lu bytes)\n  It says which bit is which button and which axis.\n  A joystick driver reads it once and then interprets every\n  report from LESEN (read).\n\n"), e->Laenge);
    hexzeilen((unsigned char *)(e + 1), e->Laenge);
    printf("\n");
}

static void
lesen (HANDLE h, unsigned char ep, int anzahl)
{
    int k;

    printf(TX("\n  Lese %d Berichte von Endpunkt %02x (je bis 2 s).\n\n", "\n  Reading %d reports from endpoint %02x (up to 2 s each).\n\n"),
           anzahl, ep);

    for (k = 0; k < anzahl; k += 1) {

        NTUG_DATEN     q;
        NTUG_ERGEBNIS *e;

        memset(&q, 0, sizeof(q));
        q.Endpunkt  = ep;
        q.Laenge    = 64;
        q.Zeitlimit = 2000;

        e = rufe(h, IOCTL_NTUG_LESEN, &q, sizeof(q));

        if (e == 0) {
            return;
        }

        if (e->Fehler == NTUG_FEHLER_ZEIT) {
            printf(TX("  [%2d] nichts -- Zeitlimit\n", "  [%2d] nothing -- timeout\n"), k);
            continue;
        }

        if (e->Fehler == NTUG_FEHLER_WEG) {
            printf(TX("  [%2d] Geraet abgezogen\n", "  [%2d] device unplugged\n"), k);
            return;
        }

        if (e->Fehler != 0 && e->Fehler != NTUG_FEHLER_KURZ) {
            printf(TX("  [%2d] USB-Fehler %ld\n", "  [%2d] USB error %ld\n"), k, e->Fehler);
            continue;
        }

        {
            unsigned long i;
            unsigned char *p = (unsigned char *)(e + 1);

            /*  Den rohen Fehlerwert immer mit ausgeben.  Die erste Fassung
             *  tat es nicht -- und hielt mit falschen Konstanten eine
             *  Zeitueberschreitung fuer ein Kurzpaket, ohne dass man es
             *  sehen konnte.  */

            printf(TX("  [%2d] %2lu Byte (usb %ld): ", "  [%2d] %2lu bytes (usb %ld): "), k, e->Laenge, e->Fehler);

            for (i = 0; i < e->Laenge && i < 32; i += 1) {
                printf("%02x ", p[i]);
            }

            printf("\n");
        }
    }

    printf("\n");
}

static void
steuer (HANDLE h, int argc, char **argv, int ab)
{
    static struct {
        NTUG_STEUER   s;
        unsigned char d[512];
    } q;
    NTUG_ERGEBNIS *e;
    unsigned long  n = 0;

    if (argc < ab + 5) {
        printf(TX("  usbgeraet N steuer RT RQ WV WI WL [-x bytes]  (alles hex)\n", "  usbgeraet N steuer RT RQ WV WI WL [-x bytes]  (all hex)\n"));
        return;
    }

    memset(&q, 0, sizeof(q));
    q.s.bmRequestType = (unsigned char)hex(argv[ab + 0]);
    q.s.bRequest      = (unsigned char)hex(argv[ab + 1]);
    q.s.wValue        = (unsigned short)hex(argv[ab + 2]);
    q.s.wIndex        = (unsigned short)hex(argv[ab + 3]);
    q.s.wLength       = (unsigned short)hex(argv[ab + 4]);

    /*  OUT mit Nutzdaten:  ... WL -x 00 08  -- die Bytes folgen hex.  */

    if (argc > ab + 6 && strcmp(argv[ab + 5], "-x") == 0) {
        int k;
        for (k = ab + 6; k < argc && n < sizeof(q.d); k += 1) {
            q.d[n++] = (unsigned char)hex(argv[k]);
        }
    }

    if ((q.s.bmRequestType & 0x80) == 0 && q.s.wLength != n) {
        printf(TX("  OUT: wLength %u, aber %lu Datenbytes (-x) angegeben.\n", "  OUT: wLength %u, but %lu data bytes (-x) given.\n"),
               q.s.wLength, n);
        return;
    }

    /*  IN mit uebergrossem wLength wuerde den Treiber ueber den Puffer hinaus
     *  lesen lassen -- auf die Puffergroesse begrenzen.  */
    if ((q.s.bmRequestType & 0x80) != 0 && q.s.wLength > sizeof(q.d)) {
        printf(TX("  IN: wLength %u ist zu gross (hoechstens %u).\n", "  IN: wLength %u is too large (at most %u).\n"),
               q.s.wLength, (unsigned)sizeof(q.d));
        return;
    }

    e = rufe(h, IOCTL_NTUG_STEUER, &q, sizeof(q.s) + n);

    if (e != 0) {
        printf(TX("\n  USB-Fehler %ld, %lu Byte\n", "\n  USB error %ld, %lu bytes\n"), e->Fehler, e->Laenge);
        hexzeilen((unsigned char *)(e + 1), e->Laenge);
        printf("\n");
    }
}


static void
roh_schreiben (HANDLE h, unsigned char ep, int argc, char **argv, int ab)
{
    static char    q[sizeof(NTUG_DATEN) + 512];
    NTUG_DATEN    *d = (NTUG_DATEN *)q;
    NTUG_ERGEBNIS *e;
    unsigned long  n = 0;
    int            k;

    memset(q, 0, sizeof(NTUG_DATEN));

    for (k = ab; k < argc && n < 512; k += 1) {
        q[sizeof(NTUG_DATEN) + n] = (char)hex(argv[k]);
        n += 1;
    }

    d->Endpunkt  = ep;
    d->Laenge    = n;
    d->Zeitlimit = 2000;

    e = rufe(h, IOCTL_NTUG_SCHREIBEN, q, sizeof(NTUG_DATEN) + n);

    if (e != 0) {
        printf(TX("\n  %lu Byte an Endpunkt %02x geschrieben (usb %ld)\n\n", "\n  %lu bytes written to endpoint %02x (usb %ld)\n\n"),
               e->Laenge, ep, e->Fehler);
    }
}

static void
schreiben (HANDLE h, unsigned char ep, const char *text)
{
    static char    q[sizeof(NTUG_DATEN) + 512];
    NTUG_DATEN    *d = (NTUG_DATEN *)q;
    NTUG_ERGEBNIS *e;
    unsigned long  n = strlen(text);

    if (n > 510) {
        n = 510;
    }

    memset(q, 0, sizeof(NTUG_DATEN));
    d->Endpunkt  = ep;
    d->Laenge    = n + 2;
    d->Zeitlimit = 2000;
    memcpy(q + sizeof(NTUG_DATEN), text, n);
    q[sizeof(NTUG_DATEN) + n]     = '\r';
    q[sizeof(NTUG_DATEN) + n + 1] = '\n';

    e = rufe(h, IOCTL_NTUG_SCHREIBEN, q, sizeof(NTUG_DATEN) + n + 2);

    if (e != 0) {
        printf(TX("\n  %lu Byte an Endpunkt %02x geschrieben (usb %ld)\n\n", "\n  %lu bytes written to endpoint %02x (usb %ld)\n\n"),
               e->Laenge, ep, e->Fehler);
    }
}


static void
iso (HANDLE h, unsigned char ep, unsigned long n, unsigned long l)
{
    static char       q[sizeof(NTUG_ISO) + NTUG_MAX_ISO_RAHMEN * 4 + 65536];
    NTUG_ISO         *iq = (NTUG_ISO *)q;
    unsigned long    *lg = (unsigned long *)(q + sizeof(NTUG_ISO));
    unsigned char    *d  = (unsigned char *)(lg + n);
    NTUG_ERGEBNIS    *e;
    NTUG_ISO_ANTWORT *a;
    unsigned long    *ist;
    unsigned long     k, i, einlen = sizeof(NTUG_ISO);
    int               lesen = (ep & 0x80) != 0;

    if (n == 0 || n > NTUG_MAX_ISO_RAHMEN) {
        printf(TX("  1 bis %d Rahmen\n", "  1 to %d frames\n"), NTUG_MAX_ISO_RAHMEN);
        return;
    }

    memset(iq, 0, sizeof(*iq));
    iq->Endpunkt  = ep;
    iq->Rahmen    = n;
    iq->Zeitlimit = 2000;

    if (!lesen) {

        /*  Pruefmuster: 16-Bit-Werte, Wert = 0x1000 * (Rahmen & 7) + Stelle.
         *  Auf dem Wirt laesst sich jeder Rahmen daran wiedererkennen.  */

        for (k = 0; k < n; k += 1) {
            lg[k] = l;
            for (i = 0; i + 1 < l; i += 2) {
                unsigned short w = (unsigned short)(0x1000 * (k & 7) + i / 2);
                d[k * l + i]     = (unsigned char)(w & 0xFF);
                d[k * l + i + 1] = (unsigned char)(w >> 8);
            }
        }

        einlen += n * 4 + n * l;
    }

    e = rufe(h, IOCTL_NTUG_ISO, q, einlen);

    if (e == 0) {
        return;
    }

    a   = (NTUG_ISO_ANTWORT *)(e + 1);
    ist = (unsigned long *)(a + 1);

    printf(TX("\n  isochron %s, Endpunkt %02x: %lu Rahmen, Schrittweite %lu, "
           "%lu Byte gesamt (usb %ld)\n", "\n  isochronous %s, endpoint %02x: %lu frames, step %lu, %lu bytes total (usb %ld)\n"),
           lesen ? "IN" : "OUT", ep, a->Rahmen, a->RahmenLaenge,
           e->Laenge, e->Fehler);

    if (a->Geschaetzt) {
        printf(TX("  (Laengen GESCHAETZT: OHCI meldet bei OUT normgemaess 0)\n", "  (lengths ESTIMATED: OHCI reports 0 for OUT as per the spec)\n"));
    }

    printf(TX("  Laengen je Rahmen:", "  lengths per frame:"));

    for (k = 0; k < a->Rahmen && k < 32; k += 1) {
        printf(" %lu", ist[k]);
    }

    printf("%s\n\n", (a->Rahmen > 32) ? " ..." : "");
}


/* ==================================================================== *
 *  Lesetest ueber Bulk-Only
 *
 *  Kein Speichertreiber -- ein Messinstrument fuer den Bulk-Pfad.  Liest
 *  mit SCSI READ(10) in Bloecken zu 64 kB, prueft jeden Sektor gegen das
 *  Muster des Pruefsticks (Sektornummer vorn, Nummer XOR A5A5A5A5 dahinter)
 *  und misst die Zeit.  Die Statusphase wird bei Zeitlimit einmal
 *  wiederholt, wie die Bulk-Only-Norm es vorsieht.
 * ==================================================================== */

static int
bot_befehl (HANDLE h, unsigned char aus, unsigned char ein, unsigned long tag,
            unsigned long lba, unsigned long bloecke, unsigned char *ziel,
            unsigned long *gelesen)
{
    static char    q[sizeof(NTUG_DATEN) + 31];
    NTUG_DATEN    *d = (NTUG_DATEN *)q;
    unsigned char *c = (unsigned char *)(q + sizeof(NTUG_DATEN));
    NTUG_ERGEBNIS *e;
    unsigned long  laenge = bloecke * 512, rest, k;

    memset(q, 0, sizeof(q));
    d->Endpunkt  = aus;
    d->Laenge    = 31;
    d->Zeitlimit = 3000;

    c[0] = 'U'; c[1] = 'S'; c[2] = 'B'; c[3] = 'C';
    c[4] = (unsigned char)tag; c[5] = (unsigned char)(tag >> 8);
    c[6] = (unsigned char)(tag >> 16); c[7] = (unsigned char)(tag >> 24);
    c[8] = (unsigned char)laenge; c[9] = (unsigned char)(laenge >> 8);
    c[10] = (unsigned char)(laenge >> 16); c[11] = (unsigned char)(laenge >> 24);
    c[12] = 0x80; c[13] = 0; c[14] = 10;
    c[15] = 0x28;                               /* READ(10) */
    c[17] = (unsigned char)(lba >> 24); c[18] = (unsigned char)(lba >> 16);
    c[19] = (unsigned char)(lba >> 8);  c[20] = (unsigned char)lba;
    c[22] = (unsigned char)(bloecke >> 8); c[23] = (unsigned char)bloecke;

    e = rufe(h, IOCTL_NTUG_SCHREIBEN, q, sizeof(q));
    if (e == 0 || e->Fehler != 0) {
        printf(TX("  CBW bei LBA %lu: usb %ld\n", "  CBW at LBA %lu: usb %ld\n"), lba, e ? e->Fehler : -1L);
        return 0;
    }

    /*  Datenphase -- bei 64 kB ein Aufruf, aber vorsichtshalber in einer
     *  Schleife, falls das Geraet kuerzer liefert.  */

    *gelesen = 0;
    rest = laenge;

    while (rest != 0) {
        NTUG_DATEN r;

        memset(&r, 0, sizeof(r));
        r.Endpunkt  = ein;
        r.Laenge    = rest;
        r.Zeitlimit = 3000;

        e = rufe(h, IOCTL_NTUG_LESEN, &r, sizeof(r));
        if (e == 0 || (e->Fehler != 0 && e->Fehler != NTUG_FEHLER_KURZ) ||
            e->Laenge == 0) {
            printf(TX("  Daten bei LBA %lu: usb %ld, %lu Byte\n", "  data at LBA %lu: usb %ld, %lu bytes\n"), lba,
                   e ? e->Fehler : -1L, e ? e->Laenge : 0);
            return 0;
        }

        memcpy(ziel + *gelesen, e + 1, e->Laenge);
        *gelesen += e->Laenge;
        rest     -= e->Laenge;
    }

    /*  Statusphase, bei Zeitlimit ein zweiter Versuch.  */

    for (k = 0; k < 2; k += 1) {
        NTUG_DATEN r;

        memset(&r, 0, sizeof(r));
        r.Endpunkt  = ein;
        r.Laenge    = 13;
        r.Zeitlimit = 2000;

        e = rufe(h, IOCTL_NTUG_LESEN, &r, sizeof(r));
        if (e != 0 && e->Fehler == 0 && e->Laenge == 13) {
            unsigned char *w = (unsigned char *)(e + 1);
            if (w[0] != 'U' || w[1] != 'S' || w[2] != 'B' || w[3] != 'S' ||
                w[12] != 0) {
                printf(TX("  CSW bei LBA %lu: Status %u\n", "  CSW at LBA %lu: status %u\n"), lba, w[12]);
                return 0;
            }
            return 1;
        }
        if (e == 0 || e->Fehler != NTUG_FEHLER_ZEIT) {
            break;
        }
    }

    printf(TX("  CSW bei LBA %lu fehlt (usb %ld)\n", "  CSW at LBA %lu missing (usb %ld)\n"), lba, e ? e->Fehler : -1L);
    return 0;
}

static void
lesetest (HANDLE h, unsigned long mb)
{
    NTUG_INFO      i;
    unsigned char  ein = 0, aus = 0;
    unsigned long  k, lba, bloecke = 128, gesamt, fehler = 0, t0, t1, ms;
    static unsigned char puffer[65536];

    if (!info_holen(h, &i) || i.IfKlasse != 0x08 || i.IfProtokoll != 0x50) {
        printf(TX("  Kein Massenspeicher mit Bulk-Only (08/xx/50).\n", "  No bulk-only mass storage device (08/xx/50).\n"));
        return;
    }

    for (k = 0; k < i.AnzahlEp; k += 1) {
        if (i.Ep[k].Art == 2) {
            if (i.Ep[k].Adresse & 0x80) ein = i.Ep[k].Adresse;
            else                        aus = i.Ep[k].Adresse;
        }
    }

    gesamt = mb * 2048;                 /* Sektoren */

    printf(TX("\n  Lesetest: %lu MB ueber Bulk-Only, Endpunkte %02x/%02x, %s\n", "\n  Read test: %lu MB via bulk-only, endpoints %02x/%02x, %s\n"),
           mb, aus, ein, geschw(i.Geschwindigkeit));

    t0 = GetTickCount();

    for (lba = 0; lba < gesamt; lba += bloecke) {

        unsigned long gelesen = 0, s;

        if (!bot_befehl(h, aus, ein, lba + 1, lba, bloecke, puffer, &gelesen)) {
            printf(TX("  abgebrochen bei LBA %lu\n", "  aborted at LBA %lu\n"), lba);
            return;
        }

        for (s = 0; s < gelesen / 512; s += 1) {
            unsigned char *p = puffer + s * 512;
            unsigned long  soll = lba + s;
            unsigned long  ist  = p[0] | (p[1] << 8) | (p[2] << 16) |
                                  ((unsigned long)p[3] << 24);
            unsigned long  x    = p[10] | (p[11] << 8) | (p[12] << 16) |
                                  ((unsigned long)p[13] << 24);

            if (ist != soll || x != (soll ^ 0xA5A5A5A5ul) ||
                p[4] != 'N' || p[9] != 'B') {
                if (fehler < 5) {
                    printf(TX("  Sektor %lu: traegt %lu\n", "  sector %lu: contains %lu\n"), soll, ist);
                }
                fehler += 1;
            }
        }
    }

    t1 = GetTickCount();
    ms = (t1 - t0) ? (t1 - t0) : 1;

    printf(TX("  %lu Sektoren gelesen in %lu ms  =  %lu kB/s\n", "  %lu sectors read in %lu ms  =  %lu kB/s\n"), gesamt, ms,
           (gesamt / 2) * 1000 / ms);
    printf(TX("  falsche Sektoren: %lu%s\n\n", "  wrong sectors: %lu%s\n\n"), fehler,
           fehler ? "" : TX("   -- jeder Sektor traegt seine Nummer", "   -- every sector contains its number"));
}


/* ==================================================================== *
 *  Auswerfen -- der Ablauf steht in auswurf.c (gemeinsam mit USBTASTEN).
 *  Der Treiber bestaetigt erst, wenn alle Lese- und Schreibauftraege
 *  fertig sind; USBTASTEN zeigt dann zusaetzlich ein Fenster.
 * ==================================================================== */

static void
auswurf_zeile (const char *t)
{
    printf("  %s\n", t);
}

static int
auswerfen (const char *lw)
{
    char m[400];
    int  r;

    if (lw[0] == '\0' || lw[1] != ':') {
        printf("  usbgeraet auswerfen X:\n");
        return 1;
    }
    printf("\n");
    r = usb_auswerfen(lw[0], m, sizeof(m), auswurf_zeile);
    if (r != AUSWURF_OK) {
        printf("\n  %s\n\n", m);
        return 1;
    }
    printf(TX("\n  %c: kann jetzt herausgezogen werden -- alles geschrieben, Dateisystem\n"
           "  abgemeldet, keine Lese- und Schreibauftraege mehr.\n\n", "\n  %c: can now be unplugged -- everything written, file system\n  dismounted, no more read or write requests.\n\n"), lw[0]);
    return 0;
}


/* ==================================================================== */

int
usbg_main (int argc, char **argv)
{
    HANDLE h;
    int    n;

    printf(TX("\nusbgeraet -- bereitgestellte USB-Geraete\n", "\nusbgeraet -- USB devices provided by the driver\n"));

    if (argc < 2) {
        liste();
        return 0;
    }

    if (strcmp(argv[1], "auswerfen") == 0) {
        return auswerfen((argc > 2) ? argv[2] : "");
    }

    {
        const char *z = argv[1];
        int         gueltig = (z[0] != '\0');
        for (; *z != '\0'; z += 1) {
            if (*z < '0' || *z > '9') { gueltig = 0; break; }
        }
        n = atoi(argv[1]);
        if (!gueltig || n < 0 || n > 255) {
            printf(TX("\n  Ungueltige Geraetenummer: %s\n\n", "\n  Invalid device number: %s\n\n"), argv[1]);
            return 1;
        }
    }
    h = oeffnen(n);

    if (h == INVALID_HANDLE_VALUE) {
        printf(TX("\n  \\\\.\\UsbDev%d gibt es nicht.\n\n", "\n  \\\\.\\UsbDev%d does not exist.\n\n"), n);
        return 1;
    }

    if (argc < 3) {
        ausfuehrlich(h);
    } else if (strcmp(argv[2], "hid") == 0) {
        hid(h);
    } else if (strcmp(argv[2], "lesen") == 0 && argc > 3) {
        lesen(h, (unsigned char)hex(argv[3]),
              (int)zahl_bis((argc > 4) ? argv[4] : "10", 10, 100000, 0));
    } else if (strcmp(argv[2], "schreiben") == 0 && argc > 5 &&
               strcmp(argv[4], "-x") == 0) {

        roh_schreiben(h, (unsigned char)hex(argv[3]), argc, argv, 5);

    } else if (strcmp(argv[2], "schreiben") == 0 && argc > 4) {

        /*  Alles ab argv[4] wieder zu einem Text zusammensetzen -- die
         *  Befehlszeile hat ihn an den Leerzeichen zerlegt.  */

        static char t[512];
        int         k;

        t[0] = '\0';

        for (k = 4; k < argc; k += 1) {
            if (k > 4 && strlen(t) + 1 < sizeof(t)) {
                strcpy(t + strlen(t), " ");
            }
            if (strlen(t) + strlen(argv[k]) < sizeof(t)) {
                strcpy(t + strlen(t), argv[k]);
            }
        }

        schreiben(h, (unsigned char)hex(argv[3]), t);

    } else if (strcmp(argv[2], "alt") == 0 && argc > 3) {

        unsigned char  alt = (unsigned char)atoi(argv[3]);
        NTUG_ERGEBNIS *e   = rufe(h, IOCTL_NTUG_ALTERNATIVE, &alt, 1);

        if (e != 0) {
            printf(TX("\n  Alternative %u gewaehlt (usb %ld)\n\n", "\n  alternate setting %u selected (usb %ld)\n\n"), alt, e->Fehler);
        }

    } else if (strcmp(argv[2], "iso") == 0 && argc > 4) {

        iso(h, (unsigned char)hex(argv[3]),
            zahl_bis(argv[4], 0, 100000, 0),
            (argc > 5) ? zahl_bis(argv[5], 0, NTUG_MAX_DATEN, 0) : 0);

    } else if (strcmp(argv[2], "lesetest") == 0) {

        lesetest(h, (argc > 3) ? zahl_bis(argv[3], 16, 100000, 0) : 16);

    } else if (strcmp(argv[2], "stall") == 0 && argc > 3) {

        unsigned char  ep = (unsigned char)hex(argv[3]);
        NTUG_ERGEBNIS *e  = rufe(h, IOCTL_NTUG_STALL_WEG, &ep, 1);

        if (e != 0) {
            printf(TX("\n  Sperre an Endpunkt %02x aufgehoben (usb %ld)\n\n", "\n  stall on endpoint %02x cleared (usb %ld)\n\n"),
                   ep, e->Fehler);
        }

    } else if (strcmp(argv[2], "steuer") == 0) {
        steuer(h, argc, argv, 3);
    } else {
        printf(TX("  unbekannt: %s\n", "  unknown: %s\n"), argv[2]);
    }

    CloseHandle(h);
    return 0;
}
