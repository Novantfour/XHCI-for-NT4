# FreeBSD USB for Windows NT 4.0

*Deutsch: [LIESMICH.md](LIESMICH.md)*

A USB driver for Windows NT 4.0. NT 4.0 has no USB support of its own.
This driver adds it: keyboards, mice, USB sticks and hard disks, CD/DVD
drives, printers and gamepads work on all four kinds of USB controllers
(USB 1.1 to USB 3.0).

What makes it special: the actual USB part was not rewritten. It is the USB
stack of **FreeBSD**, taken over unchanged. Below it sits a layer that maps
FreeBSD's basic functions (locks, threads, interrupts, memory) onto those of
NT 4.0. On top sit small drivers that turn USB devices into what Windows
expects: a keyboard for `kbdclass`, a drive for Explorer, a printer port for
the spooler.

![Diagram](ARCHITEKTUR.svg)

The diagram shows all layers, from the programs at the top to the hardware at
the bottom, and the paths through which programs and other drivers get in.

---

## Installing

**Requirement:** Windows NT 4.0 with Service Pack 6a, logged on as
administrator.

### With the installer (recommended)

Run `usbnt-setup-<version>.exe`. The first dialog asks for the language
(**Deutsch** or **English**). The choice also applies to every program of the
driver (USBTASTEN, USBSETUP, USBINST, the Control Panel tabs, the Device
Manager); it is stored in `HKLM\SOFTWARE\UsbNt`, value `Sprache` (`de`/`en`).
Without that value the programs follow the user's regional settings.

The installer checks for conflicting mouse, keyboard and USB drivers first,
lets you choose the controller variant, the diagnostic output and mouse
buttons 4/5, and then installs. A restart is required afterwards.

### With the window

1. Copy the `installer` folder to the NT machine (for example to `C:\USBNT`).
2. Double-click `USBSETUP.EXE`.
3. Click **Install**, then answer the restart question with **Yes**.

The window also lets you choose:

| Setting | Meaning |
|---|---|
| Driver | `USBNT` for all controllers (recommended) or a single variant |
| Diagnostic output | driver messages on COM1, COM2 or off |
| Mouse button 4 / 5 | assignment of the side buttons (all eight buttons: Control Panel → USB Mouse) |
| VirtualBox "3.0" | only tick with VirtualBox and a USB 3.0 controller (see "Limits") |

**Try out** starts the driver once without installing it permanently.
**Remove** takes everything out again.

### On the command line

```
EINRICHT.BAT              install (like "Install" in the window)
PROBE.BAT                 try out once
ENTFERNE.BAT              remove
USBINST                   show state
USBINST ein xhci          install only the xHCI variant
USBINST taste 4 strg+c    mouse button 4 = Ctrl+C (takes effect immediately)
```

The command words (`ein` = install, `aus` = remove, `probe` = try out,
`pruefen` = check, `taste` = button) are German and the same in both languages.
All commands are described in `installer/README.TXT`.

---

## What works

| Device | How it appears in NT |
|---|---|
| **Keyboard** | like a normal keyboard. Key repeat, Num/Caps/Scroll LEDs |
| **Mouse** | like a normal mouse, with wheel. Buttons 1–8 freely assignable |
| **USB stick, hard disk, card reader** | as a drive (FAT16, NTFS). Safe removal: click the USB icon in the notification area → "Safely remove USB drive"; a window waits until no program uses the drive any more and then says the stick can be unplugged. On the command line: `usbgeraet auswerfen E:` |
| **CD/DVD drive** | as `\Device\CdRomN` with a drive letter, read through CDFS like a built-in drive |
| **Printer** | as port `USBPRN1`, `USBPRN2`, …; selectable as a "local port" in the printer wizard. With back channel (status, PJL) |
| **Gamepads** | HID gamepads, Xbox 360 and Xbox One controllers. For games through the Windows joystick driver, with Control Panel "USB gamepads" (separate package XBOXINST) |
| **all other devices** | as a raw device `\\.\UsbDev0`, `\\.\UsbDev1`, … – for your own programs (see below) |

**Controllers:** UHCI, OHCI (USB 1.1), EHCI (USB 2.0) and xHCI (USB 3.0),
including the **NEC µPD720200**. Low, Full, High and SuperSpeed.

**Multiprocessor:** tested with the multiprocessor kernel `ntkrnlmp` on two
processors. NT 4.0 **Workstation** uses at most two processors, even on a
machine with more cores.

### Right from the NT 4.0 installation

`cd-einbindung/usb_einbinden.py` builds the driver into an NT 4.0 installation
CD: `USBNT.SYS` into `I386` and `TXTSETUP.SIF`, the service including
`ConnectMultiplePorts` directly into the registry template `I386\SYSTEM`, the
tools into `\USBNT`. The installed system then has USB from the first start,
i.e. already in the graphical part of Setup (keyboard, mouse, stick, CD/DVD).
The text part of Setup still uses the BIOS (USB keyboard through its PS/2
emulation); installing from a USB DVD drive is therefore not possible yet.

---

## The programs

| Program | Purpose |
|---|---|
| `USBSETUP.EXE` | install with a window |
| `USBINST.EXE` | install on the command line; assign mouse buttons |
| `USBTASTEN.EXE` | icon in the notification area: shows the USB drives (none / one / eject / count), safely removes them with a progress window, carries out special keys |
| Control Panel → **USB Mouse** | shows which mouse button is pressed (1–8) and assigns each of them – takes effect immediately |
| Control Panel → **Mouse** / **Keyboard** | tabs "USB mouse buttons" and "Special keys" |
| Control Panel → **Device Manager** | PCI and USB devices (with PCISCAN.SYS) |
| Control Panel → **USB gamepads** | view and test gamepads |
| `USBGERAET.DLL` | list all devices with ID and class, read descriptors, send and receive data, eject drives |
| `USBDRUCK.EXE` | printer: ID, status, print a file, PJL query |
| `JOYTEST.EXE` | query gamepads raw or through Windows |
| `USBTEST.EXE`, `XHCITEST.EXE` | counters, controller registers, troubleshooting (German only) |

---

## How devices are recognized

When plugged in, every USB device reports its **ID** (vendor and product,
"VID:PID") and, for each of its **interfaces**, a class triple of class,
subclass and protocol. A device can have several interfaces – a
multifunction printer for example one for printing, one for scanning and one
for the card reader.

Every interface is offered to all sub-drivers. Whoever knows it takes it:

| Class triple | Sub-driver |
|---|---|
| 03 (HID), keyboard/mouse | keyboard, mouse |
| 03 (HID), gamepad; FF/5D/01 (Xbox 360); FF/47/D0 (Xbox One) | gamepad |
| 08 / 06, 05 or 02 / 50 | storage |
| 07 / 01 / 01 or 02 | printer |
| **everything else** | raw device `UsbDevN` |

The last sub-driver deliberately has the lowest priority: it only gets what
nobody else takes. **So no device gets lost.** `USBGERAET` shows which devices
are there; they are also listed in the registry under
`HKLM\HARDWARE\DEVICEMAP\USB`, for example:

```
\Device\UsbDev0 = "VID_04B8&PID_0101&MI_00 FF/FF/FF"
```

### Building something for new devices

For devices that do not have their own sub-driver yet – scanners, sound
cards, serial adapters – there are two ways:

1. **A program or DLL using `\\.\UsbDevN`** (recommended). With `CreateFile`
   and `DeviceIoControl` you can do everything a driver does: read
   descriptors, control, bulk, interrupt and isochronous transfers, select an
   alternate setting. A bug here at worst crashes a program, not the system.
   The interface is completely described in `quelle/ober/ntusbgen.h`; an
   example is `quelle/werkzeug/usbgeraet.c`. This is also how libusb and
   SANE's scanner programs work on Linux.
2. **A sub-driver of your own in the kernel** – needed if Windows should see
   the device through its own paths (as a drive, a keyboard, a printer port).
   Template: `quelle/ober/ntuprn.c`. Its `probe` function checks the class or
   a list of VID:PID.

Notes on device types:

- **Scanners** usually have no class (vendor class FF) and their own
  protocol. They can be recognized by VID:PID. Way 1 with a SANE backend as a
  template is the obvious choice.
- **Sound cards** (USB audio, class 01) need isochronous transfers. These
  exist (`IOCTL_NTUG_ISO`); USB audio is a separate package (AUDIOINST).
- **Printers** of class 07 already work. "GDI printers" that only understand
  their vendor's raster data additionally need a matching printer driver –
  but that is no longer a USB question.

---

## When something does not work

1. **Turn on the diagnostic output** ("COM1" in the window) and record the
   messages with a second computer and a null-modem cable. The driver reports
   every controller, every device and every error there.
2. **Diagnostic build** (`bin/diagnose/usbnt.sys`): additionally logs every
   keyboard and mouse report.
3. **Heartbeat build** (`bin/herzschlag/usbnt.sys`): reports the counters
   every five seconds (interrupts, lost work, memory) and every thread that
   hangs. Good for hangs.

Both special builds are used like `usbnt.sys` (replace the file, restart).
Driver messages are German.

**Important:** always install only **one** variant. If `usbnt` and, for
example, `xhcint` run at the same time, two drivers program the same
controller – that leads to resets and hangs. `USBINST`, `USBSETUP` and the
installer prevent this.

---

## Limits

- **Keyboard LEDs and repeat rate with PS/2 in the machine:** Windows sends
  both to only *one* keyboard, and that is the PS/2 side. The USB LEDs
  therefore only follow key presses on USB keyboards, and the repeat rate is
  the driver's default (30 per second after 500 ms).
- **VirtualBox with USB controller "3.0":** there is a reported hang.
  VirtualBox presents itself as an Intel controller for which the driver
  turns on a special step mode. The "VirtualBox 3.0" check box in the setup
  window turns it off. Whether this is the cause is not yet confirmed on
  VirtualBox. With the "2.0" controller the problem does not occur.
- **Real hardware:** almost everything is tested under the QEMU emulator.
  Only part has been tried with real controllers and devices; a real NEC card
  in particular is still open.
- **Renesas µPD720201/720202** without their own firmware memory are not
  supported (these cards expect the driver to load the firmware).
- **More than two processors:** untested (license limit of Workstation).

The complete list of open points is in `PRUEFLISTE.md` (German).

---

## Contents of the package

| Folder / file | Contents |
|---|---|
| `installer-nsis/` | the NSIS installer (German/English) |
| `installer/` | the installer folder, ready to copy to the NT machine |
| `bin/treiber/` | the five variants `usbnt`, `uhcint`, `ohcint`, `ehcint`, `xhcint` |
| `bin/diagnose/`, `bin/herzschlag/` | the two special builds for troubleshooting |
| `bin/programme/`, `bin/systemsteuerung/` | all programs and Control Panel items |
| `quelle/` | own source code: `nt/` lower layer, `sys/` FreeBSD headers, `ober/` sub-drivers, `werkzeug/` programs |
| `freebsd/` | FreeBSD's USB stack, unchanged (origin in `freebsd/HERKUNFT.txt`) |
| `ARCHITEKTUR.svg`, `schema/` | the diagram and the script that generates it |
| `KI-KONTEXT.md` | the same description for AI assistants: brief, complete, with all interfaces |
| `GERAETE.md` | the raw device interface `UsbDevN` in detail |
| `DRUCKER-ANSCHLUSS.md` | the printer interface in detail |
| `AENDERUNGEN.md` | what changed when and why |
| `REFERENZEN.md` | adopted code, templates, specifications, documents, tools – with origin and license |
| `PRUEFLISTE.md` | what is tested and what is still open |
| `pruefstand/` | the tools used for testing under QEMU |
| `bau-clangcl.sh`, `einfuhrlib.py`, `pruefsumme.py`, `ddk-ersatz/` | for building |
| `pruefe-bau.py` | after every build: sections, PE checksum, version info, imports foreign to NT 4.0 |
| `hid/` | HID for NT 4.0 (description; sources in `quelle/werkzeug/hiddll.c`, `hidtest.c`) |
| `kernelpatch/` | optional addition for a self-built NT kernel; the driver does not need it |

Most documentation files besides this README are German.

---

## Building from source

The drivers are built on Linux with **clang-cl** and **lld-link** against the
**NT 4.0 DDK** (the DDK is not included; it comes from Microsoft):

```
DDK=/path/to/ddk ./bau-clangcl.sh           # usbnt.sys, all variants
NUR=xhci DDK=... ./bau-clangcl.sh           # xHCI only -> xhcint.sys
EXTRA=-DNTU_EINGABE_PROTOKOLL ...           # diagnostic build
HERZ=1 ...                                  # heartbeat build
```

The programs are built with **mingw-w64** (`i686-w64-mingw32-gcc`) without a
runtime library: `sh quelle/werkzeug/bau-werkzeuge.sh <target folder>`. The
installer: `sh installer-nsis/bau-nsis.sh` (NSIS 3).

Translations: all user-facing texts of the programs live next to the German
ones in the source (`TX("Deutsch", "English")`, `quelle/werkzeug/sprache.h`).

The FreeBSD files carry their BSD license in their header.
