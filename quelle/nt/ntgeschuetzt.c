/*
 *  ntgeschuetzt.c -- eine Funktion unter einem Ausnahmerahmen aufrufen,
 *  ohne __try.
 *
 *  Wofuer: Wer Speicher eines Programms anfasst (MmProbeAndLockPages auf
 *  einen Zeiger aus einer Anfrage, z. B. IOCTL_SCSI_PASS_THROUGH_DIRECT),
 *  muss mit einer Ausnahme rechnen -- ein ungueltiger Zeiger loest
 *  STATUS_ACCESS_VIOLATION aus, und ohne Rahmen endet das im Bugcheck
 *  KMODE_EXCEPTION_NOT_HANDLED.  Normal faengt man das mit __try/__except.
 *  Das geht hier nicht: clang-cl erzeugt dafuer Verweise auf
 *  _except_handler3, und den exportiert der Kern von NT 4.0 nicht (nur
 *  _except_handler2).
 *
 *  Darum ein Rahmen von Hand, wie ihn das Betriebssystem auf x86 erwartet
 *  (EXCEPTION_REGISTRATION in der Kette ab fs:[0], auf dem Stapel):
 *
 *      ntu_geschuetzt(f, arg)
 *          sichert ebp/ebx/esi/edi, haengt den Rahmen ein, ruft f(arg),
 *          haengt den Rahmen aus und gibt 0 zurueck.
 *      Ausnahmebehandler (ntu_geschuetzt_haken_roh)
 *          wickelt die Rahmen darueber ab (_global_unwind2), setzt im CONTEXT Esp auf den Rahmen, Ebp auf den gesicherten
 *          Wert und Eip auf die Rueckfallstelle -- dort wird der Rahmen
 *          ausgehaengt und 1 zurueckgegeben.  Beim Abwickeln (Flags 2/4)
 *          nichts tun.
 *
 *  Stapel nach dem Einhaengen (ebp = Rahmenzeiger von ntu_geschuetzt):
 *      ebp+12  arg
 *      ebp+8   f
 *      ebp+4   Ruecksprung
 *      ebp     altes ebp
 *      ebp-4   ebx
 *      ebp-8   esi
 *      ebp-12  edi
 *      ebp-16  Handler      \  EXCEPTION_REGISTRATION
 *      ebp-20  Next         /  = esp = fs:[0]
 *
 *  CONTEXT (x86): Ebp 0xB4, Eip 0xB8, Esp 0xC4.
 *  EXCEPTION_RECORD: ExceptionFlags +4 (EXCEPTION_UNWINDING 2,
 *  EXCEPTION_EXIT_UNWIND 4).
 *
 *  Nur fuer Aufrufe bei IRQL <= APC_LEVEL im Zusammenhang des Aufrufers
 *  (Ausnahmen bei DISPATCH_LEVEL und darueber faengt kein Rahmen).
 */

#include <ntddk.h>
#include <nt/ntgeschuetzt.h>

/*  Kern-Export (NT 4.0: ja), cdecl: wickelt alle Rahmen oberhalb von
 *  'rahmen' ab (ruft deren Behandler mit EXCEPTION_UNWINDING) -- so wie es
 *  _except_handler3 vor dem Sprung in einen __except-Block tut.  */
/* (im Assembler unten als __global_unwind2 aufgerufen) */

/*  Als Assembler auf Dateiebene: in einem MS-__asm-Block kann clang-cl die
 *  Adresse einer lokalen Sprungmarke nicht als Verschiebung ablegen
 *  ("unsupported relocation type").  Name mit stdcall-Schmuck:
 *  _ntu_geschuetzt@8.  */
__asm__ (
    ".text\n"
    ".globl _ntu_geschuetzt@8\n"
    "_ntu_geschuetzt@8:\n"
    "    pushl   %ebp\n"
    "    movl    %esp, %ebp\n"
    "    pushl   %ebx\n"
    "    pushl   %esi\n"
    "    pushl   %edi\n"
    "    pushl   $_ntu_geschuetzt_haken\n"        /* EXCEPTION_REGISTRATION.Handler */
    "    pushl   %fs:0\n"                          /* .Next */
    "    movl    %esp, %fs:0\n"
    "    pushl   12(%ebp)\n"                       /* arg */
    "    calll   *8(%ebp)\n"                       /* f(arg), stdcall */
    "    xorl    %eax, %eax\n"
    "    jmp     _ntu_geschuetzt_raus\n"
    "_ntu_geschuetzt_rueckfall:\n"
    "    movl    $1, %eax\n"
    "_ntu_geschuetzt_raus:\n"
    "    leal    -20(%ebp), %esp\n"
    "    popl    %fs:0\n"                          /* Rahmen aushaengen */
    "    addl    $4, %esp\n"
    "    popl    %edi\n"
    "    popl    %esi\n"
    "    popl    %ebx\n"
    "    popl    %ebp\n"
    "    retl    $8\n"
    /*  Behandler, cdecl: 4(%esp) ExceptionRecord, 8(%esp) EstablisherFrame,
     *  12(%esp) ContextRecord, 16(%esp) DispatcherContext.  */
    "_ntu_geschuetzt_haken:\n"
    "    movl    4(%esp), %eax\n"
    "    testl   $6, 4(%eax)\n"                    /* Abwickeln: nichts tun */
    "    jnz     _ntu_geschuetzt_weiter\n"
    "    pushl   8(%esp)\n"
    "    calll   __global_unwind2\n"               /* Rahmen darueber abwickeln */
    "    addl    $4, %esp\n"
    "    movl    8(%esp), %ecx\n"
    "    movl    12(%esp), %edx\n"
    "    movl    %ecx, 0xC4(%edx)\n"               /* Context.Esp = Rahmen */
    "    leal    20(%ecx), %eax\n"
    "    movl    %eax, 0xB4(%edx)\n"               /* Context.Ebp */
    "    movl    $_ntu_geschuetzt_rueckfall, 0xB8(%edx)\n"   /* Context.Eip */
    "    xorl    %eax, %eax\n"                     /* ExceptionContinueExecution */
    "    retl\n"
    "_ntu_geschuetzt_weiter:\n"
    "    movl    $1, %eax\n"                       /* ExceptionContinueSearch */
    "    retl\n"
);
