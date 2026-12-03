# ECU Logger and Settings > Folders

This update is based on the delivered 7e66efea Hitachi integration archive.
No ECU programming modules, serial transport implementation, bridge, checksum
algorithms, or vehicle protocol catalog have been changed by this update.

## Use (Fix4)

1. In Settings > Files, select the existing RomRaider logger XML file. The
   existing file picker and configuration key are unchanged.
2. Select the local adapter, ECU target and logging transport in the main window.
   Ecu > Open logger (F3) opens or raises the window without acquiring the port.
   Select SSM or OBD from the loaded XML and choose parameters and units.
3. Start acquires the free local interface, initializes the ECU, filters the
   definitions and automatically starts reading. SSM CAN obtains the ECU ID
   and CAL ID; K-Line SSM2 obtains the ECU ID. OBD checks supported PID bitmaps.
   Exact SSM ecuparams mappings, advertised capability bits and saved legacy
   selections are honored. Generic XML-only candidates are identified as such.
   Start refuses an adapter owned by another operation without resetting it.
4. Stop stops polling and ends file recording. If a reply is in flight, it
   waits for a terminal reply or the existing bounded timeout/transport error
   before releasing its own adapter; no new request is sent. A failed
   initialization or polling error retains ownership until explicit Stop.
   A failed release keeps ownership and blocks other operations. The underlying
   driver can latch a release failure; another click cannot guarantee recovery.
   Stop clears the displayed samples, retains the last applicable parameter
   list for editing, and labels the last ECU identity. Next Start revalidates it.
5. Start file log creates a new CSV in the configured datalog directory.
   End file log closes it without stopping polling or releasing the adapter.
   Reset Data clears only min/max, not Current, selection, units, CSV or polling.
   The next valid sample seeds both extrema; meanwhile min/max show `--`.
   Stop and new Start still clear all sample values to avoid retaining stale
   values across acquisitions.

## Definition scope

Generic RomRaider SSM2 parameters/switches (CAN ISO15765 and K-Line),
SSM ecuparams selected by an exact five-byte ECU ID, and OBD mode 01
parameters (CAN ISO15765) are supported. XML supplies addresses/PIDs,
conversion expressions, storage and units. SSM initialization filters
capability bits where present; generic definitions without such metadata
are XML candidates, not ECU-confirmed compatibility. The old logger.cfg
selection is read by exact ECU ID and protocol when the operator has not
edited the selection; no saved configuration is overwritten.
The restricted conversion parser supports arithmetic, parentheses and integer
bit masks/shifts. Other formulas, unsupported storage and unavailable parameters
are not fabricated as zero. SUBUDS, SSM1, remote interfaces, TCU, 29-bit CAN,
graphs and external sensors are not included. Native Qt XML parsing and live
ECU compatibility are not confirmed in this environment.

## Settings pages (Fix3)

- UI: first/default page, with existing theme, table palette and toolbar settings.
- Files: RomRaider definition files, RomRaider logger XML file, and EcuFlash
  definition directory. The existing controls and configuration keys are unchanged.
- Folders: current FastECU profile root, calibrations, config, definitions,
  kernels, datalogs, syslogs, plus portable settings when applicable. Calibrations
  and Datalogs retain editable paths and Browse; the other paths are read-only.
  Every row has Open, which opens the displayed location without changing it or
  creating missing folders. Custom data paths and the active portable root are
  honored. There are no separate external-definition links or duplicate editable
  path controls on Files.

The main menu and toolbar have one non-checkable Open logger action. F3 only
opens the window. Start, Stop, Start file log / End file log and Reset Data are
controlled inside it. The obsolete F4, Space and Ctrl+L main-window shortcuts
are removed. The empty former View menu is removed. All programming actions
and existing adapter-ownership guards remain unchanged.

The default embedded menu is used without profile changes. If you explicitly
launch with `--external-resources` and a custom `config/menu.cfg`, update that
catalog to the new action ID `open_logger` and remove the retired logger action
IDs. The existing strict catalog validation rejects stale IDs; the application
will not silently overwrite your custom menu.

## Tests

```bash
python3 tests/ecu_logger/run_tests.py --no-sanitizers
bash deployment/test_ecu_logger_xml_msys2.sh
bash deployment/build_win64_msys2.sh
```

The first command runs actual C++ core logic and extracted production lifecycle
methods against synthetic Qt/adapter doubles, plus static menu, settings and
transport-integration guards.
Omit --no-sanitizers to use UBSan where supported. The second runs a native Qt
XML fixture test (not run in the current environment). It does not open a port.
The third builds the full application with the established UCRT64 dependencies.

Native acceptance: verify Settings initially opens UI; Files contains only
external definitions and the original XML picker; Folders contains the active
FastECU directories with working Browse/Open and persisted custom paths.
Verify F3 and the toolbar icon only open or raise one logger window;
load a compatible logger XML and choose units; verify a real ECU value against
a reference logger; check CSV; verify busy warnings in both directions;
Verify Stop drains the current request then releases its own adapter; test negative/timeout/receive responses and failed release.
Full application build, native Qt rendering/XML, actual filesystem shell opening,
and hardware behavior remain NOT RUN in this environment.


Fix5: the runner also exercises folder opening and CSV finalization on
Windows/non-Windows API doubles. Native folder links are absolute existing
paths and all rows display the same separators. End file log updates the
status only after checked finalization. Native ShellExecuteW and QFile behavior
still require validation on the target Windows installation.
