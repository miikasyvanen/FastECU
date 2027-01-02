# FastECU Logger & Log Viewer

For saved CSV files, skip to the [offline viewer](#offline-viewer).
For troubleshooting and verification, see [Testing](TESTING.md).

## Start logging

1. Open **Settings > Logger**. Add trusted XML files to the OBD / SSM or
   SUBUDS list. Remove unlinks a path without deleting the file.
2. Open **Ecu > Open logger** (F3). Choose the local adapter, transport,
   ECU, TCU or both, then the protocol and definition. Check the full path
   in the selector tooltip or the Console. Choose channels and units.
3. Choose **Connect > Connect to ECU**. FastECU checks adapter ownership,
   initializes the selected controllers and starts polling available channels.
   A busy adapter stays with its current owner. Auto connect on start is off
   by default and requires an available adapter and a usable selection.
4. Choose **Start log file** while polling to record a CSV in the datalog
   folder. **End log file** closes it while polling continues.
5. Choose **Connect > Disconnect from ECU** to stop. FastECU waits for any
   pending reply or bounded timeout, ends recording and releases its adapter.
   Disconnect clears displayed samples and identity. The next connection
   rechecks the selection. Export session history before closing the window.

## Controllers and definitions

Select ECU, TCU or both before connecting. The **Transport** selector
defaults to the vehicle's logging transport when you open Logger or change
vehicles. Choose **K-Line** (SSM2) or **CAN (ISO 15765)** independently of
the vehicle's list and ROM programming settings. The choice survives adapter
and settings refreshes while Logger is open. Disconnect before switching.
If the vehicle has no recognized logging transport, choose one explicitly
before connecting. Raw CAN does not automatically select ISO15765.
Only compatible XML definitions appear. Selecting a plain serial port
hides CAN protocols. Choose K-Line or select a compatible J2534 interface. If the list is empty for K-Line,
add an SSM definition with K-Line support in **Settings > Logger**. SSM and OBD use the XML module
and parameter target mask (1 ECU, 2 TCU, 3 both). Dual polling reads
the controllers sequentially in one cycle and labels CSV channels by module.
Dual CAN requires two adapter filters (7E0/7E8 and 7E1/7E9). SSM K-Line
uses 10 and 18 hex. Select one controller if the adapter cannot add a filter.
SUBUDS and Learning Table Values remain ECU-only. DTC operations use the selected module routes.

Use a single XML with compatible modules for the same protocol in dual
mode. Select at least one available channel per controller. If the secondary TCU
does not respond during identification or has no usable selected channels,
the logger can continue with the ECU. A TCU timeout after a valid ECU
sample also allows ECU logging to continue. Reconnect to retry the TCU.
Adapter failures and unresolved pending replies still require recovery.
Disconnect restores XML candidates and choices hidden by identification.
The next connection checks support again. OBD checks Mode 01 support per controller.
SSM checks capability bits and ROM mappings independently. Generic
parameters without capability metadata are candidates until verified.
A successful XML load alone cannot establish vehicle compatibility.

SSM CAN uses AA for identification. K-Line uses the SSM2 BF handshake
with tester F0 and makes no CAN requests. CAN TCU requires an explicit
7E1/7E9 pair. FastECU rejects 7A3/7AB without redirecting requests.
A missing second CAN filter stops dual initialization before polling.

**Batch Polling** groups up to 16 SSM addresses per A8 request on one
controller. Replies must match that route. Disable batching for individual
reads. RomRaider's K-Line streaming flag `fastpoll` does not control this
option. SUBUDS uses its own grouped read.

**Connect > Fast Polling (K-Line)** is off by default. Before connecting,
select a local serial port (4800 baud, 8N1), SSM and one controller whose
K-Line module declares `fastpoll="true"`. J2534, CAN and dual logging are
excluded. This switch is separate from the legacy Batch Polling setting.
It sends one continuous A8 01 request for up to 16 byte addresses, including
dependencies, even if batching is off. Larger selections use normal reads.
A rejected or incorrectly sized stream falls back to normal reads after
BREAK and a quiet line. Diagnostics interrupt streaming before transmission.
Disconnect before switching to ROM operations. If BREAK or draining fails,
the logger retains the interface. Retry Disconnect and check the cable.
After physical USB loss the ECU may still be transmitting. Confirm the
line is idle before proceeding with a ROM operation.

SSM1, remote interfaces, 29-bit CAN and external sensors are outside
the logger scope. Unsupported conversions and missing samples must not
be interpreted as measured zeros.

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

## Experimental SUBUDS

In Logger choose CAN (ISO 15765), ECU and the matching family, endpoint and
file. Examples include SH725XX and RH850 in
[Jengacat's profiles](https://github.com/Jengacat/subaru-dit-defs/tree/1ced110335877524f633be653ed855738c99be14/logger).
Use a dedicated adapter and the verified XML route at 500 kbit/s
(7E0/7E8 or 7A2/7AA). FastECU does not scan endpoints.
Set the delay after each reply in Settings > Logger (10–1000 ms, default 10).

After optional identification, FastECU enters the extended session
(`10 03`) and reads the five-byte ROM ID (`22 F1 82`) on the selected
route. Verify that every selected channel maps to this ROM. Setup changes
temporary diagnostic state by clearing dynamic DIDs (`2C 03`) and defining
the logging DIDs. Service 22 reads one group at a time. Large selections
are divided into groups that fit the controller limits. Switching groups
redefines the temporary DIDs and can reduce the sample rate. Each completed
cycle produces one CSV row, so values in a row are sampled sequentially.

## Console and identification

Console records connection time, protocol, interface, transport, XML path
and available identifiers. Copy selected text with Ctrl+C. History spans
connections in the same window. CAL ID, CVN and VIN are optional on all
markets and never select ROM mappings. Timeouts without a pending response,
negative replies and invalid values can leave these fields blank.
Transport faults or unresolved Response Pending can prevent startup.

| Mode | Optional identifiers |
| --- | --- |
| SSM CAN | CAL ID, CVN and VIN via 09 04, 09 06 and 09 02 on the primary pair (7E1/7E9 for TCU alone, 7E0/7E8 in dual mode) |
| OBD | CAL ID and CVN on the primary route, subject to support and timeout |
| SUBUDS | Same Mode 09 fields as SSM CAN via 7E0/7E8 before session entry, then F194 for missing RH850 CAL ID and F190 for missing VIN |

On 7A2/7AA, failure to add the optional 7E0/7E8 filter appears in Debug
log only. Logging can continue on 7A2/7AA without those fields.
FastECU attempts a UTF-8 `.txt` console snapshot beside each saved CSV.
Check both files. The text export can fail after the CSV succeeds.
Review VIN, paths and earlier connection events before sharing logs.

## Recovery

Transport loss during polling triggers up to three reconnect attempts with
a one-second backoff. Changed known ECU or TCU IDs, changed adapter or
definitions, or exhausted attempts end recovery and trigger adapter release.
Different known CAL ID, CVN or VIN values produce warnings. Check the
adapter and use **Connect > Connect to ECU** to retry. Unconfirmed release
blocks acquisition and persistent driver errors may require restarting FastECU.

A SUBUDS reply of `7F 22 31` triggers one session recovery with an ID check
and DID rebuild. If the read is rejected again, the logger splits the
group and retries smaller groups (up to 32 splits). A rejected single
channel can be excluded while other groups remain. Setup failures, loss
of transport and a changed ROM ID do not identify an unsupported channel.

A negative or incorrectly sized grouped SSM reply switches to individual
reads at the same cursor for the rest of the connection. The discarded
batch produces no samples. Transport faults still use normal recovery.

An invalid length or NRC 0x31 on a matched individual OBD/SSM read excludes
that channel while other channels remain. Its CSV column stays blank until
reconnect. When the last remaining channel is excluded, polling stops cleanly
with an explicit message - this is not a transport fault, no auto-reconnect
starts and the selection stays intact. Malformed SUBUDS batches still stop
polling to avoid misalignment.

## Parameter selection and recording

Select All and Unselect All affect only visible parameters matching the filter.
After ECU identification, Logger silently unchecks unsupported channels
and starts polling the remaining selection. If none of the selected channels
apply, polling stays off and the status bar explains why. Diagnostics-only
connections also refresh the available channels without starting polling.
If an individual read is excluded during logging, its checkbox clears for
the current polling session. The tooltip explains the exclusion. The saved
selection stays intact and the CSV column remains present with empty cells.
Use XML order, Name A–Z or Name Z–A to sort the list and Dash cards together
without changing the polling or CSV column order. Single units appear as
plain text. A dropdown is available when there are multiple conversions.
An explicitly empty selection stays empty. The logger saves
parameter IDs and unit names by XML path, transport, protocol and endpoint
in `ecu_logger.ini` next to `logger.cfg`. Changing the order of parameters
or conversions in the same XML does not change the selection. Missing units
fall back to the first conversion. ECU capability checks still apply.

**Auto write log on start** is off by default. When enabled it opens
a `.csv.part` before the first cycle. Ending recording, disconnecting,
closing or a polling fault finalizes the CSV. After interruption use
**Logging > Recover partial logs**. Recovery skips the active recording,
validates rows, drops a corrupt trailing line and saves a uniquely named
CSV. It keeps the original as `.recovered`. Delete removes the partial file.

**Save full session** exports completed cycles since the window opened,
including earlier connections and periods with file logging off. It works
while connected or disconnected and leaves recording unchanged. Different
sources or units get separate columns. Missing values stay blank.
Session history uses temporary disk space. Save before closing. A storage
failure can leave only a partial history. Viewer size limits still apply.

### Schemes

While disconnected, select the XML and protocol, then **Logging > Open
Logger Scheme**. Map unmatched names or skip them. Cancel preserves the
selection. Schemes cannot change polling addresses or directories.
**Save Logger Scheme** stores channels, units and plots. Recent Logger
Scheme retains ten entries. Clearing history leaves the files intact.

FastECU can map subaruEdit schemes and import time-based graph groups.
Fixed Y limits require matching units. Vendor layouts, alarms, formulas
and polling rates do not control acquisition.

## Dash and live graph

**Dash > Reset Data** clears extrema only. The next valid sample seeds them.
The footer shows data requests per second (Hz), mean elapsed time per
completed cycle and errors. A cycle can require multiple requests.

Open the Live graph tab to plot complete acquisition cycles. Choose visible
channels below the graph. Each trace uses its own vertical scale and shares
the time cursor. Drag across a region to zoom and inspect minimum, maximum
and mean. Full range restores the visible history. Pause graph freezes a
snapshot while acquisition and CSV recording continue. The rolling buffer is
limited to 120 seconds, 3000 cycles and 500000 cells. Restarting polling resets the graph.

Graph remembers checked IDs per logger profile across reconnects and
restarts. If saved IDs no longer overlap, up to two channels appear by
default. A deliberately empty selection stays empty. An explicitly opened scheme can override that choice.

## Diagnostics

Use **Diagnostics > Connect for diagnostics only** to read codes without
starting a CSV or polling parameters. During logging, requests run between
cycles on the same connection. Select the controller before connecting.
In a dual session, **All modules** reads each controller in sequence.
Search and filter the table, select a row for raw details or copy it.
**Save Report** exports the full results, including stale entries. A failed
read can leave older rows marked stale. Check each service result and time.

| Protocol | Read | Clear |
|---|---|---|
| SUBUDS ECU | `19 02 FF` on the selected XML route, raw 24-bit codes and supported status flags | `14 FF FF FF` for all groups |
| SSM CAN or K-Line | `A8 00` in groups of up to 16 unique addresses, temporary and stored bits from XML | Emissions only via OBD `04` on engine 7E0/7E8 |
| OBD CAN | `03` stored, `07` pending, `0A` permanent, `01 01` readiness, `02` frame zero with raw PID values | `04` on one standard ECU or TCU route |

SSM definitions without a target apply to the engine. TCU needs explicit
target 2 or 3. Two FF bytes are shown as unverified. Missing XML labels do
not hide OBD or UDS codes. A module may refuse individual services.

Clear requires confirmation for a single controller. Save the report first.
Freeze frames, readiness and learned data may be lost. An acknowledgement
triggers another read. Permanent codes can remain. If the result is unknown,
check connectivity and read codes before deciding whether to retry.
The logger never substitutes an ECU reset or retries a clear automatically.

**Learning Table Values** uses exact SUBUDS learning mappings or available
SSM parameters during polling. Only enter SSM FLKC dimensions verified
against the ROM. Leave them at zero to skip the matrix.

## Offline viewer

Use **File > Open Log File** or the toolbar folder with a graph. No adapter
is required. **File > Open new log file** (Ctrl+O) replaces the current log
in place. Cancel preserves it. You can also drop a local file into the viewer.

Choose **File > Settings** to open the Log Viewer page. Label size
(8–28 pt), traces per plot and sorting apply to all open viewers.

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

Select X, Y and Data for the entire log, independent of graph zoom.
Start with RPM vs Load (16 × 16) or use Auto axes. Enter up to 64 increasing
values per axis separated by spaces. Press Enter to apply. **Save as**
stores the channels, axes, binning and aggregation.

Nearest point breaks ties downward. Upper bound uses the first point
at or above the sample. Underflow goes to the first bin, overflow to
`>>`. Missing inputs are skipped. First and Last use CSV order. Average,
Minimum, Maximum and Count use all valid samples. Hover for statistics.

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

Each file can contain multiple named tables. See the [example](TESTING.md#grid-fixture). Rows define Y and columns
define X. Use **Reload** after external edits. FastECU refuses to overwrite
a file changed since loading. Automatic axes remain available if the
template file is missing or invalid.

## Settings and compatibility

**Connect > Settings** opens the central Logger page. Set fonts, gauge
layout, console size, automatic connection and recording, Batch Polling,
Debug log and CSV options here. Filename tokens include `{time}`,
`{protocol}`, `{ecu}` and `{cal}`. Absolute time uses local time with
milliseconds. **Settings > Folders** controls the datalog directory.

| When changes apply | Settings |
| --- | --- |
| On save | Fonts, gauge layout, viewer graphs, sorting and Debug log |
| Next window opening | Auto connect and Open full size logger (maximized by default) |
| Next polling start | Auto write, batching, SUBUDS delay, CSV naming and timestamps |
| After adapter release | Definition lists |

An active CSV keeps its format. Restore Defaults on Logger and Log Viewer
preserves definitions and profiles. The legacy `fastPoll` setting and
single `logger_definition_file` remain readable. Make first selects the
primary XML. Extra files use `additional_logger_definition_files` and
`subuds_logger_definition_files`. Legacy `logger.cfg` selections require
an exact ID and protocol match and an unedited selection.

The default embedded menu is used without profile changes. If you explicitly
launch with `--external-resources` and a custom `config/menu.cfg`, update that
catalog to include `open_logger`, `open_log_file` (File, toolbar off) and
`ecu_open_log_file` (Ecu, toolbar on). Remove the retired logger action
IDs. The existing strict catalog validation rejects stale IDs; the application
will not silently overwrite your custom menu.
