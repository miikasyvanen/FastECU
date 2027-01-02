# FastECU

Open source software to work on and modify Subaru ECUs and TCUs!

Software contains some modified source code and kernels from nisprog by fenugrec:
https://github.com/fenugrec

And from forked nisprog/npkernel project by rimwall (modified for Subaru):
https://github.com/rimwall

Huge thanks to following:
- rimwall
- SergArb
- alesv
- jimihimisimi

Also big thanks to:
- fenugrec, whos kernel development with rimwall for Renesas SH-processors made this project to start at the first place.

**Without all mentioned efforts this project would not be succeeded so far!**

The code, unless otherwise specified, is licensed under GPLv3 which has certain restrictions. Here is a short summary:

Source: https://tldrlegal.com/license/gnu-general-public-license-v3-(gpl-3)

You may copy, distribute and modify the software as long as you track changes/dates in source files. Any modifications to or **software including (via compiler) GPL-licensed code** must also be made available under the GPL along with build & install instructions.

Commercial uses is possible, but **all code linked with GPL 3.0 source code must be disclosed under a GPL 3.0 compatible license.**

If you find **FastECU** useful, please consider supporting us as this software is developed on our free time and will always be open source and free of charge. Donations will be used to aquire new hardware and software to help reverse engineer ROMs and software development. Also lots of coffee plays important role!

https://www.paypal.com/paypalme/miikasyvanen

I can also be reached via email: info@fastecu.fi
Support forum found here: https://www.fastecu.fi/forum/

### Optional 32-bit J2534 driver support in the 64-bit Windows build

FastECU can use a native 64-bit J2534 DLL or an optional 32-bit helper for a
registered x86 driver. The existing MXE build remains the default. To build
and package the helper alongside the 64-bit executable, use
`deployment/build_windows.sh qt6 64 --j2534-bridge` (also supports `qt5`).
The MXE x86 C++ compiler is required for the helper; no x86 Qt SDK is needed.
See [bridge setup, limitations and tests](serial_port/j2534_bridge/README.md).

### Logger & Log Viewer

Open **Ecu > Open logger (F3)** to plot live data and monitor gauges.
The vehicle sets the initial connection type. You can switch between **CAN**
and **K-Line** in Logger without changing ROM read or write settings.

| Logger protocol | K-Line (ISO 9141) | CAN (ISO 15765) | Controllers |
| --- | --- | --- | --- |
| Subaru SSM | Yes | Yes | Engine (ECU), transmission (TCU) or both |
| OBD-II | No | Yes | ECU, TCU or both |
| SUBUDS (experimental, including SH725XX, RH850 and MPC574XR) | No | Yes | ECU only |

CAN requires a compatible J2534 adapter. K-Line supports a suitable serial
interface or a K-Line capable J2534 adapter. Add matching XML definitions
in **Settings > Logger**. For dual logging, both controllers must be defined
in the same file. FastECU polls them in turn within each cycle.

For a serial K-Line cable such as a VAG KKL 409.1, select its COM port,
**K-Line** and **SSM**. Optional **Connect > Fast Polling (K-Line)** requires
a single controller with `fastpoll="true"` in the XML. Test cable and ECU
compatibility before relying on continuous logging.

Save channels and units as a logger scheme. Record to CSV while polling or
use **Save full session** before closing the window to include samples
collected before file recording started.

**File > Open Log File** opens FastECU and compatible RomRaider and subaruEdit
CSV logs without an adapter. Inspect samples, overlay up to 10 traces per
plot or use grid templates to view air-fuel ratio by engine speed and load.

See the [Logger and Log Viewer guide](tests/ecu_logger/README.md) for setup,
supported formats and limitations.

### Reading and writing over OBD
Read only where marked (the write is not implemented or not yet validated for those).

- **Supported ECU models**
  - Subaru Impreza, Legacy, SVX 1992-1998 SSM1 (Unisia Jecs) - read only
  - Subaru Forester, Impreza, Legacy Turbo 1999-2000 K-Line (UJ WA12212920/128KB)
  - Subaru Forester, Impreza, Legacy 2000-2002 K-Line (UJ WA12212930/256KB)
  - Subaru Forester, Impreza, Legacy 2002-2005 K-Line (UJ/Hitachi WA12212940/384KB)
  - Subaru Forester, Impreza, Legacy 2002-2005 K-Line (UJ/Hitachi WA12212970/512KB)
  - Forester/Impreza/Legacy 16bit Denso 2001-2005 K-Line (Denso HC16 ROM/160KB TPU/4KB)
  - Subaru Forester JDM Cross Sports (Denso SH7055/512KB)
  - Subaru Legacy JDM GT MY03+ (Denso SH7055/512KB)
  - Subaru Legacy JDM GT MY05+ (Denso SH7058/1MB)
  - Subaru Impreza WRX/STi MY06-07 (Denso SH7058/1MB)
  - Subaru Impreza WRX/STi MY08+ (Denso SH7058S/1MB)
  - Subaru Impreza, Legacy Diesel MY07+ EURO4 (Denso SH7058S/1MB)
  - Subaru Impreza, Legacy Diesel MY11+ EURO5 CAN (Denso SH7059/1536KB)
  - Subaru Impreza, Legacy Diesel MY17+ EURO6 CAN (Denso SH72543/2MB)
  - Subaru Forester 2006, Impreza 2006-2007 K-Line (Hitachi WA12212970WWW/512KB)
  - Subaru Forester 2007-2008, Impreza 2008+, Legacy 2006+ CAN (Hitachi WA12212970WWW/512KB)
  - Subaru Forester 2009-2011/Legacy 2010-2011 CAN (Hitachi SH7058/1MB)
  - Subaru Forester, Impreza, Legacy, BRZ 2013+ CAN-bus (Denso SH72531/1.25MB)
  - Subaru Forester 2013+ CAN (Hitachi SH72543R/2MB)
  - Subaru 2.0 DIT 2019+ CAN (Hitachi SH72544R/2.5MB)
  - Subaru Forester/XV 2018+ CAN (Denso 1N83M/4MB)
  - Subaru Forester/XV 1.6L, 2.0L 2018-2021 CAN (Denso 1N83M/1.5MB)
  - Subaru DIT 2022+ CAN (Hitachi RH850/4MB) - read only
  - ECU K-Line (Mitsubishi M32R/512KB)

- **Supported TCU models**
  - CAN (Denso SH7055/512KB)
  - CAN (Denso SH7058/1MB), e.g. Tribeca (USDM) 2009-2014
  - K-Line 4EAT (Denso SH7055/512KB) - read only, not yet tested
  - Early 2000s K-Line 4EAT (Denso SH7054/384KB) - read only, not yet tested
  - K-Line (Hitachi M32176F4/512KB), e.g. Legacy/Outback 2003-2007
  - CAN (Hitachi M32176F4/512KB)
  - CVT CAN (Hitachi M32176F4/512KB)
  - CVT CAN (Mitsubishi MH8104/512KB), e.g. Legacy 2010-2014
  - CVT CAN (Mitsubishi MH8111/1.5MB)

- **EEPROM read**
  - Denso SH7055 / SH7058 K-Line and CAN (also SH7058 EURO4 Diesel) - read only

- **ECU models planned**
  - Subaru Forester 2013+ CAN (Hitachi SH7059/1.5MB)

### Unbrick with FastECU (bench flash)
- **BDM**
  - Forester/Impreza/Legacy 16bit Denso 2001-2005 BDM/K-Line (HC16/160KB) - ROM read and write, TPU read

- **Bootmode**
  - Subaru Forester, Impreza, Legacy Turbo MY99-00 (UJ WA12212920/128KB)
  - Subaru Forester, Impreza, Legacy 2000-2002 K-Line (UJ WA12212920/128KB)
  - Subaru Forester, Impreza, Legacy 2000-2002 K-Line (UJ WA12212930/256KB)

- **ECU models currently under development**
  - Subaru Forester, Impreza, Legacy 2002-2005 K-Line (UJ/Hitachi WA12212940/384KB)
  - Subaru Forester, Impreza, Legacy 2002-2005 K-Line (UJ/Hitachi WA12212970/512KB)
