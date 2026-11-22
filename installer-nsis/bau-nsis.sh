#!/bin/sh
# bau-nsis.sh -- NSIS-Installer bauen.  Braucht makensis (NSIS 3).
#   FASSUNG=2026.11.22.74 sh installer-nsis/bau-nsis.sh
# Erwartet die fuenf Treiber in bin/$FASSUNG und die Werkzeuge in
# installer-mit-werkzeugen.
cd "$(dirname "$0")" || exit 1
FASSUNG=${FASSUNG:-2026.11.22.74}
# Treiber, die seit der letzten Treiberfassung unveraendert sind, bleiben
# in ihrem Ordner (.72 bis .74 aendern nur die Werkzeuge).
TREIBERFASSUNG=${TREIBERFASSUNG:-2026.11.19.71}
makensis -V2 -INPUTCHARSET CP1252 -DFASSUNG=$FASSUNG \
  "-DTREIBER=..\\bin\\$TREIBERFASSUNG" usbnt.nsi
