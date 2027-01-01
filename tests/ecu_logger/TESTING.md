# Testing the FastECU Logger and Log Viewer

See the [user guide](README.md) for setup. Run commands from the repository
root. Record the revision, operating system, Qt version, definition hashes
and adapter or test double used. Keep logs and local profiles out of Git.

## Offline and native checks

```bash
python3 tests/ecu_logger/run_tests.py --no-sanitizers
bash deployment/test_ecu_logger_xml_msys2.sh
bash deployment/build_win64_msys2.sh
```

The first command runs actual C++ core logic and extracted production lifecycle
methods against synthetic Qt/adapter doubles (including the clean stop when
every channel is excluded, the reconnect identity warnings, the adapter
release after exhausted auto-reconnect and the shared CSV/RAW cycle stamp),
extracted debug-log/RAW-trace lifecycle methods against an injectable
in-memory ring log (failure separation, rotation banner, disk reserve), plus
static menu, settings and transport-integration guards. It also runs the `formula_compare` selftest (the
FastECU side of the conversion-comparison harness; see
[comparison instructions](formula_compare/README.md) for the full FastECU-vs-RomRaider comparison, which
needs the logger definition files and a RomRaider source tree).
Omit --no-sanitizers to use UBSan where supported. The second runs a native Qt
XML, graph and viewer test with the offscreen platform. It does not open a port.
The third builds the full application with the established UCRT64 dependencies.

For the native logger window test, build `tests/ecu_logger/live_test.pro`
with Qt 5 and run `ecu_logger_live_test`. It substitutes an in-process adapter
and uses private temporary profiles. It covers filtering, sorting, units,
SUBUDS endpoint selection, retry, automatic recording and a 20,000-cycle
snapshot with 98 channels, the Settings route into the central Settings opener,
applying the shared `ecu_logger.ini` to an open window, the Debug log quick
switch and reloading `log_viewer.ini` in open graphs and viewers.
For the Settings dialog itself, build `tests/ecu_logger/settings_test.pro`
and run `settings_test [screenshot-dir]`. It drives the real dialog (real
settings.ui) against private stores with a file-actions marker and checks
loading, saving, the legacy fastPoll key, both Restore Defaults buttons and
page screenshots.

## Definition checks

Run the XML test executable with logger_METRIC_EN_v370.xml as its argument
to exercise the optional v370 assertions. The ECU list contains 183 direct
SSM channels, 10 calculated ones, 104 switches and 204 extended channels.
The ECU counts exclude 120 TCU-only SSM entries (52 parameters and 68
switches). The conversion comparison includes them. Count XML channels
separately from unit conversions, ROM variants and RAW vectors. Formula dependencies are polled
automatically and only selected outputs are logged. E145 infers four bytes
from float. E152 excludes ECU ID 7412587207 because the XML maps it to
both FF6620 and FF8C68. OBD loads 98 of 98 entries. PID1b masks out MIL
and wideband lambda uses the unsigned upper word. DS2 and NCS are outside
the logger scope.

Jengacat subaru-dit-defs 889b5f1 loads FA20DIT, FA20 Early and FA24 Early
SSM/OBD channel counts of 46/32, 46/30 and 45/32 respectively.
SUBUDS SH725XX, RH850 and experimental MPC574XR load 79, 124 and 130
channels respectively. Parsing does not establish hardware support.

## Adapter ownership and routing

Test the primary and secondary routes separately before combining them.
For dual CAN, refuse a missing second filter. For SUBUDS on 7A2/7AA,
rejecting the optional vehicle information filter must still permit logging.
Inject delayed and cross-controller replies. Verify that a batch and its
individual retries never mix engine and transmission addresses.

Simulate sleep, a stale channel, a failed device close and a bridge that
does not exit. Check that the logger cannot acquire a device with an
unconfirmed release. On Windows, confirm helper exit after a failed bridge
close before considering the device released. Repeat with a busy adapter.

## Recording and debug evidence

Enable Debug log before connecting for a complete initialization trace.
Check that a failed TXT write reports an error without losing the saved CSV.
Test partial recovery with a truncated last row and a conflicting filename.
Compare the first and last complete CSV rows against raw decoder inputs.

Timing fields use milliseconds with three decimals. TX includes request
preparation and transmission. response_wait measures time between sending
and entering the read callback, including gaps between repeated reads.
RX measures time inside receiveStep, including blocking adapter reads.
Decode, UI and CSV cover conversion, sample/graph updates and session,
trace and CSV writes. Scheduling and other work also affect total cycle time.

When Debug log is enabled, keep the matching `fastecu_debug_*.log.trace`
alongside the CSV and TXT files. This separate file retains initialization,
VIN payloads, the definition hash, and RAW samples beyond normal log rotation.
The ring log and the RAW trace are independent files: a ring failure (write
error, aborted rotation, full file) never stops a healthy trace and vice
versa; ring data loss is reported once per file, and closing or disabling the
debug log considers each file separately. A final flush failure is reported.
Every rotated ring file re-emits the build/definition banner, including the
session identity; the definition XML hash is fixed when the file is loaded,
so a file changed on disk later can never lend its hash to a recording.
Capture stops below 64 MiB free - checked before the trace opens and every 64
rows during a recording - to reserve space for CSV; the ring log and CSV
recording are unaffected.

Enable capture partway through a multi-request cycle and check the first
verification entry against a complete cycle. Confirm that disabling and
re-enabling capture does not reuse stale RAW data.

RAW rows follow completed polls, even when CSV recording is off. Row numbers
span reconnects and CSV files in the window. While a CSV recording runs, every
RAW row carries the exact stamp of its CSV row, so each recorded row maps
unambiguously to its RAW data; the session clock is appended (`st=`) whenever
it differs, so the row still cross-references the Save full session timeline,
and a cycle whose CSV row was skipped is marked (`nocsv`). Without a
recording the time is relative to the session, as in Save full session. A CSV's detailed first row names its session_cycle.
Columns include hidden inputs. Hex contains decoder input (including service
and PID for OBD), with a dash for missing replies. Each recording TXT contains
its own connection details and events. Full-session TXT includes all connections
up to the snapshot and the export result.

Unexpected CAN replies include the expected receive ID, request service
and up to 24 bytes of the response. For frames outside the configured
endpoint only the header is shown. Repeated identical warnings are
rate-limited. ECU refusals, timeouts and adapter errors are logged separately.

## Grid fixture

Load this two-by-two template, choose the channels and check axis order.
After an external edit, verify that saving requires reloading the file.

```xml
<ecus>
  <ecu_tools>
    <log_custom_table name="RPM vs Load 2x2" type="3">
      <rows><value>800</value><value>1200</value></rows>
      <cols><value>0.35</value><value>0.70</value></cols>
    </log_custom_table>
  </ecu_tools>
</ecus>
```

## Windows and vehicle acceptance

Run `tests/test_terminal_acquisition.py`,
`tests/test_checked_serial_facade.py` and `tests/test_j2534_bridge_offline.py`
with Python 3 for the adapter and bridge doubles.

For Windows acceptance verify Settings initially opens Appearance and the
Logger page contains the OBD / SSM XML picker, SUBUDS file list and reply
delay. Confirm both SUBUDS settings persist after a restart and that the
logger window reflects Logger-page changes without a restart where the [settings table](README.md#settings-and-compatibility) says so. Folders contains the active
FastECU directories with working Browse/Open and persisted custom paths.
Verify F3 and the toolbar icon open or raise a single logger window.
Check busy warnings in both directions. Verify that Disconnect from ECU
drains the pending request and releases the adapter. Test timeouts, negative
replies, failed release and suspend/resume with the target Windows driver.

For a first bench check select one verified channel, compare values and units
with a separate reference recording, then add a second channel, record CSV,
stop during polling, and reconnect. Verify the correct ECU ID and ensure a
mismatched XML cannot start a batch. Record hardware results separately.

The offline runner also exercises folder opening and CSV finalization on
Windows/non-Windows API doubles. Native folder links are absolute existing
paths and all rows display the same separators. End file log updates the
status only after checked finalization. Native ShellExecuteW and QFile behavior
still require validation on the target Windows installation.

## Diagnostics regression and hardware checks

The native live test uses a mock adapter. It checks UDS status masks,
SSM flags and terminators, CAN reply routing, diagnostics-only sessions,
dual polling with CSV, cancellation, refusal, pending, timeout and failed
verification after acknowledgement. The lifecycle tests exercise ROM
ownership guards with a simulated transfer. Neither test writes a ROM.

For hardware validation, record the adapter, protocol, XML version and
request/response IDs. Keep vehicle identifiers out of public test reports.

1. With the vehicle stationary, read codes without polling. Compare raw
   status bytes, MIL, readiness and frame zero against a reference scan.
2. Repeat while recording. Check separate ECU and TCU results, CSV
   continuity, stale labels after disconnect and saved selections on reopen.
3. On a bench, simulate ignition loss and adapter loss separately during
   a read. Verify recovery of SUBUDS identifiers and no duplicate requests.
4. Disconnect, confirm adapter release, perform an authorized ROM read,
   then reconnect for diagnostics and resume logging. Never interrupt a
   ROM operation to test ownership.
5. Check Cancel first. Only with separate permission on a suitable bench,
   save a report, clear one target and verify a single clear request,
   automatic readback and subsequent live samples. Compare remaining codes.
