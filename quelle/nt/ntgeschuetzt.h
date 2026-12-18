/*
 *  ntgeschuetzt.h -- Aufruf unter einem Ausnahmerahmen ohne __try
 *  (siehe ntgeschuetzt.c).
 */
#ifndef NT_NTGESCHUETZT_H
#define NT_NTGESCHUETZT_H

typedef void (__stdcall *ntu_geschuetzt_fn)(void *arg);

/*  Ruft f(arg).  0 = ohne Ausnahme zurueckgekehrt, 1 = eine Ausnahme
 *  (z. B. STATUS_ACCESS_VIOLATION aus MmProbeAndLockPages) wurde gefangen;
 *  f ist dann an der Stelle der Ausnahme abgebrochen.  */
int __stdcall ntu_geschuetzt (ntu_geschuetzt_fn f, void *arg);

#endif
