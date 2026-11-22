/*
 *  auswurf.h -- USB-Laufwerk sicher entfernen.
 *  Gemeinsam fuer USBTASTEN.EXE (Menue im Infobereich) und usbgeraet
 *  ("usbgeraet auswerfen X:").  Ohne C-Laufzeit.
 */

#ifndef AUSWURF_H
#define AUSWURF_H

#define AUSWURF_OK        0   /* sicher entfernt; der Treiber meldet es an USBTASTEN */
#define AUSWURF_OFFEN     1   /* noch eine Datei offen, nichts ausgeworfen */
#define AUSWURF_FEHLER    2   /* Oeffnen/Abloesen/Auswerfen gescheitert */
#define AUSWURF_ABGEBROCHEN 3 /* Warten auf Freigabe vom Benutzer abgebrochen */
#define AUSWURF_ABGEZOGEN 4   /* waehrend des Wartens herausgezogen */

/*  Schritte fuer die Wartanzeige (usb_auswerfen_warten).  */
#define AUSWURF_SCHRITT_SCHREIBEN 1   /* FlushFileBuffers */
#define AUSWURF_SCHRITT_BELEGT    2   /* Sperren: warten, bis nichts mehr offen ist */
#define AUSWURF_SCHRITT_ABMELDEN  3   /* FSCTL_DISMOUNT_VOLUME */
#define AUSWURF_SCHRITT_TREIBER   4   /* Treiber: laufende Auftraege abwarten, anhalten */

typedef struct auswurf_rueck {
    /*  Neuer Schritt bzw. (BELEGT) volle Sekunden des Wartens.  */
    void (*schritt)(struct auswurf_rueck *r, int schritt, int sekunden);
    /*  Ungleich 0: Warten beenden, nichts auswerfen.  */
    int  (*abbrechen)(struct auswurf_rueck *r);
} auswurf_rueck;

/*  Ist X: ein USB-Laufwerk dieses Treibers?  Dann 1 und das NT-Geraet
 *  (\Device\UsbPlatteN) in ziel.  CDs zaehlen hier nicht (die wirft der
 *  Explorer aus; die Bestaetigung kommt trotzdem).  */
int usb_laufwerk (char lw, char *ziel, int max);

/*  Ausschreiben, sperren, Dateisystem abloesen, dem Treiber den Auswurf
 *  schicken.  Der Treiber fuehrt ihn erst aus, wenn alle vorher gestellten
 *  Lese- und Schreibauftraege fertig sind, schreibt den Puffer des Sticks
 *  aus und laesst danach nichts mehr durch.  fortschritt darf 0 sein.
 *  meldung bekommt bei Fehlern den Grund.  */
int usb_auswerfen (char lw, char *meldung, int max,
                   void (*fortschritt)(const char *text));

/*  Wie usb_auswerfen, aber mit r != 0: beim Sperren wird gewartet, bis
 *  kein Programm mehr etwas auf dem Laufwerk offen hat -- ohne
 *  Zeitgrenze, bis r->abbrechen() ungleich 0 liefert oder der Stick
 *  gezogen wird.  r->schritt meldet den Fortschritt.  */
int usb_auswerfen_warten (char lw, char *meldung, int max,
                          void (*fortschritt)(const char *text),
                          auswurf_rueck *r);

#endif
