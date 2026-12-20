/*
 *  ober/ntumass.c -- USB-Massenspeicher als Laufwerk.
 *
 *  Sticks, Kartenleser, USB-Festplatten: alles, was sich als
 *  Massenspeicher mit Bulk-Only-Transport meldet (Klasse 08, Protokoll
 *  50), bekommt ein NT-Plattengeraet und einen Laufwerksbuchstaben.  Das
 *  Dateisystem -- FAT, NTFS -- bindet sich beim ersten Zugriff selbst an.
 *
 *  Warum kein SCSI-Miniport: NT 4.0 hat kein Plug and Play, und disk.sys
 *  sucht Platten nur beim Booten.  Ein nachtraeglich eingesteckter Stick
 *  wuerde erst nach einem Neustart zum Laufwerk.  Ein eigenes
 *  Plattengeraet -- nach dem Muster des RAM-Disk-Beispiels im DDK -- kann
 *  beim Einstecken entstehen und beim Abziehen verschwinden.
 *
 *  Warum nicht FreeBSDs umass: der haengt an CAM, dem SCSI-Unterbau von
 *  FreeBSD, und den gibt es hier nicht.  Bulk-Only und die paar
 *  SCSI-Befehle, die ein Stick braucht, sind ueberschaubar; die Oberkante
 *  wird neu geschrieben, der Stapel darunter bleibt unveraendert.
 *
 *  Aufbau:
 *
 *    NT-Plattengeraet  \\Device\\UsbPlatteN, \\DosDevices\\X:
 *        |  IRP_MJ_READ/WRITE -> Warteschlange
 *    Arbeitsfaden (PASSIVE_LEVEL)
 *        |  SCSI: READ(10), WRITE(10), TEST UNIT READY, ...
 *    Bulk-Only: Befehl (31 Byte) -> Daten -> Quittung (13 Byte)
 *        |  zwei gehaltene Bulk-Uebertragungen
 *    FreeBSD-USB-Stapel
 *
 *  Einheiten: ein Geraet kann mehrere LUNs haben -- ein Kombi-Kartenleser
 *  meldet je Schacht eine.  Jede Einheit bekommt ihr eigenes Medium, ihr
 *  eigenes NT-Geraet und ihren eigenen Buchstaben, auch ohne Karte, wie
 *  unter spaeteren Windows-Versionen.  Alle teilen sich den einen
 *  Bulk-Only-Kanal; USB-Speicher fuehren Befehle ohnehin nacheinander aus.
 *
 *  Kartenwechsel: im Leerlauf fragt der Faden alle zwei Sekunden jede
 *  Einheit mit TEST UNIT READY ab.  Karte weg, neu oder gewechselt ->
 *  DO_VERIFY_VOLUME; das Dateisystem prueft beim naechsten Zugriff und
 *  gibt die alte frei bzw. bindet die neue an.
 *
 *  Grenzen: nur die erste primaere Partition (oder keine
 *  Partitionstabelle), nur 512-Byte-Sektoren, hoechstens 8 Einheiten.
 *
 *  CD/DVD-Laufwerke (INQUIRY: Geraetetyp 5): eigenes NT-Geraet
 *  \\Device\\CdRomN vom Typ FILE_DEVICE_CD_ROM -- daran bindet sich
 *  CDFS --, 2048-Byte-Sektoren, keine Partitionen, nur lesen.  Dazu die
 *  CD-Steuercodes, die CDFS und Programme benutzen (Inhaltsverzeichnis,
 *  letzte Sitzung, Geometrie, Pruefen, Sperren, Auswerfen).
 *
 *  Seit 2026.12.18 auch die Wege, auf denen Programme selbst mit dem
 *  CD-Laufwerk sprechen (unter NT 4.0 sonst ueber cdrom.sys und scsiport):
 *    IOCTL_SCSI_PASS_THROUGH(_DIRECT)  SCSI-Befehl durchreichen, mit Sense
 *    IOCTL_SCSI_GET_ADDRESS            Port/Pfad/Ziel/LUN
 *    IOCTL_CDROM_RAW_READ              2352-Byte-Sektoren (READ CD)
 *    IOCTL_CDROM_READ_Q_CHANNEL        Q-Kanal (READ SUB-CHANNEL)
 *  Ohne sie meldete z. B. SecuROM 4 "Original-CD einlegen", weil keine
 *  einzige Subkanal-Abfrage das Laufwerk erreichte.  Der Pass-through ist
 *  auf CD-Laufwerke beschraenkt und laesst keine Befehle durch, die ein
 *  Medium beschreiben oder Firmware aendern (ntum_durch_erlaubt).
 *
 *  Dazu je CD-Laufwerk ein SCSI-Port-Geraet wie von scsiport:
 *  \\Device\\ScsiPortN mit \\DosDevices\\ScsiN: (N = naechste freie Nummer,
 *  ScsiPortCount wird mitgezaehlt), ein Bus, Ziel 0, LUN 0.  Programme, die
 *  CD-Laufwerke ueber die Ports suchen (IOCTL_SCSI_GET_INQUIRY_DATA, dann
 *  IOCTL_SCSI_GET_ADDRESS am Laufwerksbuchstaben), finden es dort und
 *  reichen ihre Befehle an den Port.  Das Port-Geraet hat keine eigene
 *  Warteschlange: seine Anfragen laufen in die des CD-Geraets.
 *
 *  Diagnose (2026.12.18.3): jeder Steuercode an einem Laufwerk oder Port
 *  wird mit Anzahl und letztem Status gezaehlt -- auch unbekannte --, dazu
 *  die durchgereichten SCSI-Befehlscodes und das Oeffnen der Geraete.
 *  Abfrage und Nullstellen ueber NTUM_DIAG_HOLEN / NTUM_DIAG_NULL an jedem
 *  dieser Geraete (Werkzeug pruefstand/scsi/umassdiag.c).  So laesst sich
 *  sehen, ob ein Programm das Laufwerk ueberhaupt anspricht und ob es einen
 *  Weg benutzt, den der Treiber noch nicht kennt.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/queue.h>
#include <sys/kernel.h>
#include <sys/malloc.h>
#include <sys/lock.h>
#include <sys/mutex.h>
#include <sys/condvar.h>
#include <sys/sx.h>
#include <sys/sysctl.h>
#include <sys/callout.h>
#include <sys/bus.h>
#include <sys/module.h>
#include <dev/usb/usb.h>
#include <dev/usb/usbdi.h>
#include <dev/usb/usbdi_util.h>
#include <dev/usb/usb_core.h>
#include <dev/usb/usb_endian.h>
#include <ober/ntkbdmou.h>
#include <ntdddisk.h>
#include <nt/ntgeschuetzt.h>

#define NTUM_PUFFER       65536         /* je Uebertragung */

/*  CD-Steuercodes (ntddcdrm.h des DDK), hier selbst gebildet -- die
 *  Werte sind seit NT 3.1 dieselben.  */
#define NTUM_CD(f, z)  CTL_CODE(FILE_DEVICE_CD_ROM, (f), METHOD_BUFFERED, (z))
#define NTUM_CD_READ_TOC           NTUM_CD(0x0000, FILE_READ_ACCESS)
#define NTUM_CD_GET_LAST_SESSION   NTUM_CD(0x000E, FILE_READ_ACCESS)
#define NTUM_CD_GET_DRIVE_GEOMETRY NTUM_CD(0x0013, FILE_READ_ACCESS)
#define NTUM_CD_CHECK_VERIFY       NTUM_CD(0x0200, FILE_READ_ACCESS)
#define NTUM_CD_MEDIA_REMOVAL      NTUM_CD(0x0201, FILE_READ_ACCESS)
#define NTUM_CD_EJECT_MEDIA        NTUM_CD(0x0202, FILE_READ_ACCESS)

/*  IOCTL_STORAGE_EJECT_MEDIA (ntddstor.h): CTL_CODE(0x2D, 0x0202,
 *  METHOD_BUFFERED, FILE_READ_ACCESS).  Schicken neuere Programme statt
 *  IOCTL_DISK_EJECT_MEDIA bzw. IOCTL_CDROM_EJECT_MEDIA.  */
#define NTUM_STORAGE_EJECT_MEDIA   0x002D4808

/*  Die uebrigen IOCTL_STORAGE_* aus ntddstor.h von NT 4.0 (Basis 0x2D,
 *  FILE_READ_ACCESS) -- cdrom.sys beantwortet sie wie die CD-Varianten.
 *  Wer auf "Medium da?" ein "nicht unterstuetzt" bekommt, haelt das
 *  Laufwerk fuer leer.  */
#define NTUM_STORAGE_CHECK_VERIFY      0x002D4800
#define NTUM_STORAGE_CHECK_VERIFY2     0x002D0800   /* FILE_ANY_ACCESS, spaetere DDKs */
#define NTUM_STORAGE_MEDIA_REMOVAL     0x002D4804
#define NTUM_STORAGE_LOAD_MEDIA        0x002D480C
#define NTUM_STORAGE_RESERVE           0x002D4810
#define NTUM_STORAGE_RELEASE           0x002D4814
#define NTUM_STORAGE_FIND_NEW_DEVICES  0x002D4818

/*  Meldung an USBTASTEN.EXE (ober/ntsondertasten.c, Auftragsschlange).  */
extern int ntu_helfer_melden (const char *text);
#define NTUM_CD_LOAD_MEDIA         NTUM_CD(0x0203, FILE_READ_ACCESS)
#define NTUM_CD_RESERVE            NTUM_CD(0x0204, FILE_READ_ACCESS)
#define NTUM_CD_RELEASE            NTUM_CD(0x0205, FILE_READ_ACCESS)
#define NTUM_CD_FIND_NEW_DEVICES   NTUM_CD(0x0206, FILE_READ_ACCESS)
#define NTUM_CD_TOC_GROESSE        804       /* sizeof(CDROM_TOC) */
#define NTUM_CD_READ_Q_CHANNEL     NTUM_CD(0x000B, FILE_READ_ACCESS)
#define NTUM_CD_RAW_READ           CTL_CODE(FILE_DEVICE_CD_ROM, 0x000F, METHOD_OUT_DIRECT, FILE_READ_ACCESS)
#define NTUM_CD_ROH                2352      /* RAW_SECTOR_SIZE */

/*  SCSI-Steuercodes (ntddscsi.h), seit NT 3.1 unveraendert.  */
#define NTUM_SCSI_PASS_THROUGH          0x0004D004
#define NTUM_SCSI_PASS_THROUGH_DIRECT   0x0004D014
#define NTUM_SCSI_GET_ADDRESS           0x00041018
#define NTUM_SCSI_GET_INQUIRY_DATA      0x0004100C
#define NTUM_SCSI_GET_CAPABILITIES      0x00041010
#define NTUM_SCSI_RESCAN_BUS            0x0004101C

/*  Diagnose: eigene Steuercodes (Geraetetyp 0x22 wie die anderen des
 *  Projekts, Funktion 0x8D0/0x8D1).  */
#define NTUM_DIAG_HOLEN   CTL_CODE(0x22, 0x8D0, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define NTUM_DIAG_NULL    CTL_CODE(0x22, 0x8D1, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define NTUM_DIAG_CODES   64

/*  Antwort auf NTUM_DIAG_HOLEN (fester Aufbau, 4-Byte-Felder):
 *    Fassung (1), Codes (Anzahl Eintraege), Verloren (Codes ohne Platz),
 *    Oeffnen[2] (CD-Geraet, Port), dann Codes Eintraege
 *    { Code, Wo (0 Laufwerk, 1 Port, 2 Platte), Anzahl, LetzterStatus },
 *    dann 256 Zaehler je SCSI-Befehlscode (Pass-through).  */
typedef struct ntum_diag_eintrag {
    ULONG    Code;
    ULONG    Wo;
    ULONG    Anzahl;
    NTSTATUS Letzter;
} ntum_diag_eintrag;

typedef struct ntum_diag {
    ULONG             Fassung;
    ULONG             Codes;
    ULONG             Verloren;
    ULONG             Oeffnen[2];
    ntum_diag_eintrag E[NTUM_DIAG_CODES];
    ULONG             Cdb[256];
} ntum_diag;

static ntum_diag  ntum_dg;
static KSPIN_LOCK ntum_dg_sperre;
static void ntum_dg_cdb (uint8_t op);

/*  SCSI_PASS_THROUGH bzw. SCSI_PASS_THROUGH_DIRECT (x86, je 44 Byte):
 *  gleich aufgebaut, nur steht bei _DIRECT statt DataBufferOffset ein
 *  Zeiger auf den Puffer des Programms.  */
typedef struct ntum_spt {
    USHORT Length;
    UCHAR  ScsiStatus;
    UCHAR  PathId;
    UCHAR  TargetId;
    UCHAR  Lun;
    UCHAR  CdbLength;
    UCHAR  SenseInfoLength;
    UCHAR  DataIn;                 /* 0 raus, 1 rein, 2 unbestimmt */
    ULONG  DataTransferLength;
    ULONG  TimeOutValue;
    ULONG_PTR DataBuffer;          /* _DIRECT: Zeiger, sonst Versatz */
    ULONG  SenseInfoOffset;
    UCHAR  Cdb[16];
} ntum_spt;
typedef char ntum_spt_groesse[(sizeof(ntum_spt) == 44) ? 1 : -1];

/*  Ohne Port-Geraet (Anlegen gescheitert) meldet IOCTL_SCSI_GET_ADDRESS
 *  eine Nummer weit oberhalb echter Adapter, damit nichts verwechselt wird.  */
#define NTUM_SCSI_PORT_BASIS  0x20
#define NTUM_ZEIT_BEFEHL  5000
#define NTUM_ZEIT_DATEN   20000

enum { NTUM_AUS, NTUM_EIN, NTUM_N };


/* ====================================================================
 *  Zustand
 *
 *  Wie bei den allgemeinen Geraeten zwei Lebensdauern: das softc lebt,
 *  solange der Stick steckt; das NT-Geraet, solange das Dateisystem es
 *  festhaelt.  Die Erweiterung des NT-Geraets haelt deshalb Sperre und
 *  Warteschlange selbst und zeigt nur auf das softc, solange es eines
 *  gibt.
 * ==================================================================== */

#define NTUM_MAX_LUN  8
#define NTUM_MELDUNG  160          /* = NTU_SONDER_TEXT */

struct ntum_softc;

/*  Eine Einheit = eine LUN = ein Schacht = ein Laufwerk.  */

typedef struct ntum_einheit {
    struct ntum_softc    *sc;
    uint8_t               lun;
    int                   medium;         /* 1 = bereit */
    uint32_t              bloecke;
    uint32_t              blockgroesse;
    int                   schreibschutz;
    uint32_t              part_start;     /* in Bloecken */
    uint32_t              part_laenge;
    uint8_t               part_typ;
    char                  name[40];       /* Hersteller + Produkt */
    char                  rev[5];         /* Revision aus INQUIRY (4 Zeichen) */
    const char           *fremd;          /* Dateisystem, das NT 4.0 nicht kennt */
    int                   cd;             /* Geraetetyp 5: CD/DVD */
    int                   ausgeworfen;    /* sicher entfernt: kein Befehl mehr
                                             bis zum Abziehen (nur Platten) */
    PDEVICE_OBJECT        nt;
} ntum_einheit;

typedef struct ntum_erweiterung {
    ntu_port            Port;        /* MUSS vorn stehen */
    KSPIN_LOCK          Sperre;
    ntum_einheit       *E;           /* 0 = abgezogen */
    LIST_ENTRY          Warteschlange;
    ULONG               Nummer;
    WCHAR               Buchstabe;
    int                 Cd;          /* \\Device\\CdRomN statt UsbPlatteN */
    LONG                Vergeben;    /* Buchstabe geklaert (einmal, s. unten) */
    LONG                Bereit;      /* Erweiterung fertig -- erst dann darf der
                                        Haken an IoAssignDriveLetters sie anfassen */
    PDEVICE_OBJECT      ScsiPort;    /* CD: sein Port-Geraet (ntum_port_anlegen) */
    LONG                PortNr;      /* CD: dessen Nummer N, -1 = keins */
    int                 IstPort;     /* dies IST ein Port-Geraet ScsiPortN:
                                        Nummer = N, E = Einheit des CD-Geraets */
} ntum_erweiterung;

typedef struct ntum_auftrag {
    uint8_t   *daten;
    uint32_t   laenge;
    uint32_t   ist;
    int        fehler;
    int        fertig;
    int        raus;
    int        aktiv;
} ntum_auftrag;

struct ntum_softc {
    device_t              sc_dev;
    struct usb_device    *sc_udev;
    uint8_t               sc_iface_index;
    uint8_t               sc_iface_no;
    struct mtx            sc_mtx;
    struct cv             sc_cv;
    struct usb_xfer      *sc_xfer[NTUM_N];
    ntum_auftrag          sc_auftrag;
    uint32_t              sc_tag;
    volatile int          sc_weg;
    uint8_t               sc_sense[3];        /* des letzten Befehls */
    uint8_t               sc_sense_voll[18];  /* ganze Antwort von REQUEST SENSE */
    uint32_t              sc_sense_n;         /* davon gueltig */

    ntum_einheit          sc_e[NTUM_MAX_LUN];
    int                   sc_anzahl;

    ntu_thread            sc_faden;
    uint8_t              *sc_puffer;
};

static LONG       ntum_belegt[16];
static KSPIN_LOCK ntum_belegt_sperre;
static int        ntum_bereit;

/*  Zahl der bisher angelegten CD/DVD-Geraete.  DriverEntry (ntusbnt.c)
 *  wartet im Textmodus-Setup darauf: NT vergibt die ARC-Namen gleich nach
 *  den Starttreibern, und Setup braucht multi(0)disk(0)cdrom(N).  */
volatile LONG      ntum_cd_angelegt;
volatile LONG      ntum_angehaengt;   /* jedes umass-Geraet, auch ohne CD */


/* ====================================================================
 *  Bulk -- synchron, auf zwei gehaltenen Uebertragungen
 * ==================================================================== */

static void
ntum_rueckruf (struct usb_xfer *xfer, usb_error_t error)
{
    struct ntum_softc     *sc = usbd_xfer_softc(xfer);
    ntum_auftrag          *a  = &sc->sc_auftrag;
    struct usb_page_cache *pc;
    int                    ist;

    usbd_xfer_status(xfer, &ist, NULL, NULL, NULL);

    switch (USB_GET_STATE(xfer)) {

        case USB_ST_SETUP:

            if (!a->aktiv) {
                return;
            }

            pc = usbd_xfer_get_frame(xfer, 0);

            if (a->raus && a->laenge != 0) {
                usbd_copy_in(pc, 0, a->daten, a->laenge);
            }

            usbd_xfer_set_frame_len(xfer, 0, a->laenge);
            usbd_transfer_submit(xfer);
            break;

        case USB_ST_TRANSFERRED:

            if (!a->raus && ist > 0) {
                pc = usbd_xfer_get_frame(xfer, 0);
                usbd_copy_out(pc, 0, a->daten, ist);
            }

            a->ist    = (uint32_t)ist;
            a->fehler = 0;
            a->fertig = 1;
            cv_signal(&sc->sc_cv);
            break;

        default:

            /*  Ein gesperrter Endpunkt wird beim naechsten Start
             *  entsperrt -- so macht es FreeBSDs umass auch: der Stapel
             *  schickt dann selbst CLEAR_FEATURE(ENDPOINT_HALT) und setzt
             *  die Datenumschaltung zurueck.  */

            if (error == USB_ERR_STALLED) {
                usbd_xfer_set_stall(xfer);
            }

            a->ist    = (uint32_t)ist;
            a->fehler = (int)error;
            a->fertig = 1;
            cv_signal(&sc->sc_cv);
            break;
    }
}

static int
ntum_bulk (struct ntum_softc *sc, int raus, uint8_t *daten, uint32_t laenge,
           uint32_t zeit, uint32_t *ist)
{
    struct usb_xfer *x = sc->sc_xfer[raus ? NTUM_AUS : NTUM_EIN];
    ntum_auftrag    *a = &sc->sc_auftrag;

    /*  sc_weg unter der Sperre pruefen: detach setzt es und bricht unter
     *  derselben Sperre ab.  Draussen geprueft, koennte zwischen Pruefen
     *  und Starten abgezogen werden, und die Uebertragung hinge dann bis
     *  zu ihrem Zeitlimit.  */

    mtx_lock(&sc->sc_mtx);

    if (sc->sc_weg) {
        mtx_unlock(&sc->sc_mtx);
        return USB_ERR_CANCELLED;
    }

    memset(a, 0, sizeof(*a));
    a->daten  = daten;
    a->laenge = laenge;
    a->raus   = raus;
    a->aktiv  = 1;
    usbd_xfer_set_timeout(x, (int)zeit);
    usbd_transfer_start(x);

    while (!a->fertig) {
        cv_wait(&sc->sc_cv, &sc->sc_mtx);
    }

    a->aktiv = 0;
    mtx_unlock(&sc->sc_mtx);

    if (ist != 0) {
        *ist = a->ist;
    }

    return a->fehler;
}


/* ====================================================================
 *  Bulk-Only
 *
 *  Befehl (CBW, 31 Byte) -> Datenphase -> Quittung (CSW, 13 Byte).  Geht
 *  etwas schief, der Rueckweg nach der Norm: Massenspeicher-Reset
 *  (Klassenanfrage FF) und beide Endpunkte entsperren.
 *
 *  Die Quittung wird bei Zeitlimit oder Sperre einmal wiederholt -- die
 *  Norm sieht das vor, und QEMUs Speichernachbildung liefert sie nach
 *  einer Datenphase manchmal erst beim zweiten Versuch.
 * ==================================================================== */

static void
ntum_reset (struct ntum_softc *sc)
{
    struct usb_device_request r;

    r.bmRequestType = UT_WRITE_CLASS_INTERFACE;
    r.bRequest      = 0xFF;                /* Bulk-Only Mass Storage Reset */
    USETW(r.wValue,  0);
    USETW(r.wIndex,  sc->sc_iface_no);
    USETW(r.wLength, 0);
    (void)usbd_do_request_flags(sc->sc_udev, NULL, &r, NULL, 0, NULL, 2000);

    mtx_lock(&sc->sc_mtx);
    usbd_xfer_set_stall(sc->sc_xfer[NTUM_AUS]);
    usbd_xfer_set_stall(sc->sc_xfer[NTUM_EIN]);
    mtx_unlock(&sc->sc_mtx);
}

/*  0 = Befehl ausgefuehrt (Status in *status), sonst Transportfehler.  */

static int
ntum_befehl (struct ntum_softc *sc, uint8_t lun, const uint8_t *cdb, int cdblen,
             int raus, uint8_t *daten, uint32_t laenge, uint32_t *ist,
             uint8_t *status)
{
    uint8_t  cbw[31], csw[13];
    uint32_t n = 0, tag, k;
    int      e;

    *status = 0xFF;
    if (ist != 0) {
        *ist = 0;
    }

    tag = ++sc->sc_tag;
    memset(cbw, 0, sizeof(cbw));
    cbw[0] = 'U'; cbw[1] = 'S'; cbw[2] = 'B'; cbw[3] = 'C';
    cbw[4] = (uint8_t)tag;           cbw[5] = (uint8_t)(tag >> 8);
    cbw[6] = (uint8_t)(tag >> 16);   cbw[7] = (uint8_t)(tag >> 24);
    cbw[8] = (uint8_t)laenge;        cbw[9] = (uint8_t)(laenge >> 8);
    cbw[10] = (uint8_t)(laenge >> 16); cbw[11] = (uint8_t)(laenge >> 24);
    cbw[12] = raus ? 0x00 : 0x80;
    cbw[13] = lun & 0x0F;
    cbw[14] = (uint8_t)cdblen;
    memcpy(cbw + 15, cdb, (size_t)cdblen);

    e = ntum_bulk(sc, 1, cbw, 31, NTUM_ZEIT_BEFEHL, &n);

    if (e != 0) {
        if (!sc->sc_weg) ntum_reset(sc);
        return e;
    }

    if (laenge != 0) {

        e = ntum_bulk(sc, raus, daten, laenge, NTUM_ZEIT_DATEN, &n);

        if (ist != 0) {
            *ist = n;
        }

        /*  Kurz oder gesperrt ist in der Datenphase kein Grund zum
         *  Abbruch -- die Quittung sagt, was los ist.  Alles andere ist
         *  ein Transportfehler.  */

        if (e != 0 && e != USB_ERR_SHORT_XFER && e != USB_ERR_STALLED) {
            if (!sc->sc_weg) ntum_reset(sc);
            return e;
        }
    }

    for (k = 0; k < 2; k += 1) {
        e = ntum_bulk(sc, 0, csw, 13, NTUM_ZEIT_BEFEHL, &n);
        if (e == 0 && n == 13) {
            break;
        }
        if (sc->sc_weg) {
            return USB_ERR_CANCELLED;
        }
    }

    if (e != 0 || n != 13 || csw[0] != 'U' || csw[1] != 'S' ||
        csw[2] != 'B' || csw[3] != 'S' ||
        (uint32_t)(csw[4] | (csw[5] << 8) | (csw[6] << 16) |
                   ((uint32_t)csw[7] << 24)) != tag) {
        if (!sc->sc_weg) ntum_reset(sc);
        return (e != 0) ? e : USB_ERR_IOERROR;
    }

    if (csw[12] == 2) {                      /* Phasenfehler */
        ntum_reset(sc);
        return USB_ERR_IOERROR;
    }

    *status = csw[12];
    return 0;
}


/* ====================================================================
 *  SCSI
 * ==================================================================== */

static void
ntum_sense (ntum_einheit *E)
{
    struct ntum_softc *sc = E->sc;
    uint8_t cdb[6] = { 0x03, 0, 0, 0, 18, 0 };
    uint8_t s[18], st;
    uint32_t ist;

    memset(s, 0, sizeof(s));
    sc->sc_sense[0] = sc->sc_sense[1] = sc->sc_sense[2] = 0;
    sc->sc_sense_n = 0;

    if (ntum_befehl(sc, E->lun, cdb, 6, 0, s, 18, &ist, &st) == 0 && ist >= 14) {
        sc->sc_sense[0] = s[2] & 0x0F;
        sc->sc_sense[1] = s[12];
        sc->sc_sense[2] = s[13];
        memcpy(sc->sc_sense_voll, s, sizeof(s));
        sc->sc_sense_n = (ist > sizeof(s)) ? sizeof(s) : ist;
    }
}

/*  0 = gut; sonst: 1 fehlgeschlagen (Sense steht in sc_sense), 2 Transport.  */

static int
ntum_scsi (ntum_einheit *E, const uint8_t *cdb, int cdblen, int raus,
           uint8_t *daten, uint32_t laenge, uint32_t *ist)
{
    uint8_t st;

    E->sc->sc_sense[0] = 0;

    if (ntum_befehl(E->sc, E->lun, cdb, cdblen, raus, daten, laenge, ist,
                    &st) != 0) {
        return 2;
    }

    if (st != 0) {
        ntum_sense(E);
        return 1;
    }

    return 0;
}

static int
ntum_lesen (ntum_einheit *E, uint32_t lba, uint32_t bloecke, uint8_t *ziel)
{
    uint8_t  cdb[10];
    uint32_t ist, soll = bloecke * E->blockgroesse;

    memset(cdb, 0, sizeof(cdb));
    cdb[0] = 0x28;
    cdb[2] = (uint8_t)(lba >> 24); cdb[3] = (uint8_t)(lba >> 16);
    cdb[4] = (uint8_t)(lba >> 8);  cdb[5] = (uint8_t)lba;
    cdb[7] = (uint8_t)(bloecke >> 8); cdb[8] = (uint8_t)bloecke;

    /*  Wiederholen.  Echte DVD-Laufwerke melden voruebergehende Fehler:
     *    02/04  "wird bereit": das Laufwerk hat nach einer Pause die Scheibe
     *           angehalten und braucht 5-15 s zum Anlaufen.  HP EliteDesk
     *           705 G5, grafisches Setup: waehrend der Dialoge steht die
     *           Scheibe; die erste Datei danach scheiterte, das Laufwerk galt
     *           als leer, CDFS gab den Datentraeger auf ("Auf D:\ kann nicht
     *           zugegriffen werden.  Unzulaessige Funktion").
     *    06/xx  UNIT ATTENTION nach Aufwachen oder Ruecksetzen.  Nur wenn
     *           sich die Groesse geaendert hat, ist es eine andere Scheibe.
     *    03/xx  schwer lesbare Stelle; beim naechsten Mal geht es oft.
     *    Abriss der Uebertragung.
     *  Wirklich leer ist nur 02/3A (kein Medium) -- und "Geraet weg".  */
    {
        uint32_t versuch, warten = 0, sonst = 0;
        for (versuch = 0; ; versuch += 1) {
            int r = ntum_scsi(E, cdb, 10, 0, ziel, soll, &ist);
            uint8_t k = E->sc->sc_sense[0], asc = E->sc->sc_sense[1];

            if (r == 0 && ist == soll) {
                if (versuch != 0) {
                    ntu_printf("umass: LBA %u gelesen im %u. Versuch\n", lba, versuch + 1);
                }
                return 1;
            }
            if (E->sc->sc_weg) break;
            ntu_printf("umass: Lesefehler LBA %u (+%u), %s %02x/%02x/%02x -- Versuch %u\n",
                       lba, bloecke, r == 2 ? "Transport" : "Sense", k, asc,
                       E->sc->sc_sense[2], versuch + 1);

            if (r == 1 && k == 0x02 && asc == 0x3A) break;          /* kein Medium */

            if (r == 1 && k == 0x06) {
                /*  Dieselbe Scheibe?  Bereit abwarten, Groesse vergleichen.  */
                uint8_t c2[10], d[8];
                uint32_t i, n = 0;
                for (i = 0; i < 60; i += 1) {
                    memset(c2, 0, sizeof(c2));
                    if (ntum_scsi(E, c2, 6, 0, NULL, 0, &ist) == 0) break;
                    if (E->sc->sc_weg || (E->sc->sc_sense[0] == 0x02 && E->sc->sc_sense[1] == 0x3A)) break;
                    ntu_pause_ticks(hz / 2);
                }
                memset(c2, 0, sizeof(c2)); c2[0] = 0x25;
                if (ntum_scsi(E, c2, 10, 0, d, 8, &ist) == 0 && ist >= 8) {
                    n = ((uint32_t)d[0] << 24 | d[1] << 16 | d[2] << 8 | d[3]) + 1;
                }
                if (n != E->bloecke) {
                    E->sc->sc_sense[0] = 0x06;                       /* gewechselt: NT soll pruefen */
                    break;
                }
                if (++warten > 8) break;
                continue;
            }

            if ((r == 1 && k == 0x02) || r == 2) {                  /* wird bereit / Abriss */
                if (++warten > 60) break;                           /* bis 30 s */
                ntu_pause_ticks(hz / 2);
                continue;
            }

            if (++sonst >= 5) break;
            ntu_pause_ticks(hz / 4);
        }
    }

    return 0;
}

static int
ntum_schreiben (ntum_einheit *E, uint32_t lba, uint32_t bloecke,
                uint8_t *quelle)
{
    uint8_t  cdb[10];
    uint32_t ist, soll = bloecke * E->blockgroesse;

    memset(cdb, 0, sizeof(cdb));
    cdb[0] = 0x2A;
    cdb[2] = (uint8_t)(lba >> 24); cdb[3] = (uint8_t)(lba >> 16);
    cdb[4] = (uint8_t)(lba >> 8);  cdb[5] = (uint8_t)lba;
    cdb[7] = (uint8_t)(bloecke >> 8); cdb[8] = (uint8_t)bloecke;

    return ntum_scsi(E, cdb, 10, 1, quelle, soll, &ist) == 0 && ist == soll;
}


/* ====================================================================
 *  Medium einlesen -- je Einheit
 *
 *  Getrennt von INQUIRY: ein Kartenwechsel betrifft nur das Medium, der
 *  Schacht bleibt derselbe.  "geduld": beim Einstecken bis zu zehn
 *  Sekunden auf "bereit" warten (Sticks brauchen einen Moment); beim
 *  Nachsehen im Leerlauf nur kurz.
 * ==================================================================== */

/*  Heisst der letzte Sense "hier ist nichts lesbar"?
 *
 *    02/xx  NOT READY -- echte Kartenleser melden einen leeren Schacht
 *           meist als 02/3A (MEDIUM NOT PRESENT)
 *    05/25  LOGICAL UNIT NOT SUPPORTED -- so meldet QEMUs SCSI-Platte
 *           einen leeren Schacht, und manche Leser tun es ebenso
 *
 *  Die erste Fassung kannte nur 02/3A; unter QEMU blieb eine entnommene
 *  Karte deshalb unbemerkt.  */

static int
ntum_leer (struct ntum_softc *sc)
{
    /*  02/04 ("wird bereit") ist NICHT leer: die Scheibe laeuft nur an.  */
    return (sc->sc_sense[0] == 0x02 && sc->sc_sense[1] != 0x04) ||
           (sc->sc_sense[0] == 0x05 && sc->sc_sense[1] == 0x25);
}

/*  memcmp gibt es im Kern nicht.  */

static int
ntum_gleich (const uint8_t *a, const char *b, int n)
{
    int k;

    for (k = 0; k < n; k += 1) {
        if (a[k] != (uint8_t)b[k]) {
            return 0;
        }
    }

    return 1;
}

/*  32 Bit Little Endian vom Datentraeger (GPT).  */
static uint32_t
ntum_le32 (const uint8_t *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

static int
ntum_medium (ntum_einheit *E, int geduld)
{
    struct ntum_softc *sc = E->sc;
    uint8_t  cdb[10], d[36];
    uint32_t ist, k, versuche = geduld ? 20 : 3;
    /*  Ein CD/DVD-Laufwerk braucht nach dem Einlegen gut 10-20 Sekunden,
     *  bis die Scheibe laeuft und gelesen ist (02/04 "wird bereit").  */
    uint8_t *mbr = sc->sc_puffer;

    E->medium = 0;

    if (E->name[0] == '\0') {

        memset(cdb, 0, sizeof(cdb));
        cdb[0] = 0x12; cdb[4] = 36;
        memset(d, 0, sizeof(d));

        if (ntum_scsi(E, cdb, 6, 0, d, 36, &ist) == 0 && ist >= 36) {
            E->cd = (d[0] & 0x1F) == 0x05;        /* CD/DVD (MMC) */
            for (k = 0; k < 24; k += 1) {
                E->name[k] = (d[8 + k] >= 0x20 && d[8 + k] < 0x7F)
                           ? (char)d[8 + k] : ' ';
            }
            E->name[24] = '\0';
            for (k = 0; k < 4; k += 1) {
                E->rev[k] = (d[32 + k] >= 0x20 && d[32 + k] < 0x7F)
                          ? (char)d[32 + k] : ' ';
            }
            E->rev[4] = '\0';
        }
    }

    for (k = 0; k < versuche; k += 1) {

        memset(cdb, 0, sizeof(cdb));

        if (ntum_scsi(E, cdb, 6, 0, NULL, 0, &ist) == 0) {
            break;
        }

        if (sc->sc_weg) {
            return 0;
        }

        /*  Kein Medium (02/3A): ein leerer Schacht.  Nicht weiter warten.
         *  UNIT ATTENTION (06): Medium neu oder gewechselt -- gleich noch
         *  einmal fragen, das zweite TEST UNIT READY geht dann durch.  */

        /*  "wird bereit" (02/04) ist Warten wert -- ein Stick kurz nach
         *  dem Einstecken; jedes andere "leer" nicht.  */

        if (ntum_leer(sc) &&
            !(sc->sc_sense[0] == 0x02 && sc->sc_sense[1] == 0x04)) {
            return 0;
        }

        if (sc->sc_sense[0] != 0x06) {
            ntu_pause_ticks(hz / 2);
        }
    }

    if (k == versuche && E->cd && geduld) {
        for (k = 0; k < 40; k += 1) {           /* noch bis 20 s */
            memset(cdb, 0, sizeof(cdb));
            if (ntum_scsi(E, cdb, 6, 0, NULL, 0, &ist) == 0) break;
            if (sc->sc_weg) return 0;
            if (!(sc->sc_sense[0] == 0x02 && sc->sc_sense[1] == 0x04) &&
                sc->sc_sense[0] != 0x06) return 0;
            ntu_pause_ticks(hz / 2);
        }
        if (k == 40) return 0;
    } else if (k == versuche) {
        return 0;
    }

    memset(cdb, 0, sizeof(cdb));
    cdb[0] = 0x25;
    memset(d, 0, sizeof(d));

    if (ntum_scsi(E, cdb, 10, 0, d, 8, &ist) != 0 || ist < 8) {
        return 0;
    }

    E->bloecke      = ((uint32_t)d[0] << 24 | d[1] << 16 | d[2] << 8 | d[3]) + 1;
    E->blockgroesse = (uint32_t)d[4] << 24 | d[5] << 16 | d[6] << 8 | d[7];

    if (E->cd) {

        /*  CD/DVD: immer 2048 Byte (Mode-1/Form-1-Nutzdaten).  Manche
         *  Laufwerke melden bei Audio- oder gemischten Scheiben 2352;
         *  gelesen wird mit READ(10) trotzdem in 2048er-Bloecken.  Keine
         *  Partitionen, kein Bootsektor -- CDFS liest ab Sektor 16 selbst.  */

        E->blockgroesse  = 2048;
        E->schreibschutz = 1;
        E->part_start    = 0;
        E->part_laenge   = E->bloecke;
        E->part_typ      = 0;
        E->fremd         = 0;
        E->medium        = 1;
        return 1;
    }

    if (E->blockgroesse != 512) {
        ntu_printf("umass: LUN %u Blockgroesse %u -- nur 512 unterstuetzt\n",
                   E->lun, E->blockgroesse);
        return 0;
    }

    memset(cdb, 0, sizeof(cdb));
    cdb[0] = 0x1A; cdb[2] = 0x3F; cdb[4] = 4;
    memset(d, 0, sizeof(d));
    E->schreibschutz = 0;

    if (ntum_scsi(E, cdb, 6, 0, d, 4, &ist) == 0 && ist >= 4) {
        E->schreibschutz = (d[2] & 0x80) != 0;
    }

    if (!ntum_lesen(E, 0, 1, mbr)) {
        return 0;
    }

    E->part_start  = 0;
    E->part_laenge = E->bloecke;
    E->part_typ    = 0x06;

    if (mbr[510] == 0x55 && mbr[511] == 0xAA) {

        /*  Ein FAT-Bootsektor gleich am Anfang -- Sprungbefehl und 512
         *  Byte je Sektor im BPB -- ist ein Datentraeger ohne
         *  Partitionstabelle ("Superfloppy").  Sonst der erste belegte
         *  Eintrag der Partitionstabelle.  */

        int superfloppy = (mbr[0] == 0xEB || mbr[0] == 0xE9) &&
                          mbr[11] == 0x00 && mbr[12] == 0x02;

        if (!superfloppy) {
            int nur_schutz = 0;

            /*  GPT:  Ein Schutz-MBR traegt genau einen Eintrag vom Typ 0xEE,
             *  der die ganze Platte belegt.  Die echten Partitionen stehen in
             *  der GPT ab Sektor 1 (Kopf) bzw. Sektor 2 (Eintraege).  Wer nur
             *  den MBR liest, landet mitten im GPT-Kopf und findet kein
             *  Dateisystem -- genau so geschehen mit einem 64-GB-Stick.       */

            for (k = 0; k < 4; k += 1) {
                if (mbr[446 + k * 16 + 4] == 0xEE) { nur_schutz = 1; break; }
            }

            if (nur_schutz) {

                /*  GPT (Patch "usb-gpt-fix", ueberarbeitet):
                 *  - mbr wird als Puffer fuer Kopf und Tabelle wiederverwendet
                 *    (kein weiteres KB auf dem Kernelstapel); der Bootsektor
                 *    wird unten ohnehin neu hineingelesen.
                 *  - 64-Bit-LBAs: obere Haelfte muss 0 sein (READ CAPACITY(10)
                 *    reicht nur bis 2 TB).  Eintragsgroesse 128..512, Vielfaches
                 *    von 128 (Spezifikation) -- sie kommt vom Datentraeger.
                 *  - NICHT der erste belegte Eintrag: Windows legt auf GPT-
                 *    Platten die Microsoft-Reserved-Partition (16 MB, ohne
                 *    Dateisystem) VOR die Datenpartition.  Rang: Basic Data 3,
                 *    Linux-Daten 2, sonst 1; MSR, EFI-System und Windows-
                 *    Wiederherstellung nie.                                    */

                int      rang_best = 0;
                uint32_t best_start = 0, best_laenge = 0;

                if (ntum_lesen(E, 1, 1, mbr) && ntum_gleich(mbr, "EFI PART", 8)) {

                    uint32_t tab_lba   = ntum_le32(mbr + 72);
                    uint32_t tab_hoch  = ntum_le32(mbr + 76);
                    uint32_t eintraege = ntum_le32(mbr + 80);
                    uint32_t groesse   = ntum_le32(mbr + 84);

                    if (tab_hoch == 0 && tab_lba >= 2 && tab_lba < E->bloecke &&
                        groesse >= 128 && groesse <= 512 && (groesse % 128) == 0 &&
                        eintraege > 0) {

                        uint32_t je_sektor = 512 / groesse, sektoren, sek, i, nr;

                        if (eintraege > 128) eintraege = 128;
                        sektoren = (eintraege + je_sektor - 1) / je_sektor;

                        for (sek = 0; sek < sektoren; sek += 1) {
                            if (!ntum_lesen(E, tab_lba + sek, 1, mbr)) break;

                            for (i = 0; i < je_sektor; i += 1) {
                                uint8_t *p = mbr + i * groesse;
                                uint32_t erste, letzte;
                                int      rang, j, leer = 1;

                                nr = sek * je_sektor + i;
                                if (nr >= eintraege) break;
                                for (j = 0; j < 16; j += 1) if (p[j]) { leer = 0; break; }
                                if (leer) continue;

                                erste  = ntum_le32(p + 32);
                                letzte = ntum_le32(p + 40);
                                if (ntum_le32(p + 36) != 0 || ntum_le32(p + 44) != 0) continue;
                                if (erste == 0 || letzte < erste || erste >= E->bloecke) continue;
                                if (letzte >= E->bloecke) letzte = E->bloecke - 1;

                                /*  Typ-GUID, erste 4 Byte (Little Endian abgelegt)  */
                                if      (p[0]==0xA2 && p[1]==0xA0 && p[2]==0xD0 && p[3]==0xEB) rang = 3; /* Basic Data  */
                                else if (p[0]==0xAF && p[1]==0x3D && p[2]==0xC6 && p[3]==0x0F) rang = 2; /* Linux-Daten */
                                else if (p[0]==0x16 && p[1]==0xE3 && p[2]==0xC9 && p[3]==0xE3) rang = 0; /* MSR         */
                                else if (p[0]==0x28 && p[1]==0x73 && p[2]==0x2A && p[3]==0xC1) rang = 0; /* EFI-System  */
                                else if (p[0]==0xA4 && p[1]==0xBB && p[2]==0x94 && p[3]==0xDE) rang = 0; /* Wiederherst.*/
                                else rang = 1;

                                if (rang > rang_best) {
                                    rang_best   = rang;
                                    best_start  = erste;
                                    best_laenge = letzte - erste + 1;
                                }
                            }
                        }
                    }
                }

                if (rang_best > 0) {
                    E->part_start  = best_start;
                    E->part_laenge = best_laenge;
                    E->part_typ    = 0x07;      /* unten am Bootsektor genauer */
                    ntu_printf("umass: LUN %u GPT, Partition ab %u, %u Bloecke\n",
                               E->lun, best_start, best_laenge);
                } else {
                    /*  GPT nicht lesbar oder nichts Brauchbares -- lieber die
                     *  ganze Einheit anbieten als auf den Schutzeintrag
                     *  hereinzufallen.  */
                    E->part_start  = 0;
                    E->part_laenge = E->bloecke;
                    E->part_typ    = 0x06;
                    ntu_printf("umass: LUN %u GPT ohne brauchbare Partition -- ganze Einheit\n", E->lun);
                }
            } else {
                for (k = 0; k < 4; k += 1) {
                    uint8_t *e = mbr + 446 + k * 16;
                    uint32_t start = e[8] | e[9] << 8 | e[10] << 16 | (uint32_t)e[11] << 24;
                    uint32_t lang  = e[12] | e[13] << 8 | e[14] << 16 | (uint32_t)e[15] << 24;

                    if (e[4] != 0 && lang != 0 && start + lang <= E->bloecke) {
                        E->part_start  = start;
                        E->part_laenge = lang;
                        E->part_typ    = e[4];
                        break;
                    }
                }
            }
        }
    }

    /*  Dateisystem, das NT 4.0 nicht lesen kann?  Fast jeder Stick ab
     *  etwa 4 GB kommt ab Werk mit FAT32 oder exFAT; NT 4.0 kennt nur
     *  FAT12/16 und NTFS (FAT32 kam mit Windows 2000).  Das Laufwerk
     *  entsteht trotzdem -- aber ohne Hinweis steht man vor einem
     *  Buchstaben, der sich nicht oeffnen laesst.  So geschehen beim
     *  ersten Test mit einem echten Stick.
     *
     *  Erkannt am Bootsektor der Partition, nicht allein am
     *  Partitionstyp: der stimmt bei Sticks nicht immer.  */

    E->fremd = 0;

    if (E->part_start == 0 || ntum_lesen(E, E->part_start, 1, mbr)) {

        if (ntum_gleich(mbr + 3, "NTFS    ", 8)) {
            E->part_typ = 0x07;          /* NTFS -- NT 4.0 liest das */
        } else if (ntum_gleich(mbr + 3, "EXFAT   ", 8)) {
            E->fremd = "exFAT";
        } else if (ntum_gleich(mbr + 0x52, "FAT32   ", 8) ||
                   E->part_typ == 0x0B || E->part_typ == 0x0C) {
            E->fremd = "FAT32";
        } else if (ntum_gleich(mbr + 0x36, "FAT16   ", 8) ||
                   ntum_gleich(mbr + 0x36, "FAT12   ", 8) ||
                   ntum_gleich(mbr + 0x36, "FAT     ", 8)) {
            E->part_typ = 0x06;          /* FAT16/12 */
        }
    }

    E->medium = 1;
    return 1;
}

static void
ntum_verify (ntum_einheit *E)
{
    /*  Ist ein Dateisystem gebunden, soll es beim naechsten Zugriff
     *  pruefen.  So gibt es eine entnommene Karte frei und bindet eine
     *  neue an, statt mit dem alten Inhalt weiterzuarbeiten.  */

    if (E->nt != 0 && E->nt->Vpb != 0 && (E->nt->Vpb->Flags & VPB_MOUNTED)) {
        E->nt->Flags |= DO_VERIFY_VOLUME;
    }
}

static void
ntum_bericht (ntum_einheit *E, const char *was)
{
    ntum_erweiterung *x = E->nt ? (ntum_erweiterung *)E->nt->DeviceExtension : 0;
    char b = (x && x->Buchstabe) ? (char)x->Buchstabe : '?';

    if (E->medium && E->cd) {
        ntu_printf("umass: %c: LUN %u %s  %s  CD/DVD, %u MB\n",
                   b, E->lun, was, E->name, E->bloecke / 512);
    } else if (E->medium) {
        ntu_printf("umass: %c: LUN %u %s  %s  %u MB%s, Partition ab %u, Typ %02x\n",
                   b, E->lun, was, E->name, E->bloecke / 2048,
                   E->schreibschutz ? " schreibgeschuetzt" : "",
                   E->part_start, E->part_typ);

        if (E->fremd != 0) {
            ntu_printf("umass: %c: ist %s formatiert -- das kann NT 4.0 nicht "
                       "lesen.  Mit FAT16 (bis 2 GB) oder NTFS formatieren.\n",
                       b, E->fremd);
        }
    } else {
        ntu_printf("umass: %c: LUN %u %s  %s  kein Medium\n", b, E->lun, was,
                   E->name);
    }
}


/* ====================================================================
 *  Das NT-Plattengeraet
 * ==================================================================== */

/*  CD-Dateisystem nachladen.
 *
 *  Textmodus-Setup schaltet den Dienst Cdfs ab (Start 4), wenn cdrom.sys
 *  kein Laufwerk gefunden hat -- und ein USB-Laufwerk meldet sich nicht
 *  ueber cdrom.sys, sondern ueber uns.  Das grafische Setup schaltet ihn
 *  bei jedem Start wieder ab.  Ohne Cdfs bindet NT die Scheibe als RAW
 *  ein, und jeder Zugriff endet mit "Der Parameter stimmt nicht".
 *
 *  Also: sobald es ein USB-CD-Laufwerk gibt, nachsehen, ob \Cdfs da ist,
 *  und den Treiber sonst laden.  ZwLoadDriver achtet nicht auf Start; das
 *  tut nur der Dienststeuerungs-Manager.  Im Arbeitsauftrag, weil
 *  ZwLoadDriver selbst einen Arbeitsfaden bemueht und wartet.  */

/*  Das NT-4.0-DDK deklariert ZwLoadDriver nicht (nur ntifs.h spaeterer
 *  Fassungen); exportiert wird es von NTOSKRNL.EXE 4.0 aber.  Die freien
 *  Koepfe (bau-frei.sh) bringen es mit.  */
#ifndef NTU_FREIE_KOEPFE
NTSYSAPI NTSTATUS NTAPI ZwLoadDriver (PUNICODE_STRING DriverServiceName);
#endif

static WORK_QUEUE_ITEM ntum_cdfs_arbeit;
static LONG            ntum_cdfs_angestossen;

static VOID
ntum_cdfs_laden (PVOID kontext)
{
    UNICODE_STRING n;
    PFILE_OBJECT   fo  = 0;
    PDEVICE_OBJECT dev = 0;
    NTSTATUS       st;

    (void)kontext;

    /*  Nicht im Textmodus-Setup.  Dort hat setupldr Cdfs ohnehin geladen
     *  (es kommt nur spaeter an die Reihe als wir), und ZwLoadDriver ruft
     *  am Ende die Nachinitialisierungsroutinen ALLER Treiber auf -- auch
     *  die von setupdd, die damit laeuft, bevor der Kern die gescheiterten
     *  SCSI-Miniports gekennzeichnet hat.  Folge: Setup haelt alle rund 30
     *  Miniports fuer geladen und traegt sie mit Start 0 ein; das fertige
     *  System versucht bei jedem Start, sie alle zu laden (Ereignis 7026).
     *  Mit gdb in QEMU nachgewiesen, 16.11.2026.  */
    if (NT_SUCCESS(RtlCheckRegistryKey(RTL_REGISTRY_SERVICES, L"setupdd"))) {
        return;
    }
    RtlInitUnicodeString(&n, L"\\Cdfs");
    if (NT_SUCCESS(IoGetDeviceObjectPointer(&n, FILE_READ_ATTRIBUTES, &fo, &dev))) {
        ObDereferenceObject(fo);
        return;                                 /* laeuft schon */
    }
    RtlInitUnicodeString(&n, L"\\Registry\\Machine\\System\\"
                             L"CurrentControlSet\\Services\\Cdfs");
    st = ZwLoadDriver(&n);
    ntu_printf("umass: Cdfs nachgeladen: %08x\n", st);
}

static void
ntum_cdfs_sicherstellen (void)
{
    if (InterlockedExchange(&ntum_cdfs_angestossen, 1) != 0) {
        return;
    }
    ExInitializeWorkItem(&ntum_cdfs_arbeit, ntum_cdfs_laden, 0);
    ExQueueWorkItem(&ntum_cdfs_arbeit, DelayedWorkQueue);
}

/* ====================================================================
 *  Laufwerksbuchstaben
 *
 *  NT 4.0 vergibt in IoAssignDriveLetters jedem \\Device\\CdRomN unter
 *  CdRomCount einen Buchstaben -- auch unseren, die wir fuer die
 *  ARC-Namen mitzaehlen.  Haette usbnt dann schon selbst einen vergeben,
 *  stuende dieselbe Scheibe zweimal im Arbeitsplatz.
 *
 *  IoAssignDriveLetters laeuft in IoInitSystem NACH den Start- UND den
 *  Systemtreibern (SP6-Kern: IopInitializeBootDrivers,
 *  IopInitializeSystemDrivers, ..., IoAssignDriveLetters).  usbnt laeuft
 *  mit Start 0 (CD-Einbindung) wie mit Start 1 (USBINST) davor.  Auf
 *  schneller Hardware sind Stick und CD-Laufwerk dann schon angehaengt:
 *  usbnt nahm sich D:, NT gab dem eingebauten CD-Laufwerk den naechsten
 *  Buchstaben und unserem CD-Laufwerk noch einen zweiten (gemeldet: "USB
 *  verdraengt D: und ist nochmal F:"; in QEMU mit NTU_TEST_BOOTWARTEN
 *  nachgestellt: Stick D:, USB-CD E: und G:, IDE-CD F:).
 *
 *  Deshalb haengt sich usbnt beim Systemstart einmal vor
 *  HalDispatchTable->HalIoAssignDriveLetters: bis NT seine Buchstaben
 *  vergeben hat, vergibt umass gar keine; danach bekommt jedes
 *  USB-Laufwerk ohne Buchstaben den ersten freien -- die eingebauten
 *  Laufwerke behalten ihre gewohnten.
 * ==================================================================== */

/*  Das NT-4.0-DDK deklariert ZwOpenSymbolicLinkObject und
 *  ZwQuerySymbolicLinkObject nicht (erst ntifs.h spaeterer Fassungen);
 *  NTOSKRNL.EXE 4.0 exportiert beide.  Die freien Koepfe bringen sie mit.  */
#ifndef NTU_FREIE_KOEPFE
NTSYSAPI NTSTATUS NTAPI ZwOpenSymbolicLinkObject (PHANDLE LinkHandle,
                                                  ACCESS_MASK DesiredAccess,
                                                  POBJECT_ATTRIBUTES ObjectAttributes);
NTSYSAPI NTSTATUS NTAPI ZwQuerySymbolicLinkObject (HANDLE LinkHandle,
                                                   PUNICODE_STRING LinkTarget,
                                                   PULONG ReturnedLength);
#endif

typedef VOID (__fastcall *ntum_hal_buchst_t)(PVOID, PVOID, PVOID, PVOID);

/*  Die Tabelle ueber ihren Einfuhreintrag holen, NICHT ueber HALDISPATCH.
 *  Das DDK deklariert "extern PHAL_DISPATCH HalDispatchTable" ohne
 *  dllimport und verlaesst sich darauf, dass _HalDispatchTable in der
 *  MS-NTOSKRNL.LIB auf den Einfuhreintrag zeigt.  Unsere mit llvm-dlltool
 *  neu gebaute Einfuhrbibliothek (einfuhrlib.py) kennt keine Datenexporte:
 *  dort ist _HalDispatchTable ein Sprungstueck (jmp [__imp_...]), und
 *  HALDISPATCH las dessen Befehlsbytes als Zeiger -- Stop 0x1E beim
 *  Einhaengen (gefunden 2026-12, als der Haken auch fuer Start 1 kam).
 *  __imp__HalDispatchTable traegt nach dem Laden die Adresse der Tabelle
 *  -- in beiden Kopfsaetzen gleich.  Der C-Name bekommt auf x86 den
 *  fuehrenden Unterstrich dazu.  */
extern ULONG_PTR *_imp__HalDispatchTable;
#define NTUM_HAL_TAB     (_imp__HalDispatchTable)
#define NTUM_HAL_BUCHST  6                  /* HalIoAssignDriveLetters */

static volatile LONG     ntum_hal_wartet;
static ntum_hal_buchst_t ntum_hal_alt;

/*  Zeigt schon ein \\DosDevices\\X: auf das Geraet?  Liefert X oder 0.  */
static WCHAR
ntum_buchstabe_suchen (PUNICODE_STRING geraet)
{
    WCHAR             lname[16], zpuf[64];
    UNICODE_STRING    ul, ziel;
    OBJECT_ATTRIBUTES oa;
    HANDLE            h;
    WCHAR             b;

    for (b = L'C'; b <= L'Z'; b += 1) {

        lname[0] = L'\\'; lname[1] = L'D'; lname[2] = L'o'; lname[3] = L's';
        lname[4] = L'D'; lname[5] = L'e'; lname[6] = L'v'; lname[7] = L'i';
        lname[8] = L'c'; lname[9] = L'e'; lname[10] = L's'; lname[11] = L'\\';
        lname[12] = b; lname[13] = L':'; lname[14] = 0;
        RtlInitUnicodeString(&ul, lname);
        InitializeObjectAttributes(&oa, &ul, OBJ_CASE_INSENSITIVE, 0, 0);

        if (!NT_SUCCESS(ZwOpenSymbolicLinkObject(&h, GENERIC_READ, &oa))) {
            continue;
        }
        ziel.Buffer        = zpuf;
        ziel.Length        = 0;
        ziel.MaximumLength = sizeof(zpuf);
        if (NT_SUCCESS(ZwQuerySymbolicLinkObject(h, &ziel, 0)) &&
            RtlEqualUnicodeString(&ziel, geraet, TRUE)) {
            ZwClose(h);
            return b;
        }
        ZwClose(h);
    }
    return 0;
}

/*  Genau einmal je Geraet: vorhandenen Buchstaben uebernehmen, sonst den
 *  ersten freien ab D:.  IoCreateSymbolicLink scheitert an einem belegten
 *  Namen -- das ist die Pruefung, ohne Wettlauf zwischen Nachsehen und
 *  Anlegen.  */
static void
ntum_buchstabe_klaeren (ntum_erweiterung *x, PUNICODE_STRING geraet)
{
    WCHAR          lname[16];
    UNICODE_STRING ul;
    WCHAR          b;

    if (InterlockedExchange(&x->Vergeben, 1) != 0) {
        return;
    }

    b = ntum_buchstabe_suchen(geraet);
    if (b != 0) {
        x->Buchstabe = b;
        ntu_printf("umass: %c: von NT vergeben\n", (char)b);
        return;
    }

    for (b = L'D'; b <= L'Z'; b += 1) {

        lname[0] = L'\\'; lname[1] = L'D'; lname[2] = L'o'; lname[3] = L's';
        lname[4] = L'D'; lname[5] = L'e'; lname[6] = L'v'; lname[7] = L'i';
        lname[8] = L'c'; lname[9] = L'e'; lname[10] = L's'; lname[11] = L'\\';
        lname[12] = b; lname[13] = L':'; lname[14] = 0;
        RtlInitUnicodeString(&ul, lname);

        if (NT_SUCCESS(IoCreateSymbolicLink(&ul, geraet))) {
            x->Buchstabe = b;
            break;
        }
    }
}

static VOID __fastcall
ntum_hal_buchstaben (PVOID a, PVOID b, PVOID c, PVOID d)
{
    PDEVICE_OBJECT dev;

    ntum_hal_alt(a, b, c, d);

    /*  Nur zuruecksetzen, wenn noch unser Haken drinsteht.  Als
     *  Compiler-Baustein (lock cmpxchg): InterlockedCompareExchange hat im
     *  NT-4.0-DDK Zeiger-, in den freien Koepfen LONG-Parameter.  */
    (void)__sync_val_compare_and_swap(
            (volatile LONG *)&NTUM_HAL_TAB[NTUM_HAL_BUCHST],
            (LONG)(ULONG_PTR)ntum_hal_buchstaben,
            (LONG)(ULONG_PTR)ntum_hal_alt);
    InterlockedExchange(&ntum_hal_wartet, 0);

    for (dev = NtuDriverObject ? NtuDriverObject->DeviceObject : 0; dev != 0; dev = dev->NextDevice) {

        ntum_erweiterung *x = (ntum_erweiterung *)dev->DeviceExtension;
        WCHAR             dname[32];
        UNICODE_STRING    un;

        if (dev->DeviceType != FILE_DEVICE_CD_ROM && dev->DeviceType != FILE_DEVICE_DISK) {
            continue;
        }
        /*  Noch nicht fertig angelegt: dann klaert ntum_nt_anlegen selbst
         *  (es sieht ntum_hal_wartet == 0).  Bereit vor Kind/Cd lesen.  */
        if (__sync_fetch_and_add(&x->Bereit, 0) == 0 ||
            x->Port.Kind != NTU_PORT_PLATTE) {
            continue;
        }
        if (x->Cd) {
            ntu_wsprintf(dname, 32, L"\\Device\\CdRom%u", x->Nummer);
        } else {
            ntu_wsprintf(dname, 32, L"\\Device\\UsbPlatte%u", x->Nummer);
        }
        RtlInitUnicodeString(&un, dname);
        ntum_buchstabe_klaeren(x, &un);
        if (x->E != 0 && x->Buchstabe != 0) {
            ntu_printf("umass: %c: nach IoAssignDriveLetters (%s)\n",
                       (char)x->Buchstabe, x->Cd ? "CD/DVD" : "Platte");
        }
    }
}

/*  Hat NT schon Laufwerksbuchstaben vergeben?  IoAssignDriveLetters
 *  legt \\DosDevices\\A: (Diskette) und C: (Systempartition) an; davor gibt
 *  es keinen einzigen.  Wird usbnt spaeter von Hand gestartet, darf der
 *  Haken nicht mehr gesetzt werden -- er wuerde nie ausgeloest, und kein
 *  USB-Laufwerk bekaeme einen Buchstaben.  */
int
ntum_buchstaben_vergeben (void)
{
    WCHAR             lname[16];
    UNICODE_STRING    ul;
    OBJECT_ATTRIBUTES oa;
    HANDLE            h;
    WCHAR             b;

    for (b = L'A'; b <= L'Z'; b += 1) {
        lname[0] = L'\\'; lname[1] = L'D'; lname[2] = L'o'; lname[3] = L's';
        lname[4] = L'D'; lname[5] = L'e'; lname[6] = L'v'; lname[7] = L'i';
        lname[8] = L'c'; lname[9] = L'e'; lname[10] = L's'; lname[11] = L'\\';
        lname[12] = b; lname[13] = L':'; lname[14] = 0;
        RtlInitUnicodeString(&ul, lname);
        InitializeObjectAttributes(&oa, &ul, OBJ_CASE_INSENSITIVE, 0, 0);
        if (NT_SUCCESS(ZwOpenSymbolicLinkObject(&h, GENERIC_READ, &oa))) {
            ZwClose(h);
            return 1;
        }
    }
    return 0;
}

/*  Aus DriverEntry, wenn usbnt beim Systemstart laeuft (Start 0 oder 1)
 *  und NT noch keine Buchstaben vergeben hat: dann kommt
 *  IoAssignDriveLetters noch.  */
void
ntum_buchstaben_einhaengen (void)
{
    ntum_hal_alt = (ntum_hal_buchst_t)NTUM_HAL_TAB[NTUM_HAL_BUCHST];
    if (ntum_hal_alt == 0) {
        return;
    }
    InterlockedExchange(&ntum_hal_wartet, 1);
    InterlockedExchange((PLONG)&NTUM_HAL_TAB[NTUM_HAL_BUCHST],
                        (LONG)(ULONG_PTR)ntum_hal_buchstaben);
}

/* ====================================================================
 *  SCSI-Port-Geraet je CD-Laufwerk
 *
 *  Wie scsiport: \\Device\\ScsiPortN, \\DosDevices\\ScsiN:, N die erste
 *  freie Nummer (echte Adapter belegen 0..ScsiPortCount-1 lueckenlos),
 *  ScsiPortCount danach mitzaehlen.  Ein Bus, ein Ziel, LUN 0 -- der
 *  Bulk-Only-LUN der Einheit bleibt dahinter verborgen.  Scheitert das
 *  Anlegen, laeuft das CD-Laufwerk ohne Port weiter.
 * ==================================================================== */

static void
ntum_port_name (WCHAR *d, WCHAR *l, ULONG n)
{
    if (d) ntu_wsprintf(d, 32, L"\\Device\\ScsiPort%u", n);
    if (l) ntu_wsprintf(l, 32, L"\\DosDevices\\Scsi%u:", n);
}

/*  Eintrag unter HKLM\HARDWARE\DEVICEMAP\Scsi, wie ihn scsiport (Port,
 *  Bus, Initiator, Ziel, LUN mit Identifier und Type) und cdrom.sys
 *  (DeviceName) anlegen.  Programme suchen CD-Laufwerke dort -- etwa um
 *  zum Laufwerk den Port \\.\ScsiN: zu finden; ohne Eintrag gilt das
 *  Laufwerk dort als nicht vorhanden.  Die Angaben sind die echten des
 *  Geraets (INQUIRY).  HARDWARE ist fluechtig, die Schluessel also auch
 *  (REG_OPTION_VOLATILE); beim Abziehen werden sie wieder entfernt.  */

#define NTUM_DM_WURZEL L"\\Registry\\Machine\\HARDWARE\\DEVICEMAP\\Scsi"

static HANDLE
ntum_dm_schluessel (HANDLE eltern, const WCHAR *name)
{
    OBJECT_ATTRIBUTES oa;
    UNICODE_STRING    u;
    HANDLE            h = 0;
    ULONG             disp;

    RtlInitUnicodeString(&u, name);
    InitializeObjectAttributes(&oa, &u, OBJ_CASE_INSENSITIVE, eltern, NULL);
    if (!NT_SUCCESS(ZwCreateKey(&h, KEY_ALL_ACCESS, &oa, 0, NULL,
                                REG_OPTION_VOLATILE, &disp))) {
        return 0;
    }
    return h;
}

static void
ntum_dm_wert (HANDLE h, const WCHAR *name, const char *text)
{
    WCHAR          w[48];
    UNICODE_STRING u;
    ULONG          k;

    for (k = 0; k < 47 && text[k]; k += 1) {
        w[k] = (WCHAR)(UCHAR)text[k];
    }
    w[k] = 0;
    RtlInitUnicodeString(&u, name);
    ZwSetValueKey(h, &u, 0, REG_SZ, w, (k + 1) * sizeof(WCHAR));
}

static void
ntum_dm_eintragen (ntum_einheit *E, ULONG port, ULONG cdnr)
{
    static const WCHAR *const stufen[5] = {
        0, L"Scsi Bus 0", L"Target Id 0", L"Logical Unit Id 0", 0
    };
    HANDLE h[5], ini;
    WCHAR  pname[24];
    char   id[32], dn[16];
    int    k;

    memset(h, 0, sizeof(h));
    h[0] = ntum_dm_schluessel(0, NTUM_DM_WURZEL);
    if (h[0] == 0) {
        ntu_printf("umass: DEVICEMAP\\Scsi nicht beschreibbar\n");
        return;
    }
    ntu_wsprintf(pname, 24, L"Scsi Port %u", port);
    h[1] = ntum_dm_schluessel(h[0], pname);
    if (h[1]) {
        ntum_dm_wert(h[1], L"Driver", "usbnt");
        h[2] = ntum_dm_schluessel(h[1], stufen[1]);
    }
    if (h[2]) {
        ini = ntum_dm_schluessel(h[2], L"Initiator Id 7");
        if (ini) ZwClose(ini);
        h[3] = ntum_dm_schluessel(h[2], stufen[2]);
    }
    if (h[3]) {
        h[4] = ntum_dm_schluessel(h[3], stufen[3]);
    }
    if (h[4]) {
        memcpy(id, E->name, 24);
        memcpy(id + 24, E->rev[0] ? E->rev : "    ", 4);
        id[28] = '\0';
        {
            WCHAR wdn[16];
            ntu_wsprintf(wdn, 16, L"CdRom%u", cdnr);
            for (k = 0; k < 15 && wdn[k]; k += 1) dn[k] = (char)wdn[k];
            dn[k] = '\0';
        }
        ntum_dm_wert(h[4], L"Identifier", id);
        ntum_dm_wert(h[4], L"Type", "CdRomPeripheral");
        ntum_dm_wert(h[4], L"DeviceName", dn);
    }
    for (k = 4; k >= 0; k -= 1) {
        if (h[k]) ZwClose(h[k]);
    }
}

static void
ntum_wanhaengen (WCHAR *z, ULONG max, const WCHAR *q)
{
    ULONG i = 0;

    while (i + 1 < max && z[i]) i += 1;
    while (i + 1 < max && *q) z[i++] = *q++;
    z[i] = 0;
}

static void
ntum_dm_austragen (ULONG port)
{
    static const WCHAR *const pfade[5] = {
        L"\\Scsi Bus 0\\Target Id 0\\Logical Unit Id 0",
        L"\\Scsi Bus 0\\Target Id 0",
        L"\\Scsi Bus 0\\Initiator Id 7",
        L"\\Scsi Bus 0",
        L""
    };
    WCHAR             voll[160], pn[24];
    UNICODE_STRING    u;
    OBJECT_ATTRIBUTES oa;
    HANDLE            h;
    int               k;

    for (k = 0; k < 5; k += 1) {
        ntu_wsprintf(pn, 24, L"\\Scsi Port %u", port);
        voll[0] = 0;
        ntum_wanhaengen(voll, 160, NTUM_DM_WURZEL);
        ntum_wanhaengen(voll, 160, pn);
        ntum_wanhaengen(voll, 160, pfade[k]);
        RtlInitUnicodeString(&u, voll);
        InitializeObjectAttributes(&oa, &u, OBJ_CASE_INSENSITIVE, 0, NULL);
        if (NT_SUCCESS(ZwOpenKey(&h, DELETE, &oa))) {
            ZwDeleteKey(h);
            ZwClose(h);
        }
    }
}

static void
ntum_port_anlegen (ntum_erweiterung *cdx, ntum_einheit *E)
{
    PCONFIGURATION_INFORMATION ci = IoGetConfigurationInformation();
    WCHAR             dname[32], lname[32];
    UNICODE_STRING    ud, ul;
    PDEVICE_OBJECT    dev = 0;
    ntum_erweiterung *px;
    NTSTATUS          st = STATUS_UNSUCCESSFUL;
    ULONG             n;

    for (n = 0; n < 32; n += 1) {
        ntum_port_name(dname, 0, n);
        RtlInitUnicodeString(&ud, dname);
        st = IoCreateDevice(NtuDriverObject, sizeof(ntum_erweiterung), &ud,
                            FILE_DEVICE_CONTROLLER, 0, FALSE, &dev);
        if (NT_SUCCESS(st) || st != STATUS_OBJECT_NAME_COLLISION) {
            break;
        }
    }
    if (!NT_SUCCESS(st)) {
        ntu_printf("umass: SCSI-Port-Geraet: IoCreateDevice %08x\n", st);
        return;
    }

    ntum_port_name(0, lname, n);
    RtlInitUnicodeString(&ul, lname);
    IoDeleteSymbolicLink(&ul);              /* Rest eines frueheren, falls einer blieb */
    st = IoCreateSymbolicLink(&ul, &ud);
    if (!NT_SUCCESS(st)) {
        ntu_printf("umass: Scsi%u: IoCreateSymbolicLink %08x\n", n, st);
        IoDeleteDevice(dev);
        return;
    }
    if (ci && ci->ScsiPortCount <= n) {
        ci->ScsiPortCount = n + 1;
    }

    px = (ntum_erweiterung *)dev->DeviceExtension;
    memset(px, 0, sizeof(*px));
    px->Port.Kind   = NTU_PORT_PLATTE;
    px->Port.Suffix = n;
    px->Nummer      = n;
    px->Cd          = 1;
    px->IstPort     = 1;
    px->E           = E;
    KeInitializeSpinLock(&px->Sperre);
    InitializeListHead(&px->Warteschlange);
    dev->Flags &= ~DO_DEVICE_INITIALIZING;

    cdx->ScsiPort = dev;
    InterlockedExchange(&cdx->PortNr, (LONG)n);
    ntum_dm_eintragen(E, n, cdx->Nummer);
    ntu_printf("umass: %s: SCSI-Port Scsi%u: (Pfad 0, Ziel 0, LUN 0)\n", E->name, n);
}

static void
ntum_port_abbauen (ntum_erweiterung *cdx)
{
    PDEVICE_OBJECT    dev = cdx->ScsiPort;
    ntum_erweiterung *px;
    WCHAR             lname[32];
    UNICODE_STRING    ul;
    KIRQL             alt;

    InterlockedExchange(&cdx->PortNr, -1);
    if (dev == 0) {
        return;
    }
    px = (ntum_erweiterung *)dev->DeviceExtension;

    /*  Zuerst den Port von der Einheit trennen: neue Anfragen enden dann mit
     *  "kein Medium", bevor das CD-Geraet verschwindet.  */
    KeAcquireSpinLock(&px->Sperre, &alt);
    px->E = 0;
    KeReleaseSpinLock(&px->Sperre, alt);

    ntum_port_name(0, lname, px->Nummer);
    RtlInitUnicodeString(&ul, lname);
    IoDeleteSymbolicLink(&ul);
    ntum_dm_austragen(px->Nummer);
    IoDeleteDevice(dev);            /* offene Griffe halten es bis zum Schliessen */
    cdx->ScsiPort = 0;
}

static int
ntum_nt_anlegen (ntum_einheit *E)
{
    WCHAR             dname[32];
    UNICODE_STRING    un;
    PDEVICE_OBJECT    dev = 0;
    ntum_erweiterung *x;
    NTSTATUS          st;
    ULONG             n, cdnr = 0;
    KIRQL             alt;

    if (!ntum_bereit) {
        KeInitializeSpinLock(&ntum_belegt_sperre);
        ntum_bereit = 1;
    }

    /*  Freie Nummer und Geraet in einem.  Haelt ein Dateisystem das
     *  Geraet eines eben abgezogenen Sticks noch fest, lebt dessen Name
     *  bis zum letzten Verweis weiter -- IoCreateDevice scheitert dann an
     *  genau dieser Nummer.  In dem Fall die naechste nehmen.  */

    if (E->cd) {

        /*  CD/DVD: \\Device\\CdRomN, wie cdrom.sys es anlegt -- so findet
         *  jedes Programm (und Setup) das Laufwerk unter dem gewohnten
         *  Namen.  N ab der Zahl der schon vorhandenen CD-Laufwerke;
         *  CdRomCount danach hochzaehlen, wie es ein Klassentreiber tut.  */

        PCONFIGURATION_INFORMATION ci = IoGetConfigurationInformation();
        ULONG k0 = ci ? ci->CdRomCount : 0;

        for (n = k0; n < k0 + 16; n += 1) {
            ntu_wsprintf(dname, 32, L"\\Device\\CdRom%u", n);
            RtlInitUnicodeString(&un, dname);
            /*  Nur FILE_REMOVABLE_MEDIA, wie cdrom.sys: mit
             *  FILE_READ_ONLY_DEVICE liesse sich das Laufwerk nicht mit
             *  Schreibzugriff oeffnen, und den verlangen Programme fuer
             *  IOCTL_SCSI_PASS_THROUGH.  Beschreiben laesst sich die CD
             *  trotzdem nicht: CDFS schreibt nicht, und der Pass-through
             *  weist Schreibbefehle ab (ntum_durch_erlaubt).  */
            st = IoCreateDevice(NtuDriverObject, sizeof(ntum_erweiterung), &un,
                                FILE_DEVICE_CD_ROM,
                                FILE_REMOVABLE_MEDIA,
                                FALSE, &dev);
            if (NT_SUCCESS(st)) break;
            if (st != STATUS_OBJECT_NAME_COLLISION) {
                ntu_printf("umass: IoCreateDevice (CD) %08x\n", st);
                return 0;
            }
        }
        if (n == k0 + 16) {
            return 0;
        }
        if (ci && ci->CdRomCount <= n) {
            ci->CdRomCount = n + 1;
        }
        cdnr = n;   /* die Plattenschleife unten setzt n zurueck (n = 0 vor der Bedingung) */
        InterlockedIncrement((PLONG)&ntum_cd_angelegt);
        ntum_cdfs_sicherstellen();
    }

    for (n = 0; !E->cd && n < 16; n += 1) {

        KeAcquireSpinLock(&ntum_belegt_sperre, &alt);
        if (ntum_belegt[n] != 0) {
            KeReleaseSpinLock(&ntum_belegt_sperre, alt);
            continue;
        }
        ntum_belegt[n] = 1;
        KeReleaseSpinLock(&ntum_belegt_sperre, alt);

        ntu_wsprintf(dname, 32, L"\\Device\\UsbPlatte%u", n);
        RtlInitUnicodeString(&un, dname);

        /*  FILE_DEVICE_DISK bringt einen VPB mit -- daran bindet sich das
         *  Dateisystem.  FILE_REMOVABLE_MEDIA sagt ihm, dass das Medium
         *  verschwinden kann.  */

        st = IoCreateDevice(NtuDriverObject, sizeof(ntum_erweiterung), &un,
                            FILE_DEVICE_DISK, FILE_REMOVABLE_MEDIA, FALSE, &dev);

        if (NT_SUCCESS(st)) {
            break;
        }

        ntum_belegt[n] = 0;

        if (st != STATUS_OBJECT_NAME_COLLISION) {
            ntu_printf("umass: IoCreateDevice %08x\n", st);
            return 0;
        }
    }

    if (!E->cd && n == 16) {
        return 0;
    }

    x = (ntum_erweiterung *)dev->DeviceExtension;
    memset(x, 0, sizeof(*x));
    x->Port.Kind   = NTU_PORT_PLATTE;
    /*  Bei CDs die CdRom-Nummer, nicht n: die Plattenschleife oben setzt n
     *  auch dann auf 0, wenn sie fuer ein CD gar nicht laeuft.  Mit 0
     *  suchte der Haken an IoAssignDriveLetters unter \\Device\\CdRom0 --
     *  das eingebaute CD-Laufwerk -- und hielt dessen D: fuer unseres
     *  (beim Abziehen haette usbnt D: geloescht).  */
    x->Port.Suffix = E->cd ? cdnr : n;
    x->Nummer      = E->cd ? cdnr : n;
    x->Cd          = E->cd;
    x->E           = E;
    KeInitializeSpinLock(&x->Sperre);
    InitializeListHead(&x->Warteschlange);

    dev->Flags         |= DO_DIRECT_IO;
    dev->AlignmentRequirement = FILE_WORD_ALIGNMENT;
    dev->SectorSize     = E->cd ? 2048 : 512;
    dev->Flags         &= ~DO_DEVICE_INITIALIZING;

    /*  Laufwerksbuchstabe.  Vor IoAssignDriveLetters keinen: ein
     *  CD-Laufwerk bekommt dort seinen von NT (es zaehlt in CdRomCount),
     *  und ein Stick darf den eingebauten Laufwerken ihre gewohnten
     *  Buchstaben nicht wegnehmen.  Der Haken klaert danach (s. oben).
     *  Bereit zuerst setzen, dann wartet lesen -- beide verriegelt: so
     *  klaert mindestens einer von beiden, und Vergeben verhindert den
     *  zweiten Buchstaben.  */

    InterlockedExchange(&x->Bereit, 1);
    if (__sync_fetch_and_add(&ntum_hal_wartet, 0) == 0) {
        ntum_buchstabe_klaeren(x, &un);
    } else {
        ntu_printf("umass: Buchstabe nach IoAssignDriveLetters\n");
    }

    E->nt = dev;
    x->PortNr = -1;
    if (E->cd) {
        ntum_port_anlegen(x, E);
    }
    return 1;
}

static void
ntum_nt_abbauen (ntum_einheit *E)
{
    ntum_erweiterung *x;
    PDEVICE_OBJECT    dev = E->nt;
    WCHAR             lname[16];
    UNICODE_STRING    ul;
    KIRQL             alt;

    if (dev == 0) {
        return;
    }

    x = (ntum_erweiterung *)dev->DeviceExtension;

    ntum_port_abbauen(x);

    KeAcquireSpinLock(&x->Sperre, &alt);
    x->E = 0;
    KeReleaseSpinLock(&x->Sperre, alt);

    /*  Ist ein Dateisystem gebunden, soll es beim naechsten Zugriff
     *  pruefen -- und dabei feststellen, dass das Medium fehlt.  So gibt
     *  es den Datentraeger frei, statt mit einem Stick weiterzuarbeiten,
     *  den es nicht mehr gibt.  */

    if (dev->Vpb != 0 && (dev->Vpb->Flags & VPB_MOUNTED)) {
        dev->Flags |= DO_VERIFY_VOLUME;
    }

    if (x->Buchstabe != 0) {
        lname[0] = L'\\'; lname[1] = L'D'; lname[2] = L'o'; lname[3] = L's';
        lname[4] = L'D'; lname[5] = L'e'; lname[6] = L'v'; lname[7] = L'i';
        lname[8] = L'c'; lname[9] = L'e'; lname[10] = L's'; lname[11] = L'\\';
        lname[12] = x->Buchstabe; lname[13] = L':'; lname[14] = 0;
        RtlInitUnicodeString(&ul, lname);
        IoDeleteSymbolicLink(&ul);
    }

    ntu_printf("umass: %c: abgezogen\n", x->Buchstabe ? (char)x->Buchstabe : '?');

    if (!x->Cd) {
        ntum_belegt[x->Nummer] = 0;
    }
    IoDeleteDevice(dev);
    E->nt = 0;
}


/* ====================================================================
 *  Anfragen des Dateisystems
 * ==================================================================== */

static NTSTATUS
ntum_fertig (PIRP irp, NTSTATUS st, ULONG_PTR info)
{
    irp->IoStatus.Status      = st;
    irp->IoStatus.Information = info;
    IoCompleteRequest(irp, (st == STATUS_SUCCESS) ? IO_DISK_INCREMENT : IO_NO_INCREMENT);
    return st;
}

/*  Anfrage an ein Port-Geraet: in die Warteschlange des CD-Geraets.
 *  Sperren immer in der Reihenfolge Port, dann CD (ntum_port_abbauen haelt
 *  nie beide).  */

static NTSTATUS
ntum_port_irp (ntum_erweiterung *px, PIRP irp)
{
    ntum_erweiterung *cdx;
    ntum_einheit     *E;
    KIRQL             a1, a2;

    KeAcquireSpinLock(&px->Sperre, &a1);
    E = px->E;
    if (E == 0 || E->nt == 0) {
        KeReleaseSpinLock(&px->Sperre, a1);
        return ntum_fertig(irp, STATUS_NO_MEDIA_IN_DEVICE, 0);
    }
    cdx = (ntum_erweiterung *)E->nt->DeviceExtension;
    KeAcquireSpinLock(&cdx->Sperre, &a2);
    if (cdx->E == 0) {
        KeReleaseSpinLock(&cdx->Sperre, a2);
        KeReleaseSpinLock(&px->Sperre, a1);
        return ntum_fertig(irp, STATUS_NO_MEDIA_IN_DEVICE, 0);
    }
    IoMarkIrpPending(irp);
    InsertTailList(&cdx->Warteschlange, &irp->Tail.Overlay.ListEntry);
    KeSetEvent(&E->sc->sc_faden.Wake, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&cdx->Sperre, a2);
    KeReleaseSpinLock(&px->Sperre, a1);
    return STATUS_PENDING;
}

NTSTATUS
ntum_irp (PDEVICE_OBJECT dev, PIRP irp)
{
    ntum_erweiterung  *x  = (ntum_erweiterung *)dev->DeviceExtension;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    KIRQL              alt;

    if (x->IstPort) {
        /*  Ein Port liest und schreibt keine Bloecke (wie scsiport).  */
        if (sl->MajorFunction != IRP_MJ_DEVICE_CONTROL) {
            return ntum_fertig(irp, sl->MajorFunction == IRP_MJ_FLUSH_BUFFERS
                                    ? STATUS_SUCCESS : STATUS_INVALID_DEVICE_REQUEST, 0);
        }
        return ntum_port_irp(x, irp);
    }

    if (sl->MajorFunction == IRP_MJ_FLUSH_BUFFERS) {

        /*  Geschrieben wird ohnehin durchgehend -- jede Schreibanfrage
         *  ist fertig, wenn der Stick sie quittiert hat.  */

        return ntum_fertig(irp, STATUS_SUCCESS, 0);
    }

    /*  Dateisysteme pruefen nach einem Wechsel selbst; bis dahin nichts
     *  annehmen, ausser die Anfrage darf ausdruecklich durch.  Ein
     *  durchgereichter SCSI-Befehl gehoert nicht zum Dateisystem -- wie
     *  bei scsiport geht er immer ans Laufwerk (sonst saehe ein Programm
     *  nach einem Medienwechsel nie die UNIT ATTENTION).  */

    if ((dev->Flags & DO_VERIFY_VOLUME) && !(sl->Flags & SL_OVERRIDE_VERIFY_VOLUME) &&
        !(sl->MajorFunction == IRP_MJ_DEVICE_CONTROL &&
          (sl->Parameters.DeviceIoControl.IoControlCode == NTUM_SCSI_PASS_THROUGH ||
           sl->Parameters.DeviceIoControl.IoControlCode == NTUM_SCSI_PASS_THROUGH_DIRECT))) {
        return ntum_fertig(irp, STATUS_VERIFY_REQUIRED, 0);
    }

    KeAcquireSpinLock(&x->Sperre, &alt);

    if (x->E == 0) {
        KeReleaseSpinLock(&x->Sperre, alt);
        return ntum_fertig(irp, STATUS_NO_MEDIA_IN_DEVICE, 0);
    }

    IoMarkIrpPending(irp);
    InsertTailList(&x->Warteschlange, &irp->Tail.Overlay.ListEntry);
    KeSetEvent(&x->E->sc->sc_faden.Wake, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&x->Sperre, alt);

    return STATUS_PENDING;
}

/*  Im Arbeitsfaden: READ TOC fuer IOCTL_CDROM_READ_TOC (Format 0,
 *  MSF-Adressen -- so liefert es cdrom.sys, und so erwartet es CDFS) und
 *  IOCTL_CDROM_GET_LAST_SESSION (Format 1, LBA).  Die Antwort des
 *  Laufwerks hat schon den Aufbau von CDROM_TOC bzw.
 *  CDROM_TOC_SESSION_DATA; sie wird unveraendert weitergereicht.
 *  EJECT/LOAD: START STOP UNIT mit LoEj.  */

/* ====================================================================
 *  Sicher entfernen
 *
 *  NT 4.0 kennt kein "Hardware sicher entfernen".  Das Werkzeug
 *  (USBTASTEN-Menue, "usbgeraet auswerfen X:") schreibt aus, sperrt das
 *  Laufwerk und meldet das Dateisystem ab; dann schickt es
 *  IOCTL_DISK_EJECT_MEDIA.  Hier, im Arbeitsfaden:
 *
 *    1. alles, was vorher in der Warteschlange stand, ist fertig
 *       (der Faden arbeitet der Reihe nach);
 *    2. SYNCHRONIZE CACHE -- der Stick schreibt seinen eigenen Puffer
 *       aus (wer es nicht kann, meldet einen Fehler; das ist harmlos);
 *    3. START STOP UNIT (anhalten, auswerfen) -- viele Sticks lehnen ab,
 *       auch das ist harmlos;
 *    4. "ausgeworfen": ab jetzt geht kein Befehl mehr an das Geraet, auch
 *       nicht die Medienabfrage; Lesen und Schreiben enden mit "kein
 *       Medium", bis es abgezogen und neu angesteckt wird;
 *    5. Meldung an USBTASTEN: erst jetzt "kann herausgezogen werden".
 *
 *  Das Dateisystem: FastFat (NT 4.0 SP6, FatDismountVolume) setzt beim
 *  Abmelden nur seinen Datentraeger auf "schlecht"; VPB_MOUNTED loescht
 *  erst FatCheckForDismount, wenn das letzte Handle zu ist.  Waehrend der
 *  Auswurf ueber dasselbe Handle kommt, steht es also noch.  Deshalb:
 *  erst auswerfen und die Anfrage beantworten, dann bis 5 s warten, bis
 *  VPB_MOUNTED weg ist -- erst dann "kann herausgezogen werden".  Bleibt
 *  es stehen (ein Programm hat das Laufwerk offen, oder jemand hat ohne
 *  Abmelden ausgeworfen), kommt eine Warnung.
 * ==================================================================== */

static void
ntum_auswurf_melden (ntum_einheit *E, int warnung)
{
    char              t[NTUM_MELDUNG];
    ntum_erweiterung *x = E->nt ? (ntum_erweiterung *)E->nt->DeviceExtension : 0;
    char              b = (x && x->Buchstabe) ? (char)x->Buchstabe : '?';

    /*  ausgeworfen:<Buchstabe>|<Name>|<0 = sicher, 1 = noch eingebunden>|<CD>  */
    snprintf(t, sizeof(t), "ausgeworfen:%c|%s|%d|%d", b, E->name, warnung, E->cd);
    ntu_helfer_melden(t);
}

static void
ntum_sicher_entfernen (ntum_einheit *E, PIRP irp)
{
    uint8_t       cdb[10];
    uint32_t      ist = 0;
    int           r1, r2, k;
    PVPB          vpb = E->nt ? E->nt->Vpb : 0;
    LARGE_INTEGER t;

    memset(cdb, 0, sizeof(cdb));
    cdb[0] = 0x35;                                  /* SYNCHRONIZE CACHE(10) */
    r1 = ntum_scsi(E, cdb, 10, 0, NULL, 0, &ist);

    memset(cdb, 0, sizeof(cdb));
    cdb[0] = 0x1B;                                  /* START STOP UNIT */
    cdb[4] = 0x02;                                  /* LoEj, Start = 0 */
    r2 = ntum_scsi(E, cdb, 6, 0, NULL, 0, &ist);

    if (r1 == 2 || E->sc->sc_weg) {
        /*  Transportfehler: schon abgezogen oder haengt.  */
        ntum_fertig(irp, STATUS_IO_DEVICE_ERROR, 0);
        return;
    }

    E->ausgeworfen = 1;
    E->medium      = 0;
    ntum_verify(E);
    ntu_printf("umass: %s: angehalten (Cache %s, Anhalten %s)\n", E->name,
               r1 == 0 ? "ausgeschrieben" : "ohne Befehl",
               r2 == 0 ? "ok" : "abgelehnt");
    ntum_fertig(irp, STATUS_SUCCESS, 0);

    /*  Auf das Aushaengen des Dateisystems warten (s. oben).  Die
     *  Warteschlange dieser Einheit steht so lange -- es kommt ohnehin
     *  nichts mehr durch.  */
    t.QuadPart = -2500000;                          /* 250 ms */
    for (k = 0; k < 20 && vpb != 0 && (vpb->Flags & VPB_MOUNTED) &&
                !E->sc->sc_weg; k += 1) {
        KeDelayExecutionThread(KernelMode, FALSE, &t);
    }
    if (vpb != 0 && (vpb->Flags & VPB_MOUNTED)) {
        ntu_printf("umass: %s: Dateisystem nach 5 s noch eingebunden\n", E->name);
        ntum_auswurf_melden(E, 1);
    } else {
        ntu_printf("umass: %s: sicher entfernt\n", E->name);
        ntum_auswurf_melden(E, 0);
    }
}

/* ====================================================================
 *  Programme sprechen selbst mit dem CD-Laufwerk
 *
 *  Unter NT 4.0 geht das ueber cdrom.sys und scsiport; Kopierschutz,
 *  Brenn- und Auslesewerkzeuge, CD-Spieler nutzen diese Wege.  Hier
 *  dieselben Steuercodes, im Arbeitsfaden ueber denselben Bulk-Only-Kanal
 *  wie alles andere -- der Reihe nach, nie gleichzeitig mit dem
 *  Dateisystem.
 * ==================================================================== */

/*  Befehle, die NICHT durchgereicht werden: alles, was ein Medium
 *  beschreibt, loescht oder die Firmware aendert.  Der Treiber stellt nur
 *  lesende CD-Laufwerke bereit; ein Brenner am Pass-through waere unter
 *  NT 4.0 fuer jeden Benutzer offen (die Geraete haben keine eigene
 *  Zugriffsliste).  Datenausgang nur fuer MODE SELECT (Blockgroesse,
 *  Lesegeschwindigkeit -- aeltere Programme lesen so roh).  */

static int
ntum_durch_erlaubt (const uint8_t *cdb, int raus)
{
    /*  Gesperrt nach dem Befehlscode, gleich in welche Richtung das
     *  Programm die Daten angibt.  Wichtig sind vor allem die ohne
     *  Datenphase (FORMAT UNIT, ERASE, BLANK, CLOSE TRACK, RESERVE TRACK,
     *  REPAIR TRACK): die faengt die Regel "Datenausgang nur fuer MODE
     *  SELECT" unten nicht.  ERASE(10) fehlte bis 2026.12.18.4 -- an einem
     *  USB-Brenner haette jeder Benutzer eine CD-RW loeschen koennen.
     *  Die Schreibbefehle mit Datenphase stehen zusaetzlich hier, damit
     *  sie nicht nur an der Richtungsangabe haengen (ein Programm, das
     *  WRITE mit DataIn = 1 schickt, bekaeme sonst einen verworrenen
     *  Bulk-Only-Ablauf statt einer klaren Absage).  */
    switch (cdb[0]) {
        case 0x04:      /* FORMAT UNIT */
        case 0x0A:      /* WRITE(6) */
        case 0x2A:      /* WRITE(10) */
        case 0x2C:      /* ERASE(10) -- loescht CD-RW, ohne Daten */
        case 0x2E:      /* WRITE AND VERIFY(10) */
        case 0x3B:      /* WRITE BUFFER (Firmware) */
        case 0x3F:      /* WRITE LONG(10) */
        case 0x41:      /* WRITE SAME(10) */
        case 0x53:      /* RESERVE TRACK */
        case 0x54:      /* SEND OPC INFORMATION */
        case 0x58:      /* REPAIR TRACK */
        case 0x5B:      /* CLOSE TRACK/SESSION */
        case 0x5D:      /* SEND CUE SHEET */
        case 0x8A:      /* WRITE(16) */
        case 0x8E:      /* WRITE AND VERIFY(16) */
        case 0x93:      /* WRITE SAME(16) */
        case 0xA1:      /* BLANK */
        case 0xA3:      /* SEND KEY (DVD-Regionalcode: begrenzte Zahl Wechsel) */
        case 0xAA:      /* WRITE(12) */
        case 0xAE:      /* WRITE AND VERIFY(12) */
        case 0xBF:      /* SEND DVD STRUCTURE */
            return 0;
    }
    if (raus && cdb[0] != 0x15 && cdb[0] != 0x55) {     /* MODE SELECT(6/10) */
        return 0;
    }
    return 1;
}

/*  IOCTL_SCSI_PASS_THROUGH und _DIRECT.  Geprueft ist der Aufbau schon in
 *  ntum_ioctl (im Zusammenhang des Aufrufers); bei _DIRECT ist der Puffer
 *  des Programms dort gesperrt und haengt als MDL an der Anfrage.
 *
 *  Wie scsiport: die Anfrage selbst gelingt, wenn der Befehl das Laufwerk
 *  erreicht hat; ob das Laufwerk ihn ausgefuehrt hat, steht in
 *  ScsiStatus (0 gut, 2 CHECK CONDITION) und im Sense.  */

static void
ntum_durchreichen (ntum_einheit *E, PIRP irp, int direkt)
{
    struct ntum_softc *sc = E->sc;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    ULONG              aus = sl->Parameters.DeviceIoControl.OutputBufferLength;
    ntum_spt          *s  = (ntum_spt *)irp->AssociatedIrp.SystemBuffer;
    uint32_t           lang = s->DataTransferLength, ist = 0, n;
    int                raus = (s->DataIn == 0) && lang != 0;
    uint8_t           *daten = 0, st = 0;
    ULONG_PTR          info;

    if (lang != 0) {
        daten = direkt ? (uint8_t *)MmGetSystemAddressForMdl(irp->MdlAddress)
                       : (uint8_t *)s + s->DataBuffer;
        if (daten == 0) {
            ntum_fertig(irp, STATUS_INSUFFICIENT_RESOURCES, 0);
            return;
        }
        if (raus) {
            memcpy(sc->sc_puffer, daten, lang);
        } else {
            memset(sc->sc_puffer, 0, lang);
        }
    }

    sc->sc_sense_n = 0;
    ntum_dg_cdb(s->Cdb[0]);
    if ((n = (uint32_t)ntum_befehl(sc, E->lun, s->Cdb, s->CdbLength, raus, sc->sc_puffer,
                                   lang, &ist, &st)) != 0) {
        ntu_printf("umass: Pass-through %02x: Bulk-Only-Fehler %u (Laenge %u, %s)\n",
                   s->Cdb[0], n, lang, raus ? "raus" : "rein");
        ntum_fertig(irp, sc->sc_weg ? STATUS_DEVICE_DOES_NOT_EXIST
                                    : STATUS_IO_DEVICE_ERROR, 0);
        return;
    }
    if (ist > lang) ist = lang;

    if (st != 0) {
        ntum_sense(E);
    }

    if (lang != 0 && !raus && ist != 0) {
        memcpy(daten, sc->sc_puffer, ist);
    }

    s->ScsiStatus         = st ? 0x02 : 0x00;   /* CHECK CONDITION */
    s->DataTransferLength = ist;

    info = sizeof(*s);
    if (st != 0 && s->SenseInfoLength != 0 && sc->sc_sense_n != 0) {
        n = (s->SenseInfoLength < sc->sc_sense_n) ? s->SenseInfoLength : sc->sc_sense_n;
        memcpy((uint8_t *)s + s->SenseInfoOffset, sc->sc_sense_voll, n);
        s->SenseInfoLength = (UCHAR)n;
        if (s->SenseInfoOffset + n > info) info = s->SenseInfoOffset + n;
    } else {
        s->SenseInfoLength = 0;
    }
    if (!direkt && lang != 0 && !raus && s->DataBuffer + ist > info) {
        info = s->DataBuffer + ist;
    }
    if (info > aus) info = aus;

    ntum_fertig(irp, STATUS_SUCCESS, info);
}

/*  IOCTL_CDROM_RAW_READ: RAW_READ_INFO { DiskOffset (Vielfaches von 2048),
 *  SectorCount, TrackMode } -> je Sektor 2352 Byte, wie cdrom.sys mit
 *  READ CD.  TrackMode 0 YellowMode2, 1 XAForm2, 2 CDDA.  */

static void
ntum_roh_lesen (ntum_einheit *E, PIRP irp)
{
    struct ntum_softc *sc = E->sc;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    uint8_t           *ein = (uint8_t *)irp->AssociatedIrp.SystemBuffer;
    ULONG              aus = sl->Parameters.DeviceIoControl.OutputBufferLength;
    LONGLONG           ab;
    uint32_t           lba, anzahl, modus, stueck, ist = 0, fertig = 0;
    uint8_t           *mem, cdb[12];
    int                r;

    if (sl->Parameters.DeviceIoControl.InputBufferLength < 16 || ein == 0) {
        ntum_fertig(irp, STATUS_INVALID_PARAMETER, 0);
        return;
    }
    memcpy(&ab, ein, 8);
    anzahl = ntum_le32(ein + 8);
    modus  = ntum_le32(ein + 12);

    if (ab < 0 || (ab % 2048) != 0 || modus > 2 || anzahl == 0 ||
        anzahl > 0x7FFFFFFF / NTUM_CD_ROH) {
        ntum_fertig(irp, STATUS_INVALID_PARAMETER, 0);
        return;
    }
    if (aus < anzahl * NTUM_CD_ROH || irp->MdlAddress == 0) {
        ntum_fertig(irp, STATUS_BUFFER_TOO_SMALL, 0);
        return;
    }
    if (!E->medium) {
        ntum_fertig(irp, STATUS_NO_MEDIA_IN_DEVICE, 0);
        return;
    }
    mem = (uint8_t *)MmGetSystemAddressForMdl(irp->MdlAddress);
    if (mem == 0) {
        ntum_fertig(irp, STATUS_INSUFFICIENT_RESOURCES, 0);
        return;
    }
    lba = (uint32_t)(ab / 2048);

    while (anzahl != 0) {
        stueck = NTUM_PUFFER / NTUM_CD_ROH;
        if (stueck > anzahl) stueck = anzahl;

        memset(cdb, 0, sizeof(cdb));
        cdb[0] = 0xBE;                                       /* READ CD */
        cdb[1] = (uint8_t)((modus == 2 ? 1 : modus == 0 ? 3 : 5) << 2);
        cdb[2] = (uint8_t)(lba >> 24); cdb[3] = (uint8_t)(lba >> 16);
        cdb[4] = (uint8_t)(lba >> 8);  cdb[5] = (uint8_t)lba;
        cdb[6] = (uint8_t)(stueck >> 16); cdb[7] = (uint8_t)(stueck >> 8);
        cdb[8] = (uint8_t)stueck;
        cdb[9] = (modus == 2) ? 0x10 : 0xF8;    /* Audio: Nutzdaten; sonst Sync,
                                                    Kopf, Nutzdaten, EDC/ECC */
        r = ntum_scsi(E, cdb, 12, 0, sc->sc_puffer, stueck * NTUM_CD_ROH, &ist);
        if (r != 0 || ist != stueck * NTUM_CD_ROH) {
            break;
        }
        memcpy(mem + fertig, sc->sc_puffer, ist);
        fertig += ist;
        lba    += stueck;
        anzahl -= stueck;
    }

    if (anzahl != 0) {
        ntum_fertig(irp, sc->sc_weg || ntum_leer(sc) ? STATUS_NO_MEDIA_IN_DEVICE
                         : (sc->sc_sense[0] == 0x05) ? STATUS_INVALID_DEVICE_REQUEST
                         : STATUS_IO_DEVICE_ERROR, fertig);
        return;
    }
    ntum_fertig(irp, STATUS_SUCCESS, fertig);
}

/*  IOCTL_CDROM_READ_Q_CHANNEL: CDROM_SUB_Q_DATA_FORMAT { Format, Track }
 *  -> SUB_Q_CURRENT_POSITION (1, 16 Byte), SUB_Q_MEDIA_CATALOG_NUMBER
 *  (2, 24 Byte) oder SUB_Q_TRACK_ISRC (3, 24 Byte).  READ SUB-CHANNEL mit
 *  MSF-Adressen, die Antwort hat schon den Aufbau der Strukturen.  */

static void
ntum_q_kanal (ntum_einheit *E, PIRP irp)
{
    struct ntum_softc *sc = E->sc;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    uint8_t           *p  = (uint8_t *)irp->AssociatedIrp.SystemBuffer;
    ULONG              aus = sl->Parameters.DeviceIoControl.OutputBufferLength;
    uint8_t            cdb[10], format, spur;
    uint32_t           soll, ist = 0;
    int                r;

    if (sl->Parameters.DeviceIoControl.InputBufferLength < 2 || p == 0) {
        ntum_fertig(irp, STATUS_INVALID_PARAMETER, 0);
        return;
    }
    format = p[0];
    spur   = p[1];
    if (format < 1 || format > 3) {
        ntum_fertig(irp, STATUS_INVALID_PARAMETER, 0);
        return;
    }
    soll = (format == 1) ? 16 : 24;
    if (aus < soll) {
        ntum_fertig(irp, STATUS_BUFFER_TOO_SMALL, 0);
        return;
    }
    if (!E->medium) {
        ntum_fertig(irp, STATUS_NO_MEDIA_IN_DEVICE, 0);
        return;
    }

    memset(cdb, 0, sizeof(cdb));
    cdb[0] = 0x42;                                      /* READ SUB-CHANNEL */
    cdb[1] = 0x02;                                      /* MSF */
    cdb[2] = 0x40;                                      /* SubQ */
    cdb[3] = format;
    cdb[6] = spur;
    cdb[8] = (uint8_t)soll;

    memset(sc->sc_puffer, 0, soll);
    r = ntum_scsi(E, cdb, 10, 0, sc->sc_puffer, soll, &ist);
    if (r != 0 || ist < 4) {
        ntum_fertig(irp, ntum_leer(sc) ? STATUS_NO_MEDIA_IN_DEVICE
                                       : STATUS_IO_DEVICE_ERROR, 0);
        return;
    }
    if (ist > soll) ist = soll;
    memcpy(p, sc->sc_puffer, ist);
    ntum_fertig(irp, STATUS_SUCCESS, ist);
}

/*  IOCTL_SCSI_GET_INQUIRY_DATA am Port: SCSI_ADAPTER_BUS_INFO mit einem
 *  Bus und einer Einheit (Pfad 0, Ziel 0, LUN 0, belegt -- ein
 *  Klassentreiber, naemlich wir, hat sie), dahinter die 36 Byte INQUIRY,
 *  frisch vom Laufwerk.
 *    0  NumberOfBuses (1)
 *    4  BusData[0]: NumberOfLogicalUnits, InitiatorBusId, InquiryDataOffset
 *   12  SCSI_INQUIRY_DATA: PathId, TargetId, Lun, DeviceClaimed,
 *       InquiryDataLength, NextInquiryDataOffset (0), InquiryData[36]  */

static void
ntum_port_inquiry (ntum_einheit *E, PIRP irp)
{
    struct ntum_softc *sc = E->sc;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    uint8_t           *p  = (uint8_t *)irp->AssociatedIrp.SystemBuffer;
    ULONG              aus = sl->Parameters.DeviceIoControl.OutputBufferLength;
    uint8_t            cdb[6] = { 0x12, 0, 0, 0, 36, 0 };
    uint32_t           ist = 0;
    const ULONG        groesse = 12 + 12 + 36;

    if (p == 0 || aus < groesse) {
        ntum_fertig(irp, STATUS_BUFFER_TOO_SMALL, 0);
        return;
    }
    memset(sc->sc_puffer, 0, 36);
    if (ntum_scsi(E, cdb, 6, 0, sc->sc_puffer, 36, &ist) != 0 || ist < 5) {
        ntum_fertig(irp, STATUS_IO_DEVICE_ERROR, 0);
        return;
    }
    memset(p, 0, groesse);
    p[0]  = 1;                       /* ein Bus */
    p[4]  = 1;                       /* eine Einheit */
    p[5]  = 7;                       /* Initiator-ID wie bei SCSI ueblich */
    p[8]  = 12;                      /* InquiryDataOffset */
    p[12] = 0; p[13] = 0; p[14] = 0; /* Pfad, Ziel, LUN */
    p[15] = 1;                       /* DeviceClaimed */
    p[16] = 36;                      /* InquiryDataLength */
    memcpy(p + 24, sc->sc_puffer, 36);
    ntum_fertig(irp, STATUS_SUCCESS, groesse);
}

static void
ntum_cd_befehl (ntum_einheit *E, PIRP irp)
{
    struct ntum_softc *sc = E->sc;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    ULONG              code = sl->Parameters.DeviceIoControl.IoControlCode;
    ULONG              aus  = sl->Parameters.DeviceIoControl.OutputBufferLength;
    uint8_t            cdb[10];
    uint32_t           ist = 0, soll;
    int                r;

    memset(cdb, 0, sizeof(cdb));

    if (code == NTUM_SCSI_PASS_THROUGH || code == NTUM_SCSI_PASS_THROUGH_DIRECT) {
        ntum_durchreichen(E, irp, code == NTUM_SCSI_PASS_THROUGH_DIRECT);
        return;
    }
    if (code == NTUM_CD_RAW_READ) {
        ntum_roh_lesen(E, irp);
        return;
    }
    if (code == NTUM_CD_READ_Q_CHANNEL) {
        ntum_q_kanal(E, irp);
        return;
    }
    if (code == NTUM_SCSI_GET_INQUIRY_DATA) {
        ntum_port_inquiry(E, irp);
        return;
    }

    if (code == IOCTL_DISK_EJECT_MEDIA || code == NTUM_STORAGE_EJECT_MEDIA) {
        if (E->cd) {
            code = NTUM_CD_EJECT_MEDIA;     /* CD: Schublade, wie unten */
        } else {
            ntum_sicher_entfernen(E, irp);
            return;
        }
    }

    if (code == NTUM_STORAGE_LOAD_MEDIA) {
        code = NTUM_CD_LOAD_MEDIA;
    }
    if (code == NTUM_CD_EJECT_MEDIA || code == NTUM_CD_LOAD_MEDIA) {
        cdb[0] = 0x1B;                              /* START STOP UNIT */
        cdb[4] = (code == NTUM_CD_EJECT_MEDIA) ? 0x02 : 0x03;
        r = ntum_scsi(E, cdb, 6, 0, NULL, 0, &ist);
        if (code == NTUM_CD_EJECT_MEDIA && r == 0) {
            E->medium = 0;
            ntum_verify(E);
            ntum_auswurf_melden(E, 0);
        }
        ntum_fertig(irp, r == 0 ? STATUS_SUCCESS : STATUS_IO_DEVICE_ERROR, 0);
        return;
    }

    if (!E->medium) {
        ntum_fertig(irp, STATUS_NO_MEDIA_IN_DEVICE, 0);
        return;
    }

    soll = (code == NTUM_CD_READ_TOC) ? NTUM_CD_TOC_GROESSE : 12;
    if (aus < 4) {
        ntum_fertig(irp, STATUS_BUFFER_TOO_SMALL, 0);
        return;
    }
    if (soll > aus) soll = aus;

    cdb[0] = 0x43;                                  /* READ TOC */
    cdb[1] = (code == NTUM_CD_READ_TOC) ? 0x02 : 0x00;   /* MSF */
    cdb[2] = (code == NTUM_CD_READ_TOC) ? 0x00 : 0x01;   /* Format */
    cdb[7] = (uint8_t)(soll >> 8);
    cdb[8] = (uint8_t)soll;

    memset(sc->sc_puffer, 0, soll);
    r = ntum_scsi(E, cdb, 10, 0, sc->sc_puffer, soll, &ist);

    if (r != 0 || ist < 4) {
        ntum_fertig(irp, ntum_leer(sc) ? STATUS_NO_MEDIA_IN_DEVICE
                                       : STATUS_IO_DEVICE_ERROR, 0);
        return;
    }

    if (ist > soll) ist = soll;
    memcpy(irp->AssociatedIrp.SystemBuffer, sc->sc_puffer, ist);
    ntum_fertig(irp, STATUS_SUCCESS, ist);
}

static void
ntum_bearbeiten (ntum_einheit *E, PIRP irp)
{
    struct ntum_softc *sc = E->sc;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    int                schreiben = (sl->MajorFunction == IRP_MJ_WRITE);

    if (sl->MajorFunction == IRP_MJ_DEVICE_CONTROL) {
        ntum_cd_befehl(E, irp);
        return;
    }

    {
    LONGLONG           ab   = schreiben ? sl->Parameters.Write.ByteOffset.QuadPart
                                        : sl->Parameters.Read.ByteOffset.QuadPart;
    ULONG              lang = schreiben ? sl->Parameters.Write.Length
                                        : sl->Parameters.Read.Length;
    uint32_t           bs = E->blockgroesse, lba, bloecke, stueck, fertig = 0;
    uint8_t           *mem;

    if (!E->medium) {
        ntum_fertig(irp, STATUS_NO_MEDIA_IN_DEVICE, 0);
        return;
    }

    if (schreiben && E->schreibschutz) {
        ntum_fertig(irp, STATUS_MEDIA_WRITE_PROTECTED, 0);
        return;
    }

    if ((ab % bs) != 0 || (lang % bs) != 0 || ab < 0 ||
        (ULONGLONG)ab + lang > (ULONGLONG)E->part_laenge * bs) {
        ntum_fertig(irp, STATUS_INVALID_PARAMETER, 0);
        return;
    }

    if (lang == 0) {
        ntum_fertig(irp, STATUS_SUCCESS, 0);
        return;
    }

    mem = (uint8_t *)MmGetSystemAddressForMdl(irp->MdlAddress);

    if (mem == 0) {
        ntum_fertig(irp, STATUS_INSUFFICIENT_RESOURCES, 0);
        return;
    }

    lba     = E->part_start + (uint32_t)(ab / bs);
    bloecke = lang / bs;

    while (bloecke != 0) {

        stueck = (bloecke > NTUM_PUFFER / bs) ? NTUM_PUFFER / bs : bloecke;

        if (schreiben) {
            memcpy(sc->sc_puffer, mem + fertig, stueck * bs);
            if (!ntum_schreiben(E, lba, stueck, sc->sc_puffer)) break;
        } else {
            if (!ntum_lesen(E, lba, stueck, sc->sc_puffer)) break;
            memcpy(mem + fertig, sc->sc_puffer, stueck * bs);
        }

        lba     += stueck;
        bloecke -= stueck;
        fertig  += stueck * bs;
    }

    if (bloecke != 0) {

        /*  Medium weg (Karte gezogen) oder Geraet weg: das Dateisystem
         *  soll pruefen.  Ein gewoehnlicher Lesefehler bleibt ein
         *  Lesefehler.  */

        NTSTATUS st = STATUS_IO_DEVICE_ERROR;

        if (sc->sc_weg || ntum_leer(sc)) {
            E->medium = 0;
            ntum_verify(E);
            st = STATUS_NO_MEDIA_IN_DEVICE;
        } else if (sc->sc_sense[0] == 0x06) {
            ntum_medium(E, E->cd);
            E->nt->Flags |= DO_VERIFY_VOLUME;
            st = STATUS_VERIFY_REQUIRED;
        } else if (sc->sc_sense[0] == 0x07) {
            st = STATUS_MEDIA_WRITE_PROTECTED;
        }

        ntum_fertig(irp, st, fertig);
        return;
    }

    ntum_fertig(irp, STATUS_SUCCESS, lang);
    }
}

/*  Im Zusammenhang des Aufrufers (PASSIVE_LEVEL): Aufbau einer
 *  SCSI_PASS_THROUGH(_DIRECT)-Anfrage pruefen, wie scsiport es tut.
 *  Bei _DIRECT den Puffer des Programms sperren; die MDL haengt danach an
 *  irp->MdlAddress, und der E/A-Verwalter gibt sie beim Abschliessen
 *  selbst wieder frei (MmUnlockPages, IoFreeMdl).  */

/* --------------------------------------------------------------------
 *  Diagnose-Zaehlung
 * -------------------------------------------------------------------- */

/*  Die Sperre braucht kein KeInitializeSpinLock: ein KSPIN_LOCK ist ein
 *  Wort, 0 heisst frei, und die statische Variable beginnt mit 0.  */
static void
ntum_dg_init (void)
{
    ntum_dg.Fassung = 1;
}

static void
ntum_dg_code (ULONG code, ULONG wo, NTSTATUS st)
{
    KIRQL alt;
    ULONG i;

    ntum_dg_init();
    KeAcquireSpinLock(&ntum_dg_sperre, &alt);
    for (i = 0; i < ntum_dg.Codes; i += 1) {
        if (ntum_dg.E[i].Code == code && ntum_dg.E[i].Wo == wo) break;
    }
    if (i == ntum_dg.Codes) {
        if (i < NTUM_DIAG_CODES) {
            ntum_dg.E[i].Code = code;
            ntum_dg.E[i].Wo   = wo;
            ntum_dg.Codes    += 1;
        } else {
            ntum_dg.Verloren += 1;
            KeReleaseSpinLock(&ntum_dg_sperre, alt);
            return;
        }
    }
    ntum_dg.E[i].Anzahl  += 1;
    ntum_dg.E[i].Letzter  = st;
    KeReleaseSpinLock(&ntum_dg_sperre, alt);
}

static void
ntum_dg_cdb (uint8_t op)
{
    ntum_dg_init();
    InterlockedIncrement((PLONG)&ntum_dg.Cdb[op]);
}

void
ntum_diag_oeffnen (PDEVICE_OBJECT dev)
{
    ntum_erweiterung *x = (ntum_erweiterung *)dev->DeviceExtension;

    ntum_dg_init();
    if (x->IstPort) {
        InterlockedIncrement((PLONG)&ntum_dg.Oeffnen[1]);
    } else if (x->Cd) {
        InterlockedIncrement((PLONG)&ntum_dg.Oeffnen[0]);
    }
}

/*  Obergrenze fuer Zeiger aus dem Benutzerbereich: MmUserProbeAddress
 *  ueber den Einfuhreintrag, wie bei HalDispatchTable (s. dort) -- ein
 *  Datenexport ohne dllimport laese mit unserer Einfuhrbibliothek die
 *  Bytes des Sprungstuecks.  __imp__MmUserProbeAddress zeigt nach dem
 *  Laden auf die Kernvariable (ULONG).  */
extern ULONG *_imp__MmUserProbeAddress;
#define NTUM_BENUTZER_GRENZE  (*_imp__MmUserProbeAddress)

typedef struct ntum_sperren_arg {
    PMDL            mdl;
    KPROCESSOR_MODE modus;
    LOCK_OPERATION  art;
} ntum_sperren_arg;

static void __stdcall
ntum_sperren (void *a)
{
    ntum_sperren_arg *s = (ntum_sperren_arg *)a;
    MmProbeAndLockPages(s->mdl, s->modus, s->art);
}

static NTSTATUS
ntum_durch_pruefen (PIRP irp, PIO_STACK_LOCATION sl, int direkt)
{
    ULONG     ein = sl->Parameters.DeviceIoControl.InputBufferLength;
    ULONG     aus = sl->Parameters.DeviceIoControl.OutputBufferLength;
    ntum_spt *s   = (ntum_spt *)irp->AssociatedIrp.SystemBuffer;
    ULONG     lang;
    int       raus;

    if (s == 0 || ein < sizeof(*s) || s->Length != sizeof(*s)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (aus < sizeof(*s)) {
        return STATUS_BUFFER_TOO_SMALL;
    }
    if (s->CdbLength == 0 || s->CdbLength > 16 || s->DataIn > 2) {
        return STATUS_INVALID_PARAMETER;
    }
    lang = s->DataTransferLength;
    raus = (s->DataIn == 0) && lang != 0;
    if (lang > NTUM_PUFFER) {
        return STATUS_INVALID_PARAMETER;
    }
    if (s->SenseInfoLength != 0 &&
        (s->SenseInfoOffset < sizeof(*s) ||
         s->SenseInfoOffset > aus || s->SenseInfoLength > aus - s->SenseInfoOffset)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!ntum_durch_erlaubt(s->Cdb, raus)) {
        ntu_printf("umass: Pass-through: Befehl %02x abgewiesen (schreibt/Firmware)\n", s->Cdb[0]);
        return STATUS_ACCESS_DENIED;
    }
    if (lang == 0) {
        return STATUS_SUCCESS;
    }

    if (!direkt) {
        /*  Daten im selben Puffer hinter dem Kopf: rein -> in den
         *  Ausgabepuffer, raus -> aus dem Eingabepuffer.  */
        ULONG grenze = raus ? ein : aus;
        if (s->DataBuffer < sizeof(*s) || s->DataBuffer > grenze ||
            lang > grenze - s->DataBuffer) {
            return STATUS_INVALID_PARAMETER;
        }
        return STATUS_SUCCESS;
    }

    {
        ntum_sperren_arg a;
        ULONG_PTR        va = s->DataBuffer;

        if (irp->RequestorMode != KernelMode &&
            (va + lang < va || va + lang > (ULONG_PTR)NTUM_BENUTZER_GRENZE)) {
            return STATUS_INVALID_USER_BUFFER;
        }
        if (irp->MdlAddress != 0) {
            return STATUS_INVALID_PARAMETER;
        }
        a.mdl = IoAllocateMdl((PVOID)va, lang, FALSE, FALSE, irp);
        if (a.mdl == 0) {
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        a.modus = irp->RequestorMode;
        a.art   = raus ? IoReadAccess : IoWriteAccess;
        if (ntu_geschuetzt(ntum_sperren, &a) != 0) {
            /*  Ungueltiger Zeiger: MmProbeAndLockPages hat nichts gesperrt.  */
            irp->MdlAddress = 0;
            IoFreeMdl(a.mdl);
            return STATUS_INVALID_USER_BUFFER;
        }
    }
    return STATUS_SUCCESS;
}

static NTSTATUS ntum_ioctl_innen (PDEVICE_OBJECT dev, PIRP irp);

NTSTATUS
ntum_ioctl (PDEVICE_OBJECT dev, PIRP irp)
{
    ntum_erweiterung  *x   = (ntum_erweiterung *)dev->DeviceExtension;
    PIO_STACK_LOCATION sl  = IoGetCurrentIrpStackLocation(irp);
    ULONG              code = sl->Parameters.DeviceIoControl.IoControlCode;
    ULONG              aus  = sl->Parameters.DeviceIoControl.OutputBufferLength;
    ULONG              wo   = x->IstPort ? 1 : x->Cd ? 0 : 2;
    NTSTATUS           st;
    KIRQL              alt;

    if (code == NTUM_DIAG_HOLEN) {
        if (aus < sizeof(ntum_diag) || irp->AssociatedIrp.SystemBuffer == 0) {
            return ntum_fertig(irp, STATUS_BUFFER_TOO_SMALL, 0);
        }
        ntum_dg_init();
        KeAcquireSpinLock(&ntum_dg_sperre, &alt);
        memcpy(irp->AssociatedIrp.SystemBuffer, &ntum_dg, sizeof(ntum_diag));
        KeReleaseSpinLock(&ntum_dg_sperre, alt);
        return ntum_fertig(irp, STATUS_SUCCESS, sizeof(ntum_diag));
    }
    if (code == NTUM_DIAG_NULL) {
        ntum_dg_init();
        KeAcquireSpinLock(&ntum_dg_sperre, &alt);
        memset(&ntum_dg, 0, sizeof(ntum_dg));
        ntum_dg.Fassung = 1;
        KeReleaseSpinLock(&ntum_dg_sperre, alt);
        return ntum_fertig(irp, STATUS_SUCCESS, 0);
    }

    /*  Status merken, BEVOR die Anfrage abgeschlossen ist -- danach darf
     *  das IRP nicht mehr angefasst werden.  STATUS_PENDING heisst: in der
     *  Warteschlange, das Ergebnis kommt aus dem Arbeitsfaden.  */
    st = ntum_ioctl_innen(dev, irp);
    ntum_dg_code(code, wo, st);
    return st;
}

/*  IOCTL_SCSI_GET_CAPABILITIES: IO_SCSI_CAPABILITIES (23 Byte Inhalt, 24
 *  mit Fuellung).  Am Port und -- wie cdrom.sys, das den Code an den Port
 *  weiterreicht -- am Laufwerk.  */

static NTSTATUS
ntum_faehigkeiten (PIRP irp, PVOID p, ULONG aus)
{
    UCHAR c[24];
    ULONG n;

    if (p == 0 || aus < 23) {
        return ntum_fertig(irp, STATUS_BUFFER_TOO_SMALL, 0);
    }
    memset(c, 0, sizeof(c));
    ((ULONG *)c)[0] = 24;                           /* Length */
    ((ULONG *)c)[1] = NTUM_PUFFER;                  /* MaximumTransferLength */
    ((ULONG *)c)[2] = NTUM_PUFFER / PAGE_SIZE + 1;  /* MaximumPhysicalPages */
    c[22] = 1;                                      /* AdapterUsesPio */
    n = (aus < sizeof(c)) ? aus : sizeof(c);
    memcpy(p, c, n);
    return ntum_fertig(irp, STATUS_SUCCESS, n);
}

static NTSTATUS
ntum_ioctl_innen (PDEVICE_OBJECT dev, PIRP irp)
{
    ntum_erweiterung  *x  = (ntum_erweiterung *)dev->DeviceExtension;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    ULONG              aus = sl->Parameters.DeviceIoControl.OutputBufferLength;
    PVOID              p   = irp->AssociatedIrp.SystemBuffer;
    ntum_einheit      *E;
    uint32_t           bloecke, start, laenge, bs;
    uint8_t            typ, lun;
    int                schutz, medium;
    KIRQL              alt;

    /*  Die Werte unter der Sperre abgreifen -- danach darf das softc weg
     *  sein, ohne dass hier etwas zeigt.  */

    KeAcquireSpinLock(&x->Sperre, &alt);
    E = x->E;
    medium  = (E != 0) && E->medium && !E->sc->sc_weg;
    bloecke = E ? E->bloecke : 0;
    start   = E ? E->part_start : 0;
    laenge  = E ? E->part_laenge : 0;
    bs      = E ? E->blockgroesse : 512;
    typ     = E ? E->part_typ : 0;
    schutz  = E ? E->schreibschutz : 0;
    lun     = E ? E->lun : 0;
    KeReleaseSpinLock(&x->Sperre, alt);

    if (x->IstPort) {

        /*  Port-Geraet: nur, was scsiport an \\.\ScsiN: beantwortet.  */

        switch (sl->Parameters.DeviceIoControl.IoControlCode) {

            case NTUM_SCSI_GET_CAPABILITIES:
                return ntum_faehigkeiten(irp, p, aus);

            case NTUM_SCSI_RESCAN_BUS:
                return ntum_fertig(irp, STATUS_SUCCESS, 0);

            case NTUM_SCSI_GET_INQUIRY_DATA:
                return ntum_irp(dev, irp);

            case NTUM_SCSI_PASS_THROUGH:
            case NTUM_SCSI_PASS_THROUGH_DIRECT: {
                ntum_spt *s = (ntum_spt *)p;
                NTSTATUS  st;
                if (s != 0 && sl->Parameters.DeviceIoControl.InputBufferLength >= sizeof(*s) &&
                    (s->PathId != 0 || s->TargetId != 0 || s->Lun != 0)) {
                    /*  Nur Pfad 0, Ziel 0, LUN 0 gibt es.  */
                    return ntum_fertig(irp, STATUS_INVALID_PARAMETER, 0);
                }
                st = ntum_durch_pruefen(irp, sl, sl->Parameters.DeviceIoControl.IoControlCode
                                                 == NTUM_SCSI_PASS_THROUGH_DIRECT);
                if (st != STATUS_SUCCESS) {
                    return ntum_fertig(irp, st, 0);
                }
                return ntum_irp(dev, irp);
            }

            default:
                return ntum_fertig(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
        }
    }

    switch (sl->Parameters.DeviceIoControl.IoControlCode) {

        /*  CD/DVD -- Befehle an das Laufwerk gehen durch den Arbeitsfaden.  */

        case NTUM_CD_READ_TOC:
        case NTUM_CD_GET_LAST_SESSION:
        case NTUM_CD_EJECT_MEDIA:
        case NTUM_CD_LOAD_MEDIA:
        case NTUM_STORAGE_LOAD_MEDIA:
        case NTUM_CD_RAW_READ:
        case NTUM_CD_READ_Q_CHANNEL:
            if (!x->Cd) {
                return ntum_fertig(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
            }
            return ntum_irp(dev, irp);

        /*  Durchreichen: nur CD-Laufwerke (s. ntum_durch_erlaubt).  */
        case NTUM_SCSI_PASS_THROUGH:
        case NTUM_SCSI_PASS_THROUGH_DIRECT: {
            NTSTATUS st;
            if (!x->Cd) {
                return ntum_fertig(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
            }
            st = ntum_durch_pruefen(irp, sl, sl->Parameters.DeviceIoControl.IoControlCode
                                             == NTUM_SCSI_PASS_THROUGH_DIRECT);
            if (st != STATUS_SUCCESS) {
                return ntum_fertig(irp, st, 0);
            }
            return ntum_irp(dev, irp);
        }

        case NTUM_SCSI_GET_CAPABILITIES:
            if (!x->Cd) {
                return ntum_fertig(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
            }
            return ntum_faehigkeiten(irp, p, aus);

        case NTUM_SCSI_GET_ADDRESS: {
            /*  SCSI_ADDRESS { Length, PortNumber, PathId, TargetId, Lun }  */
            uint8_t *a = (uint8_t *)p;
            if (!x->Cd) {
                return ntum_fertig(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
            }
            if (aus < 8) {
                return ntum_fertig(irp, STATUS_BUFFER_TOO_SMALL, 0);
            }
            memset(a, 0, 8);
            a[0] = 8;
            {
                LONG pn = x->PortNr;
                /*  Mit Port-Geraet: dessen Nummer, LUN 0 (so steht es in
                 *  seinem GET_INQUIRY_DATA).  Ohne: Nummer ausserhalb.  */
                a[4] = (uint8_t)(pn >= 0 ? pn : (LONG)(NTUM_SCSI_PORT_BASIS + x->Nummer));
                a[7] = (pn >= 0) ? 0 : lun;
            }
            return ntum_fertig(irp, STATUS_SUCCESS, 8);
        }

        /*  Sicher entfernen.  Durch die Warteschlange, nicht hier: der
         *  Arbeitsfaden arbeitet die Auftraege der Reihe nach ab, also ist
         *  jedes vorher gestellte Lesen und Schreiben fertig, wenn der
         *  Auswurf drankommt (ntum_cd_befehl).  */
        case IOCTL_DISK_EJECT_MEDIA:
        case NTUM_STORAGE_EJECT_MEDIA:
            if (!medium) {
                return ntum_fertig(irp, STATUS_NO_MEDIA_IN_DEVICE, 0);
            }
            return ntum_irp(dev, irp);

        case NTUM_CD_GET_DRIVE_GEOMETRY: {

            DISK_GEOMETRY *g = (DISK_GEOMETRY *)p;

            if (aus < sizeof(*g)) {
                return ntum_fertig(irp, STATUS_BUFFER_TOO_SMALL, 0);
            }
            if (!medium) {
                return ntum_fertig(irp, STATUS_NO_MEDIA_IN_DEVICE, 0);
            }
            g->MediaType          = RemovableMedia;
            g->TracksPerCylinder  = 64;             /* wie cdrom.sys */
            g->SectorsPerTrack    = 32;
            g->BytesPerSector     = 2048;
            g->Cylinders.QuadPart = (bloecke / (64 * 32)) ? (bloecke / (64 * 32)) : 1;
            return ntum_fertig(irp, STATUS_SUCCESS, sizeof(*g));
        }

        case NTUM_CD_CHECK_VERIFY:
        case IOCTL_DISK_CHECK_VERIFY:
        case NTUM_STORAGE_CHECK_VERIFY:
        case NTUM_STORAGE_CHECK_VERIFY2:

            /*  Wie disk.sys: steht DO_VERIFY_VOLUME, erst "Pruefung
             *  noetig" -- nur daran merkt das Dateisystem einen Wechsel.  */

            if ((dev->Flags & DO_VERIFY_VOLUME) &&
                !(sl->Flags & SL_OVERRIDE_VERIFY_VOLUME)) {
                return ntum_fertig(irp, STATUS_VERIFY_REQUIRED, 0);
            }

            if (!medium) {
                return ntum_fertig(irp, STATUS_NO_MEDIA_IN_DEVICE, 0);
            }
            return ntum_fertig(irp, STATUS_SUCCESS, 0);

        case IOCTL_DISK_GET_DRIVE_GEOMETRY: {

            DISK_GEOMETRY *g = (DISK_GEOMETRY *)p;

            if (aus < sizeof(*g)) {
                return ntum_fertig(irp, STATUS_BUFFER_TOO_SMALL, 0);
            }
            if (!medium) {
                return ntum_fertig(irp, STATUS_NO_MEDIA_IN_DEVICE, 0);
            }

            /*  Eine erfundene, aber uebliche Geometrie: 255 Koepfe,
             *  63 Sektoren.  Das Dateisystem braucht davon nur die
             *  Sektorgroesse und dass die Rechnung aufgeht.  */

            g->MediaType         = RemovableMedia;
            g->TracksPerCylinder = 255;
            g->SectorsPerTrack   = 63;
            g->BytesPerSector    = bs;
            g->Cylinders.QuadPart = (bloecke / (255 * 63)) ? (bloecke / (255 * 63)) : 1;
            return ntum_fertig(irp, STATUS_SUCCESS, sizeof(*g));
        }

        case IOCTL_DISK_GET_PARTITION_INFO: {

            PARTITION_INFORMATION *pi = (PARTITION_INFORMATION *)p;

            if (aus < sizeof(*pi)) {
                return ntum_fertig(irp, STATUS_BUFFER_TOO_SMALL, 0);
            }
            if (!medium) {
                return ntum_fertig(irp, STATUS_NO_MEDIA_IN_DEVICE, 0);
            }

            memset(pi, 0, sizeof(*pi));
            pi->StartingOffset.QuadPart  = (LONGLONG)start * bs;
            pi->PartitionLength.QuadPart = (LONGLONG)laenge * bs;
            pi->HiddenSectors            = start;
            pi->PartitionNumber          = 1;
            pi->PartitionType            = typ;
            pi->BootIndicator            = FALSE;
            pi->RecognizedPartition      = TRUE;
            pi->RewritePartition         = FALSE;
            return ntum_fertig(irp, STATUS_SUCCESS, sizeof(*pi));
        }

        case IOCTL_DISK_IS_WRITABLE:
            if (!medium) {
                return ntum_fertig(irp, STATUS_NO_MEDIA_IN_DEVICE, 0);
            }
            return ntum_fertig(irp, schutz ? STATUS_MEDIA_WRITE_PROTECTED
                                           : STATUS_SUCCESS, 0);

        case NTUM_CD_MEDIA_REMOVAL:
        case NTUM_CD_RESERVE:
        case NTUM_CD_RELEASE:
        case NTUM_CD_FIND_NEW_DEVICES:
        case NTUM_STORAGE_MEDIA_REMOVAL:
        case NTUM_STORAGE_RESERVE:
        case NTUM_STORAGE_RELEASE:
        case NTUM_STORAGE_FIND_NEW_DEVICES:
            return ntum_fertig(irp, STATUS_SUCCESS, 0);

        case IOCTL_DISK_VERIFY:
        case IOCTL_DISK_SET_PARTITION_INFO:
        case IOCTL_DISK_MEDIA_REMOVAL:
            return ntum_fertig(irp, medium ? STATUS_SUCCESS
                                           : STATUS_NO_MEDIA_IN_DEVICE, 0);

        default:
            return ntum_fertig(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
}


/* ====================================================================
 *  Der Arbeitsfaden
 * ==================================================================== */

static int
ntum_max_lun (struct ntum_softc *sc)
{
    struct usb_device_request r;
    uint8_t                   n = 0;

    /*  GET MAX LUN (Klassenanfrage FE).  Geraete mit nur einer LUN
     *  duerfen die Anfrage sperren -- dann ist es eben eine.  */

    r.bmRequestType = UT_READ_CLASS_INTERFACE;
    r.bRequest      = 0xFE;
    USETW(r.wValue,  0);
    USETW(r.wIndex,  sc->sc_iface_no);
    USETW(r.wLength, 1);

    if (usbd_do_request_flags(sc->sc_udev, NULL, &r, &n, 0, NULL, 2000) != 0) {
        n = 0;
    }

    return (n < NTUM_MAX_LUN) ? n + 1 : NTUM_MAX_LUN;
}

/*  Im Leerlauf: Karte eingelegt, entnommen, gewechselt?  */

static void
ntum_pruefen (ntum_einheit *E)
{
    struct ntum_softc *sc = E->sc;
    uint8_t            cdb[6];
    uint32_t           ist;
    int                r;

    if (E->ausgeworfen) {
        return;             /* sicher entfernt: kein Befehl mehr ans Geraet */
    }

    memset(cdb, 0, sizeof(cdb));
    r = ntum_scsi(E, cdb, 6, 0, NULL, 0, &ist);


    if (r == 2 || sc->sc_weg) {
        return;                         /* Transport -- abziehen regelt das */
    }

    if (r == 0) {
        if (!E->medium && ntum_medium(E, 0)) {
            ntum_verify(E);
            ntum_bericht(E, "eingelegt");
        }
        return;
    }

    if (sc->sc_sense[0] == 0x06) {

        /*  UNIT ATTENTION: das Medium ist neu oder gewechselt -- auch
         *  wenn es zwischen zwei Abfragen herausgenommen und ein anderes
         *  hineingesteckt wurde.  Neu einlesen und pruefen lassen.  */

        int      vorher = E->medium;
        uint32_t alt    = E->bloecke;

        /*  CD/DVD: geduldig -- ein Laufwerk, das nach einer Pause anlaeuft,
         *  meldet erst UNIT ATTENTION und dann sekundenlang "wird bereit".
         *  Gleiche Groesse wie vorher: dieselbe Scheibe, nichts pruefen
         *  (sonst gibt CDFS mitten im Setup den Datentraeger auf).  */

        ntum_medium(E, E->cd);

        if (E->cd && vorher && E->medium && E->bloecke == alt) {
            return;
        }
        ntum_verify(E);

        /*  Nach dem Einlesen sagen, was es wirklich war -- QEMU meldet
         *  auch beim blossen Entnehmen zuerst UNIT ATTENTION.  */

        ntum_bericht(E, !E->medium ? "entnommen" :
                        vorher     ? "gewechselt" : "eingelegt");
        return;
    }

    if (ntum_leer(sc) && E->medium) {
        E->medium = 0;
        ntum_verify(E);
        ntum_bericht(E, "entnommen");
    }
}

static int
ntum_einen_bearbeiten (ntum_einheit *E)
{
    ntum_erweiterung *x;
    PLIST_ENTRY       e;
    KIRQL             alt;

    if (E->nt == 0) {
        return 0;
    }

    x = (ntum_erweiterung *)E->nt->DeviceExtension;

    KeAcquireSpinLock(&x->Sperre, &alt);
    e = IsListEmpty(&x->Warteschlange) ? 0 : RemoveHeadList(&x->Warteschlange);
    KeReleaseSpinLock(&x->Sperre, alt);

    if (e == 0) {
        return 0;
    }

    {
        PIRP irp = CONTAINING_RECORD(e, IRP, Tail.Overlay.ListEntry);

        if (E->sc->sc_faden.Stop || E->sc->sc_weg) {
            ntum_fertig(irp, STATUS_NO_MEDIA_IN_DEVICE, 0);
        } else {
            ntum_bearbeiten(E, irp);
        }
    }

    return 1;
}

static VOID
ntum_faden (PVOID ctx)
{
    struct ntum_softc *sc = (struct ntum_softc *)ctx;
    LARGE_INTEGER      takt;
    int                k;

    ntu_wart_name("umass");

    sc->sc_anzahl = ntum_max_lun(sc);

    /*  Jede Einheit bekommt ein Laufwerk, auch ohne Medium -- ein leerer
     *  Kartenschacht hat seinen Buchstaben, und "kein Datentraeger" ist
     *  die richtige Antwort, bis eine Karte steckt.  */

    for (k = 0; k < sc->sc_anzahl && !sc->sc_weg; k += 1) {

        ntum_einheit *E = &sc->sc_e[k];

        E->sc  = sc;
        E->lun = (uint8_t)k;

        ntum_medium(E, k == 0);         /* Geduld nur beim ersten */

        if (ntum_nt_anlegen(E)) {
            ntum_bericht(E, "=");
        }
    }

    if (sc->sc_anzahl > 1) {
        ntu_printf("umass: %d Einheiten (Kartenleser mit %d Schaechten)\n",
                   sc->sc_anzahl, sc->sc_anzahl);
    }

    takt.QuadPart = -2LL * 10000000LL;   /* zwei Sekunden */

    while (!sc->sc_faden.Stop) {

        NTSTATUS w = KeWaitForSingleObject(&sc->sc_faden.Wake, Executive,
                                           KernelMode, FALSE, &takt);
        int gearbeitet = 0, weiter;

        /*  Reihum je Einheit eine Anfrage -- so kommt kein Schacht zu
         *  kurz, wenn auf einem anderen gerade viel kopiert wird.  */

        do {
            weiter = 0;
            for (k = 0; k < sc->sc_anzahl; k += 1) {
                if (ntum_einen_bearbeiten(&sc->sc_e[k])) {
                    weiter = 1;
                    gearbeitet = 1;
                }
            }
        } while (weiter && !sc->sc_faden.Stop);

        if (w == STATUS_TIMEOUT && !gearbeitet && !sc->sc_faden.Stop &&
            !sc->sc_weg) {
            for (k = 0; k < sc->sc_anzahl; k += 1) {
                ntum_pruefen(&sc->sc_e[k]);
            }
        }
    }

    /*  Was noch wartet, als abgezogen zurueckgeben.  */

    for (k = 0; k < sc->sc_anzahl; k += 1) {
        while (ntum_einen_bearbeiten(&sc->sc_e[k])) {
            ;
        }
    }
}


/* ====================================================================
 *  probe, attach, detach
 * ==================================================================== */

static const struct usb_config ntum_konfig[NTUM_N] = {
    [NTUM_AUS] = {
        .type      = UE_BULK,
        .endpoint  = UE_ADDR_ANY,
        .direction = UE_DIR_OUT,
        .bufsize   = NTUM_PUFFER,
        .flags     = { .proxy_buffer = 1, .pipe_bof = 1 },
        .callback  = &ntum_rueckruf,
        .timeout   = NTUM_ZEIT_DATEN,
    },
    [NTUM_EIN] = {
        .type      = UE_BULK,
        .endpoint  = UE_ADDR_ANY,
        .direction = UE_DIR_IN,
        .bufsize   = NTUM_PUFFER,
        .flags     = { .proxy_buffer = 1, .short_xfer_ok = 1, .pipe_bof = 1 },
        .callback  = &ntum_rueckruf,
        .timeout   = NTUM_ZEIT_DATEN,
    },
};

static int
ntum_probe (device_t dev)
{
    struct usb_attach_arg *uaa = device_get_ivars(dev);

    if (uaa->usb_mode != USB_MODE_HOST || uaa->iface == 0) {
        return ENXIO;
    }

    /*  Massenspeicher, Bulk-Only.  Unterklasse 06 (SCSI) ist der
     *  Normalfall; 05 (SFF-8070i) und 02 (ATAPI) sprechen bei Sticks und
     *  Kartenlesern in der Praxis dieselben Befehle.  CBI (Protokoll 00
     *  und 01, alte Diskettenlaufwerke) bleibt bei der allgemeinen
     *  Bereitstellung.  */

    if (uaa->info.bInterfaceClass == UICLASS_MASS &&
        uaa->info.bInterfaceProtocol == 0x50 &&
        (uaa->info.bInterfaceSubClass == 0x06 ||
         uaa->info.bInterfaceSubClass == 0x05 ||
         uaa->info.bInterfaceSubClass == 0x02)) {
        return BUS_PROBE_DEFAULT;
    }

    return ENXIO;
}

static int
ntum_attach (device_t dev)
{
    struct ntum_softc     *sc  = device_get_softc(dev);
    struct usb_attach_arg *uaa = device_get_ivars(dev);
    usb_error_t            err;

    InterlockedIncrement((PLONG)&ntum_angehaengt);

    sc->sc_dev         = dev;
    sc->sc_udev        = uaa->device;
    sc->sc_iface_index = uaa->info.bIfaceIndex;
    sc->sc_iface_no    = uaa->info.bIfaceNum;

    device_set_desc(dev, "USB-Massenspeicher");
    mtx_init(&sc->sc_mtx, "umass", NULL, MTX_DEF);
    cv_init(&sc->sc_cv, "umass");

    sc->sc_puffer = (uint8_t *)ntu_malloc(NTUM_PUFFER, 0);

    if (sc->sc_puffer == 0) {
        goto weg;
    }

    err = usbd_transfer_setup(sc->sc_udev, &sc->sc_iface_index, sc->sc_xfer,
                              ntum_konfig, NTUM_N, sc, &sc->sc_mtx);

    if (err != 0) {
        device_printf(dev, "usbd_transfer_setup: %s\n", usbd_errstr(err));
        goto weg;
    }

    /*  Die Einrichtung des Mediums dauert -- bis zu zehn Sekunden, bis
     *  ein Stick bereit ist.  Das gehoert nicht in attach, das im
     *  Aufzaehlungsfaden laeuft und alle anderen Geraete aufhielte.  */

    if (!NT_SUCCESS(ntu_thread_start(&sc->sc_faden, ntum_faden, sc, "umass"))) {
        usbd_transfer_unsetup(sc->sc_xfer, NTUM_N);
        goto weg;
    }

    return 0;

weg:
    if (sc->sc_puffer != 0) {
        ntu_free(sc->sc_puffer);
    }
    cv_destroy(&sc->sc_cv);
    mtx_destroy(&sc->sc_mtx);
    return ENXIO;
}

static int
ntum_detach (device_t dev)
{
    struct ntum_softc *sc = device_get_softc(dev);

    /*  Reihenfolge:
     *    1. als weg markieren und laufende Uebertragungen abbrechen --
     *       der Faden kommt dann aus seinem Warten zurueck, statt bis zum
     *       Zeitlimit zu haengen;
     *    2. den Faden anhalten; er gibt Wartendes als "kein Medium"
     *       zurueck;
     *    3. das NT-Geraet abbauen (Bruecke kappen, Buchstabe weg);
     *    4. die Uebertragungen abbauen.  */

    mtx_lock(&sc->sc_mtx);
    sc->sc_weg = 1;
    usbd_transfer_stop(sc->sc_xfer[NTUM_AUS]);
    usbd_transfer_stop(sc->sc_xfer[NTUM_EIN]);
    sc->sc_auftrag.fertig = 1;
    sc->sc_auftrag.fehler = USB_ERR_CANCELLED;
    cv_broadcast(&sc->sc_cv);
    mtx_unlock(&sc->sc_mtx);

    ntu_thread_stop(&sc->sc_faden);

    {
        int k;
        for (k = 0; k < NTUM_MAX_LUN; k += 1) {
            if (sc->sc_e[k].nt != 0) {
                ntum_nt_abbauen(&sc->sc_e[k]);
            }
        }
    }

    usbd_transfer_unsetup(sc->sc_xfer, NTUM_N);

    ntu_free(sc->sc_puffer);
    cv_destroy(&sc->sc_cv);
    mtx_destroy(&sc->sc_mtx);
    return 0;
}

static device_method_t ntum_methods[] = {
    DEVMETHOD(device_probe,  ntum_probe),
    DEVMETHOD(device_attach, ntum_attach),
    DEVMETHOD(device_detach, ntum_detach),
    DEVMETHOD_END
};

static driver_t ntum_driver = {
    .name    = "ntumass",
    .methods = ntum_methods,
    .size    = sizeof(struct ntum_softc),
};

DRIVER_MODULE(ntumass, uhub, ntum_driver, 0, 0);
