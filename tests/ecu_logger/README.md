# ECU Logger and Settings > Folders

This update is based on the delivered 7e66efea Hitachi integration archive.
No ECU programming modules, serial transport implementation, bridge, checksum
algorithms, or vehicle protocol catalog have been changed by this update.

## Use

1. In Settings > Logger > OBD / SSM logger definitions, use Add XML to select
   one or more RomRaider XML files. Remove unlinks the selected files. Make
   first selects the legacy file stored in `logger_definition_file`. The remaining
   paths are stored in `additional_logger_definition_files`. Existing single-file
   configurations work unchanged.
2. Open Ecu > Open logger (F3). In Logger, select the local adapter, logging
   transport and ECU, TCU or both. Automatic connection
   is off by default.
   Select SSM, OBD or SUBUDS from the loaded XML and choose parameters and units.
3. Connect > Connect to ECU acquires the free local interface, initializes the ECU, filters the
   definitions and automatically starts reading. SSM CAN and SUBUDS request
   ECU ID, CAL ID, CVN and VIN. K-Line SSM2 obtains the ECU ID only.
   OBD checks supported PID bitmaps.
   Exact SSM ecuparams mappings, advertised capability bits and saved legacy
   selections are honored. Generic XML-only candidates are identified as such.
   Start refuses an adapter owned by another operation without resetting it.
4. Connect > Disconnect from ECU stops polling and ends file recording. If a reply is in flight, it
   waits for a terminal reply or the existing bounded timeout/transport error
   before releasing its own adapter. A transport-level fault during polling
   (adapter loss, ECU sleep, host resume) schedules a bounded auto-reconnect:
   up to three attempts with a one-second backoff, each logged, that reopens
   the interface and resumes polling; data-stage faults never take this path.
   A known-but-different CAL ID, CVN or VIN on reconnect warns and continues;
   only a different ECU ID stops the reconnect by itself.
   Every terminal reconnect failure - exhausted attempts, a successful
   re-initialization that answers with a different ECU ID, or an interface/
   definition change - releases the adapter through the normal disconnect
   path and reports the release result; Start (or Retry when the release
   failed) reconnects from a clean state. If the
   driver cannot confirm release, FastECU blocks acquisition. Check the
   adapter and try again. A persistent driver error may require restarting
   FastECU.
   Stop clears the displayed samples, retains the last applicable parameter
   list for editing, and clears the footer identity. Next Start revalidates it.
5. Start file log creates a new CSV in the configured datalog directory.
   End file log closes it without stopping polling or releasing the adapter.
   Reset Data clears only min/max, not Current, selection, units, CSV or polling.
   The next valid sample seeds both extrema; meanwhile min/max show `--`.
   Stop and new Start still clear all sample values to avoid retaining stale
   values across acquisitions.

### Parameter selection and recording

Select All and Unselect All affect only visible parameters matching the filter.
Use XML order, Name A–Z or Name Z–A to sort the list and Dash cards together
without changing the polling or CSV column order. Single units appear as
plain text. A dropdown is available when there are multiple conversions.
An explicitly empty selection stays empty. The logger saves
parameter IDs and unit names by XML path, transport, protocol and endpoint
in `ecu_logger.ini` next to `logger.cfg`. Changing the order of parameters
or conversions in the same XML does not change the selection. Missing units
fall back to the first conversion. ECU capability checks still apply.

- **Auto write log on start** is off by default. When enabled it opens a new
  temporary .csv.part before the first cycle. End file log, disconnect,
  close or a polling fault finalizes the CSV. An interrupted process can
  leave the partial file behind; the dialog also offered on window opening
  and under Logging > Recover partial logs... lists every found .csv.part
  except the one being recorded right now. Recover validates the CSV
  structure, drops a corrupt trailing line left by the interrupted write,
  saves the cleaned result as .csv (never overwriting an existing file; a
  second recovery within the same second walks .1, .2, ... suffixes) and
  preserves the raw original as .recovered; Delete removes it. A read,
  validation or write failure is reported and leaves the original intact.
- **Save full session** writes `fastecu_session_*.csv` to the datalog directory.
  It includes completed cycles up to the click, even when file logging was
  off, across Stop and Retry. It works while polling or stopped. It does
  not start or stop continuous recording. Time is measured from window
  opening. Pauses have no samples. Changed units or different sources use
  separate columns with blank cells for unavailable values.

Session history uses temporary disk space independently of the live graph.
Closing the logger discards this history. Save before closing. A temporary
storage failure is reported and any available prefix is marked partial.
The CSV viewer's file and sample limits also apply when reopening exports.

### Console

The Console tab keeps its history in memory, including across Stop
and Retry. Copy selected text with Ctrl+C. Each successful polling start
records local time, logger type, interface, ISO transport, XML path and ECU ID. CAL ID, CVN and VIN appear only
when the ECU returns a valid value. The full VIN is visible
to anyone viewing or copying the console. It is omitted from logger CSV
files, profiles and CAN warning payloads. When automatic
recording is disabled the console explicitly reports that file logging is off.

Start file log and End file log are independent of polling. The console
reports the saved CSV path only after successful finalization, including
when Stop or a polling fault closes the CSV. Save full session reports its own
path. Every completed CSV has a sibling UTF-8 .txt console snapshot.
It may include VIN, local paths and events from earlier connections.
Redact sensitive data before sharing.

SSM CAN reads ECU ID using AA. SUBUDS enters session 10 03 and reads
ECU ID using 22 F1 82. Both use the selected XML route for these requests
and for polling. Only that ECU ID selects ECU-specific parameter mappings.

Before polling, SSM CAN and SUBUDS request CAL ID (09 04), CVN (09 06)
and VIN (09 02) via 7E0/7E8. For SUBUDS these requests precede 10 03.
A CVN is displayed as eight hexadecimal digits per four-byte record.
A VIN must contain 17 valid characters. On missing values, SUBUDS also
tries 22 F1 94 for RH850 CAL ID and 22 F1 90 for VIN on the OBD pair.

When logging on 7A2/7AA, the logger adds a second ISO15765 flow control
filter for 7E0/7E8. If the adapter refuses it, the console reports this
and startup proceeds on the original route without the OBD fields.
CAL ID, CVN and VIN are optional for both SSM CAN and SUBUDS. A timeout,
negative reply or invalid value omits the field on all markets. Only the debug
log records the reason for an unavailable identifier. Transport errors,
unresolved Response Pending and a failed mandatory SSM handshake block
polling. K-Line uses the original SSM2 BF handshake without CAN requests.

Unexpected CAN replies include the expected receive ID, request service
and up to 24 bytes of the response. For frames outside the configured
endpoint only the header is shown. Repeated identical warnings are
rate-limited. ECU refusals, timeouts and adapter errors are logged separately.

With multiple files, Protocol lists each protocol and filename separately.
For example, FA20DIT_Logger.xml, FA20_Early_Logger.xml and FA24_Early_Logger.xml
provide six choices over ISO15765. Identical filenames show their paths.
Select the file for your ECU. Polling uses one definition at a time. Channel
IDs, units and selection remain scoped to each path, protocol and endpoint.

## Logger menus and schemes

Use Connect > Connect to ECU to start or retry and Disconnect from ECU to stop.
Auto connect on start runs once when opening the logger.
It skips a missing interface, empty selection or unavailable previous profile.
Batch Polling is checked by default and batches several SSM addresses into one
request; disable it to read one address per request, for example to compare SSM
polling speed. Batching is a FastECU request-batching option only: RomRaider's
"fastpoll" attribute describes its K-Line streaming mechanism and does not
gate it, so definitions are read exactly as the toggle says. The option was
renamed from "fastPoll" to "batchPolling"; a choice saved under the old key
keeps working. SUBUDS keeps its batched 22 request by protocol design.
Exit drains pending reads and releases the adapter. Connect > Settings opens the
central Settings dialog on its Logger page (there is no separate Logger Options
dialog); the page covers the logger font and point size, console size, gauge
size and columns, minimum/maximum visibility, CSV name and time format, and the
debug log. Debug log is off by default; when enabled it writes events, CSV
operations and 10-second cycle statistics to fastecu_debug_*.log in the datalog
folder for later analysis. The debug log keeps the vehicle identity (VIN, ECU/CAL
ID) so a recording can be matched to the car. Open full size
logger defaults to maximized. Disable it for the saved normal size, bounded by
the current screen work area. Reset Data is on Dash.
The bottom-right status area shows the rate of the data requests actually
sent in Hz, alongside ms/cycle, the error count.
Graph remembers checked IDs per logger profile across reconnects and
restarts. If saved IDs no longer overlap, up to two channels appear by
default. A deliberately empty selection stays empty. An explicitly opened scheme can override that choice. In the log
viewer, choose File > Settings to open Settings > Log Viewer. Label size
(8–28 pt) controls the parameter list, plot labels and readings. Label size, traces per plot and sorting are stored
in log_viewer.ini and apply to every open viewer after Settings saves.

The Hz rate counts the data requests actually sent: one polling cycle may
issue several, or batch several addresses into one. The ms/cycle field is the
accumulated duration of the completed cycles in the window divided by their
count - the time of polling all selected parameters, unaffected by a
statistics reset in the middle of a cycle. The debug-only slow counter counts completed
cycles longer than 100 ms, including the configured interval. Disconnect
resets the current rate to zero and preserves counters until the next start.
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
recording are unaffected. Enabling the Debug log during an active session
covers it from that point on; the detailed verification record arrives with
the first CSV row written after RAW capture starts - with that cycle's RAW
data, never an empty or stale snapshot - and restart polling captures the RAW
trace from the beginning. Check free space and review vehicle identifiers before
sharing. After updating from older builds,
run qmake once to install the build-time Git revision rule. Subsequent builds
refresh the revision automatically. Source archives can report unavailable.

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

A negative or incorrectly sized grouped SSM reply switches to individual
reads at the same cursor for the rest of the connection. The discarded
batch produces no samples. Transport faults still use normal recovery.

An invalid length or NRC 0x31 on a matched individual OBD/SSM read excludes
that channel while other channels remain. Its CSV column stays blank until
reconnect. When the last remaining channel is excluded, polling stops cleanly
with an explicit message - this is not a transport fault, no auto-reconnect
starts and the selection stays intact. Malformed SUBUDS batches still stop
polling to avoid misalignment.

Use Logging > Open Logger Scheme while disconnected. Select the corresponding
XML definition and protocol first. FastECU reads logscheme/parameter/element
entries, including subaruEdit files. Check unmatched names in the mapping
dialog. Choose a replacement or leave Skip, then Apply. Cancel leaves the
current selection intact. A scheme never changes polling addresses or log
directories. The ECU still determines which channels can be read.

Save Logger Scheme writes the selection, units and any live plot selection
to XML. Save a copy after mapping foreign names. Recent Logger Scheme keeps
the last ten successful opens and saves. Clear history leaves files intact.
FastECU uses additional fastecu_* attributes to identify mapped channels,
units, protocol and endpoint. Other software may ignore these extensions.

Time-based graph groups are imported for matched channels. Fixed Y limits
require matching units. Vendor dashboard layouts, alarms, conversion rules,
rates and unmatched entries are retained in the XML without executing them.
The logger uses its own gauges, conversion definitions and polling interval.

## SUBUDS telemetry (experimental)

In Settings > Logger > SUBUDS logger definitions, use Add XML to register one
or more RomRaider definitions. Remove only unlinks the selected path. Keep the
primary
logger file for SSM/OBD. FastECU saves the additional paths as repeated
`value` elements in `subuds_logger_definition_files`. The delay after a batch
reply is `subuds_poll_interval_ms` (10–1000 ms, default 10). Actual sample
rate also depends on the adapter, ECU and number of channels.

Select ISO15765 CAN and ECU, open F3 and pick the definition by family,
request ID and filename. The full path appears below the selector. Examples
from [Jengacat's profiles](https://github.com/Jengacat/subaru-dit-defs/tree/1ced110335877524f633be653ed855738c99be14/logger)
are DIT_Logger_SUBUDS.xml (SH725XX and RH850) and
CB18_Logger_SUBUDS_Experimental.xml (MPC574XR). Use only a trusted XML for
your ECU. The adapter must be dedicated to this session. Use the correct
endpoint from the XML (7E0/7E8 or 7A2/7AA, 500 kbit/s). No endpoint scanning.

After the optional calibration lookup, Start enters the extended diagnostic session and checks the five-byte F182
ECU ID against the selected ecuparams. Exact IDs take priority over explicit XML masks. Each
successful setup clears all temporary dynamic DIDs (2C 03), defines logging
DIDs and reads them in one 22 request per cycle. This changes temporary
diagnostic state. A lost dynamic DID response (7F 22 31) triggers one
session recovery with an ECU ID check and DID rebuild. Transport loss
still requires Retry. SSM groups up to 16 addresses per A8 request.
The live Hz rate counts the data requests sent; the cycle duration measures
complete polling cycles.

The logger shares adapter selection with the main window. The Logger page of
Settings (also via Connect > Settings) controls the CSV filename ({time},
{protocol}, {ecu}, {cal}) and optional local time of day with milliseconds.
Session export is separate.

Diagnostics runs between cycles. Learning reads use exact SUBUDS learning
mappings or available SSM parameters. Only enter SSM FLKC dimensions
verified against the ROM. Leave them at zero to skip the matrix.
DTC clearing requires explicit confirmation. SUBUDS requests all groups.
SSM engine CAN uses OBD Mode 04 for emissions codes, which can also reset
readiness monitors. K-Line clearing is unavailable. Verify on a bench
before vehicle use. Automated tests use simulated responses only.

## Definition checks

Run the XML test executable with logger_METRIC_EN_v370.xml as its argument
to exercise the optional v370 assertions. The ECU list contains 183 direct
SSM channels, 10 calculated ones, 104 switches and 204 extended channels.
120 non-engine entries are excluded. Formula dependencies are polled
automatically and only selected outputs are logged. E145 infers four bytes
from float. E152 excludes ECU ID 7412587207 because the XML maps it to
both FF6620 and FF8C68. OBD loads 98 of 98 entries. PID1b masks out MIL
and wideband lambda uses the unsigned upper word. DS2 and NCS are outside
the logger scope.

Jengacat subaru-dit-defs 889b5f1 loads FA20DIT, FA20 Early and FA24 Early
SSM/OBD channel counts of 46/32, 46/30 and 45/32 respectively.
SUBUDS SH725XX, RH850 and experimental MPC574XR load 79, 124 and 130
channels respectively. Parsing does not establish hardware support.

For a first bench check select one verified channel, compare values and units
with a separate reference recording, then add a second channel, record CSV,
stop during polling, and reconnect. Verify the correct ECU ID and ensure a
mismatched XML cannot start a batch. Hardware validation is pending.

## Live graph

Open the Live graph tab to plot complete acquisition cycles. Choose visible
channels below the graph. Each trace uses its own vertical scale and shares
the time cursor. Drag across a region to zoom and inspect minimum, maximum
and mean. Full range restores the visible history. Pause graph freezes a
snapshot while acquisition and CSV recording continue. The rolling buffer is
limited to 120 seconds, 3000 cycles and 500000 cells. Start resets the graph.

## Offline viewer

Choose File > Open Log File, Ecu > Open Log File, or the folder with a graph
between Open logger and Read from ecu on the toolbar. All three open a CSV
picker in the configured datalog directory without starting the ECU Logger
or acquiring the adapter. Cancel leaves the workspace unchanged.
In the viewer, choose File > Open new log file (Ctrl+O) to replace the log
in the same window. Cancelling keeps the current log. You can also drop a
local file into the viewer. Graph and Samples use the same parsed rows.
subaruEdit SSM CSV files with a trailing comma on every line and a numeric
`Time` column are read as elapsed milliseconds. The final separator does
not add an empty channel. Other supported time headers are FastECU `Time (s)`, RomRaider `Time (msec)`,
`Time (ms)` and `Time` with HH:mm:ss.SSS timestamps. Clock values become
elapsed seconds from the first row, including midnight rollover. Comma,
semicolon and tab delimiters are accepted. Use numeric channels. Empty cells,
`--` and `NaN` appear as gaps. Invalid rows stop import with a line number.
Limits are 64 MiB per file, 64 KiB per record, 512 channels, 500000 rows
and 8 million cells. The viewer reads in small batches on the event loop.

### Graph profile

The left pane supports case-insensitive search, file order, and A–Z or Z–A
sorting. Select All and Unselect All affect only rows matching the search.
Filtering does not hide a checked trace. Drag the divider to resize the pane.
The first log initially selects two channels. Later opens reuse the last
selection by header and units, including the occurrence number for duplicates.
Whitespace and case are normalized. Missing channels stay unchecked and
opening a different format does not erase the saved list. An intentionally
empty selection is also remembered. The profile lives in the active FastECU
config directory in `log_viewer.ini` and is separate from live logging.

Set **Traces per plot** to Separate or 2–10. Consecutive checked rows in
the current sort order share one time axis per group. Additional groups
scroll vertically, with at least 150 logical pixels per plot and extra
space for the legend. Each channel uses its own min/max over the visible
interval. Highlight a row and click **Y scale** or double-click the row
to enter fixed bounds. Use the same bounds to compare absolute values
in matching units. Manual scales, sort order and group size are saved.

### Grid

Choose X, Y and Data to build a colored table from the entire loaded log.
The default RPM vs Load template has 16 load points (0.35 to 5.6 g/rev)
and 16 speed points (800 to 6800 RPM). It selects commanded AFR if the
corresponding subaruEdit header exists. Select missing channels explicitly.
Auto axes calculates 16 equal intervals for each non-constant channel.
Edit either list using increasing numbers separated by spaces (decimal
point, up to 64 per axis). Press Enter to apply. Reload restores the
template or recalculates automatic axes. Save as stores a named template
including channels, points, binning and aggregation. The last selected
custom template is recalled on the next open.

Nearest point assigns ties to the lower value. Upper bound assigns a sample
to the first point greater than or equal to it. In both modes values below
the first point land in the first bin, and values above the last point
land in >>. Missing X, Y or Data values are skipped. Empty cells stay blank.
First and Last follow CSV row order. Average, Minimum, Maximum and Count
use all valid samples in a cell. Hover over a cell for its statistics.
The grid does not interpolate, modify ROMs or use the graph zoom interval.

### Grid template file

Open **Settings > Log Viewer > Log viewer grid templates (XML)**. **Browse…**
validates an existing file, **New…** creates a separate XML file with
the default template and **Default** returns to the system Documents
folder. Open a new log viewer to use the changed location.

An empty `log_custom_tables_file` in `fastecu.cfg` selects
`%Documents%\FastECU\log_custom_tables.xml`. FastECU resolves Documents
through Qt, including redirected Windows folders. On first opening the
viewer with no default file, FastECU creates it and copies valid templates
from the old `log_viewer.ini` once. The INI retains the graph profile and
the original entries. Existing files are left untouched when opening logs.

Each file can contain multiple named tables. For example, rows define
Y and columns define X in this two-by-two grid.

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

**Grid > Save as…** adds a named table to this file with optional FastECU
attributes `x`, `y`, `data`, `view` and `mapping`. For an axes-only template,
select the channels in the viewer. Use **Reload** after external edits.
FastECU refuses to overwrite a file that has changed since loading.
If the file is missing or invalid, automatic axes remain available.

## Definition scope

Generic RomRaider SSM2 parameters/switches (CAN ISO15765 and K-Line),
SSM ecuparams selected by five-byte ECU ID or explicit mask, and OBD mode 01
parameters (CAN ISO15765) are supported. XML supplies addresses/PIDs,
conversion expressions, storage and units. SSM initialization filters
capability bits where present; generic definitions without such metadata
are XML candidates, not ECU-confirmed compatibility. The old logger.cfg
selection is read by exact ECU ID and protocol when the operator has not
edited the selection; no saved configuration is overwritten.
The restricted conversion parser supports arithmetic, parentheses and integer
bit masks/shifts. Other formulas, unsupported storage and unavailable parameters
are not fabricated as zero. SSM1, remote interfaces, 29-bit CAN,
and external sensors are not included. Native Qt XML parsing and live
ECU compatibility are not confirmed in this environment.

## Optional ROM ID masks

FastECU extends RomRaider-style SSM and SUBUDS `ecuparam` entries with
an optional `mask` attribute. This example illustrates syntax only.

```xml
<ecu id="1200000002" mask="FF000000FF">
    <address>0x123456</address>
</ecu>
```

Use ten hex digits for each ID and mask. The example matches 12xxxxxx02.
A set bit must match. Omit the mask for an exact match. An exact match
wins, then the rule with the most set bits. Equally specific matches with
different address lists disable that channel. Invalid or all-zero masks
invalidate the parameter. Use the same data width for all masked variants.
Only share a rule across verified ROMs with identical addresses and decoding.
Reconnect still compares the full ID. Other XML readers may ignore the
extension or reject it when validating against the original DTD.

## Static SSM4 DIDs on CAN

Add the combined XML in Settings > Logger > SUBUDS logger definitions / SSM4.
Choose iso15765, the SSM4 / UDS 22 profile and ECU, TCU or both.
The SSM4 protocol uses one 16-bit DID per parameter. Its address length
is the payload width (1–4 bytes). Use target 1 for ECU, 2 for TCU, or
3 for a shared definition. The TCU module lists exact five-byte IDs in
the comma-separated romids attribute. Do not relabel old SSM files.

The logger reads F182 from each selected module and checks the TCU ID.
Only a silent initial secondary probe allows ECU-only operation. No
transmission type is inferred. Reconnect preserves the session targets.
An unknown TCU ID, a refusal, a pending reply or a driver error cannot
authorize fallback. Disconnect and connect again to repeat the probe.

Batch Polling requests up to six DIDs from one controller per request.
The response must echo them in order with the declared widths. On refusal
or a malformed group the logger retries individually. Disable batching
for controllers that time out on multi-DID requests. SSM4 sends no
dynamic DID definitions. The XML lists candidates, not verified support
for every vehicle. Set FASTECU_SSM4_XML to an absolute path to run the
native mock test against the combined file instead of the small fixture.

## Batch routing

The SSM logger builds A8 batches for one controller at a time. Initialization,
individual retries and the next cycle choose their own route. Only a response
from that route can satisfy the pending request. A missing second CAN filter
stops dual initialization before any request is sent.

For SSM CAN, a TCU module with tester 7A3 and address 7AB (component 204)
maps to the supplied LawId pair 7E1/7E9. The logger does not probe both
pairs. Use tester 7E1 and address 7E9 for a direct TCU definition.
Controller IDs alone do not enable UDS2, Phase4 or KWP2000 services.
The K-Line 18/F0 route here uses SSM2 framing only.

## Logger targets

Select ECU, TCU or both before connecting. The Logger transport selector
is independent of the flashing transport. SSM and OBD use the XML module
and parameter target mask (1 ECU, 2 TCU, 3 both). Dual polling reads
the controllers sequentially in one cycle and labels CSV channels by module.
CAN requires two adapter filters (7E0/7E8 and 7E1/7E9). SSM K-Line
uses 10 and 18 hex. Select one controller if the adapter cannot add a filter.
SUBUDS and diagnostic actions remain ECU-only.

## Settings pages

Settings is the single dialog for application, logger and viewer options.
The Logger window has no private options dialog; Connect > Settings opens this
dialog on the Logger page. Everything saves when the dialog closes.

- Appearance: first/default page, with existing theme, table palette and toolbar settings.
- Logger: General (open full size, auto connect, auto write, Batch Polling,
  SUBUDS reply delay), the OBD / SSM and SUBUDS definition lists moved from the
  former Files page, Recording (CSV name pattern, absolute time, debug log with
  its active-session note) and Appearance (logger font and size, gauge value
  size, columns, console size, extrema). The page reads and writes the same
  `ecu_logger.ini` the logger window uses; the SUBUDS delay stays in
  `fastecu.cfg`. Restore Defaults resets only these option widgets;
  definitions, profiles and selections are never touched.
- Log Viewer: the permanent graph options (label size, traces per plot,
  parameter sorting) sharing `log_viewer.ini` with the viewers, plus the grid
  template XML group moved from the former Files page. Restore Defaults covers
  only the three graph options.
- Folders: current FastECU profile root, calibrations, config, definitions,
  kernels, datalogs, syslogs, plus portable settings when applicable. Calibrations
  and Datalogs retain editable paths and Browse; the other paths are read-only.
  Every row has Open, which opens the displayed location without changing it or
  creating missing folders. The RomRaider definition file list and the EcuFlash
  definition directory moved here from the former Files page.

Applying saved values: fonts, gauge layout, label size, traces, sorting and
the debug log take effect immediately; auto connect, open-full-size apply on
the next logger opening; auto write, batch polling, the SUBUDS delay, the CSV
pattern and absolute time apply on the next start; definition lists reload
after the adapter is released; graph options apply to every open viewer.
An active CSV file never changes its format.

The main menu and toolbar have one non-checkable Open logger action. F3 only
opens the window. Start, Stop, Start file log / End file log and Reset Data are
controlled inside it. The obsolete F4, Space and Ctrl+L main-window shortcuts
are removed. The empty former View menu is removed. All programming actions
and existing adapter-ownership guards remain unchanged.

The default embedded menu is used without profile changes. If you explicitly
launch with `--external-resources` and a custom `config/menu.cfg`, update that
catalog to include `open_logger`, `open_log_file` (File, toolbar off) and
`ecu_open_log_file` (Ecu, toolbar on). Remove the retired logger action
IDs. The existing strict catalog validation rejects stale IDs; the application
will not silently overwrite your custom menu.

## Tests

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
`formula_compare/README.md` for the full FastECU-vs-RomRaider comparison, which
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
Run `tests/test_terminal_acquisition.py`,
`tests/test_checked_serial_facade.py` and `tests/test_j2534_bridge_offline.py`
with Python 3 for the adapter and bridge doubles.

For Windows acceptance verify Settings initially opens Appearance and the
Logger page contains the OBD / SSM XML picker, SUBUDS file list and reply
delay. Confirm both SUBUDS settings persist after a restart and that the
logger window reflects Logger-page changes without a restart where the apply
table says so. Folders contains the active
FastECU directories with working Browse/Open and persisted custom paths.
Verify F3 and the toolbar icon only open or raise one logger window;
load a compatible logger XML and choose units; verify a real ECU value against
a reference logger; check CSV; verify busy warnings in both directions;
Verify Stop drains the current request then releases its own adapter; test negative/timeout/receive responses and failed release.
Check suspend and resume with the target Windows adapter and its driver.


Fix5: the runner also exercises folder opening and CSV finalization on
Windows/non-Windows API doubles. Native folder links are absolute existing
paths and all rows display the same separators. End file log updates the
status only after checked finalization. Native ShellExecuteW and QFile behavior
still require validation on the target Windows installation.
