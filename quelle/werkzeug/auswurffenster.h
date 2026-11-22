/*
 *  auswurffenster.h -- Wartanzeige beim sicheren Entfernen (USBTASTEN).
 *
 *  Zeigt die Schritte mit Drehkreis und Laufbalken, wartet ohne
 *  Zeitgrenze, solange ein Programm das Laufwerk noch benutzt, und
 *  meldet erst "kann herausgezogen werden", wenn der Treiber den Auswurf
 *  bestaetigt hat (alle Lese- und Schreibauftraege fertig).
 */

#ifndef AUSWURFFENSTER_H
#define AUSWURFFENSTER_H

#include <windows.h>

/*  Im Faden der Nachrichtenschleife aufrufen.  Laeuft fuer lw schon ein
 *  Fenster, kommt es nach vorn.  */
void auswurf_fenster_oeffnen (HINSTANCE inst, char lw);

/*  Aus jedem Faden: Treibermeldung "ausgeworfen" fuer lw.  1, wenn ein
 *  Wartfenster sie uebernimmt (dann keine eigene Meldung zeigen).  */
int  auswurf_fenster_treiber (char lw, const char *name, int warn);

/*  Zahl offener Wartfenster (fuer das blinkende Symbol).  */
int  auswurf_fenster_laufend (void);

/*  In der Nachrichtenschleife vor TranslateMessage: Esc/Eingabe.  */
int  auswurf_fenster_nachricht (MSG *m);

#endif
