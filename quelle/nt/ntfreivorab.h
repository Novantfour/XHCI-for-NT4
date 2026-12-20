/*
 *  ntfreivorab.h -- wird beim Bau ohne DDK (bau-frei.sh) VOR allen anderen
 *  Koepfen eingebunden (-FI).
 *
 *  Neuere mingw-w64-Koepfe (z. B. aus ziglang 0.15) definieren
 *  InterlockedBitTestAndSet/-Reset ZWEIMAL: in psdk_inc/intrin-impl.h als
 *  extern __inline__ __gnu_inline__ und in ddk/wdm.h als static __inline__.
 *  clang-cl im MSVC-Modus erzeugt aus der ersten Fassung dann in jeder
 *  Objektdatei eine starke Definition (_InterlockedBitTestAndSet@8 in
 *  ehci.obj und ehci_pci.obj) -- lld-link bricht mit "duplicate symbol" ab.
 *  intrin-impl.h ueberspringt eine Funktion, deren __INTRINSIC_DEFINED_-
 *  Makro schon steht; dann gilt nur die static-Fassung aus wdm.h.
 */
#ifndef NTFREIVORAB_H
#define NTFREIVORAB_H
#define __INTRINSIC_DEFINED_InterlockedBitTestAndSet
#define __INTRINSIC_DEFINED_InterlockedBitTestAndReset
#endif
