# Unified HEX editor and ROM comparison

This change integrates the HEX editor, ROM Compare, ECU Differences and TXT export into one contribution, on top of the definition resolver, ROM workspace and checksum inspection changes. It uses the existing document identity and byte history for linked ROMs. Table definitions are resolved once through the common loader; the inspector preserves additional validated layout information without exposing unsupported layouts to the legacy map editor.

## Behavior and limits

- A single editor can show one or two ROMs; Compare ROM opens the same editor. Linked edits, Save/Save As and Undo/Redo use the workspace document. Data edits are fixed size and must not invalidate ROM identity. Closing a view does not silently discard the linked document's edits.
- In single-ROM mode the regular table inspector remains available; compared pickers, difference pages, scan controls and transfer buttons are hidden. Compare explicitly opens a picker or file chooser, and comparison controls disappear again on close. ROM Tools > Table Inspector switches between raw-only and table views. Closing either side restores the surviving map and history without an extra cursor move.
- Data Inspector is an independent closable modeless tool window, following the active ROM/cursor. Candidate search results also stay modeless and open after navigation. Navigation checks the captured image revision and rejects stale results after image/definition changes.
- The editor's normal frame is constrained to its current monitor's available work area on show, monitor changes, work-area changes and monitor removal. Scrollable content remains reachable on small screens; normal/maximized geometry persistence is retained. The helper is independent of diagnostic transport.
- F10 cycles original, compared and delta table modes. F11 applies compared data to the original when technical layouts and axis definitions are compatible. With equal decoded axes, selection limits transfer; with unequal verified stored axes, a confirmation transfers the entire map and stored X/Y axes in one undoable operation (shared axes can affect other maps). Different XML files and calibration IDs are allowed; when defaults differ, use an explicitly shared alternate XML scaling with identical stored representation and forward/inverse expressions. Both panes display the common units. Incompatible dimensions, storage, masks, axis structure, static labels, unverified values, or absent common scaling still block Apply and explain why. Delta is compared minus original; applying does not save to disk. Physical tables support F2/double-click absolute-value dialog, +/- coarse step and Ctrl+/- fine step using XML increments. Delta and read-only cells cannot be edited.
- Selecting a table in ECU Differences places the first data row at the top of each HEX pane, limited by the last valid scroll page. Ordinary cursor navigation is unchanged.
- The application sets a stable Qt organization/application name before constructing its windows. HEX geometry and preferences are stored in that QSettings namespace; failed geometry writes emit a warning.
- ECU Differences reports changed stored table/axis entries separately from unavailable comparisons. Address differences compare all bytes, not just defined tables. Export uses the completed current scan and atomic file replacement; ROM paths cannot be used as report destinations.
- Validated extended RomRaider layouts are inspector-only. Unsupported geometry is skipped, rather than guessed. Linked legacy WRX02 padded layouts remain read-only in this contribution; no new write mapping is introduced.
- Checksum inspection is read-only. Save uses the existing workspace checksum policy. This contribution does not change diagnostic transport, programming algorithms, global themes or application localization.

## Tests

From the source root, on a host with Python 3 and a C++ compiler, run the `tests/test_*.py` scripts individually. These exercise core algorithms and extracted production functions using doubles; they do not establish native Qt compatibility. The three independent C++ tests can also be compiled and run directly (Linux example):

```sh
g++ -std=c++11 -O1 -Wall -Wextra -Werror -I. tests/rom_inspector_core_test.cpp -o /tmp/rom_inspector_core_test
/tmp/rom_inspector_core_test
g++ -std=c++11 -O1 -Wall -Wextra -Werror -I. tests/romraider_layout_test.cpp -o /tmp/romraider_layout_test
/tmp/romraider_layout_test
g++ -std=c++11 -O1 -Wall -Wextra -Werror -I. tests/definition_resolver_test.cpp $(pkg-config --cflags --libs libxml-2.0) -o /tmp/definition_resolver_test
/tmp/definition_resolver_test
```

The resolver test optionally accepts five fixture paths in order: base EcuFlash XML, LF76400Q XML, LF76400Q BIN, LF76500Q XML, LF76500Q BIN. It verifies definition resolution, geometry-matched data/axes, independent raw comparison and every emitted TXT byte row. No external fixture is distributed.

Native widget smoke test (Qt 5/6 with C++17 and OpenSSL development headers, example):

```sh
mkdir -p build/hex-editor-test
cd build/hex-editor-test
qmake ../../tests/hex_editor_test.pro
make
./hex_editor_test
```

The smoke test uses temporary ROMs and settings and does not require an ECU. Actual application builds and interactive checks of both Qt versions, Windows layout and lifecycle remain required before release. In particular check cross-window updates, closing the middle document, edits during comparison scans, save cancellation, file errors, unsupported definitions, and export of current unsaved data.

The cross-definition regression `python tests/test_cross_definition_scaling.py` runs actual normalization, series conversion and map compatibility helpers with Qt string doubles. It optionally accepts `--fixtures BASE XML_A BIN_A XML_B BIN_B ROMRAIDER_XML` for the two LF76400Q/LF76500Q samples. This test checks explicitly shared alternate scalings, but does not establish a native F11 event or validate all definitions. The Qt smoke test additionally checks top-row table navigation and transfer between different declared scaling defaults, including atomic transfer of unequal stored axis values, confirmation/cancel and Undo/Redo.

R3 regression coverage: `test_rom_close.py`, `test_compare_ui.py`, `test_single_rom_tools.py` and `test_window_fit.py` exercise close/cancel/survivor transitions, comparison visibility, preservation of legacy menu actions, repeated candidate navigation and stale results, and screen geometry. Native `hex_editor_test.cpp` additionally exercises the actual dialog lifecycle and modeless navigation; native execution is still required.

R4 regression: ROM Structure opens modeless results with Start/End address navigation at the top of the selected HEX view (subject to EOF). Repeated navigation does not close the window; stale results after ROM changes are disabled. Apply explicitly publishes each successful batch to the authoritative document once, confirms its bytes, shows the first actually changed byte in both ROM panes and retains local dirty highlighting even after the corresponding compared bytes match. Main-window map and category fonts reflect changed stored data or axes against the saved image, including overlapping maps; Undo, Redo and save recalculate the flags without rebuilding the tree. Unverified definitions are not marked. Native smoke tests cover the dialogs, painting, rejected and repeated linked Apply, and the actual tree widget. They require a Qt SDK.

R5 research and display tools:

- Find Table Candidates accepts an explicit hexadecimal start address within the chosen ROM/selection. Each page contains at most 200 candidates; Next page resumes at the next untested X-axis start, including overlapping candidates. Search remains heuristic: it assumes ascending contiguous axes followed by row-major data, with operator-selected shape/storage/endian. The search snapshot is limited to 8 MiB. An empty page can still have a continuation when the work budget is reached.
- The selected candidate's data start is marked purple in HEX and in the result list. The modeless results dialog contains a read-only table preview with independently adjustable X/Y sizes, addresses, storage, endian, units and forward/inverse formulas for the data and both axes. The arithmetic evaluator supports x, numbers, +, -, *, / and parentheses. Export creates an unverified EcuFlash table fragment with explicit scaling, not an installed or proven definition. The inverse must reproduce every currently previewed stored value. The operator must review the physical-file addresses, ROM identity, layout and meaning before inserting the fragment into an EcuFlash definition. Neither preview nor export edits ROM bytes.
- The toolbar has HEX, UInt8, UInt16 and UInt32 modes shared by both HEX views and Address differences, with an explicit endian selector for multi-byte words. Addresses remain hexadecimal. Numeric inspection uses unsigned decimal values, aligned to offset zero, with complete words per row and a missing/incomplete value shown as `--`. Direct byte editing/paste/insert/delete is available in HEX mode; table editing and workspace history remain available independently. Numeric mode is not a conversion of the ROM. Returning to HEX restores the configured row size.
- Address differences has four virtual columns: Address, Original ROM, Compared ROM, Diff. HEX/UInt8 shows each differing byte; UInt16/UInt32 groups all changed bytes in a word into one aligned row. Diff is signed decimal Compared minus Original in the selected width/endian, with 64-bit arithmetic for the entire UInt32 range. Missing or incomplete words have no numeric delta. Selecting a row navigates to its starting byte (logical Flash correspondence for WRX02). The original raw ranges, byte counts and TXT report remain independent of display format.
- `test_hex_research_display.py` exercises production search pagination, preview formulas, exact byte/word indexing, alignment, incomplete words and signed deltas under UBSan. Native widget smoke tests exercise the candidate dialog and numeric modes. A successful offline test run does not establish native Qt rendering or EcuFlash GUI import of a generated fragment.

R8 candidate preview: compact interactive five-digit column defaults, full-value tooltips, a horizontal splitter (results/parameters left, preview right), Show Table/Close table, explicit double-click and Enter. `test_single_rom_tools.py` compiles the production selection/visibility/navigation callbacks with widget doubles and checks source wiring. The native `hex_editor_test.cpp` test covers a synthetic 16×16 uint16 surface, retained manual widths, long scaled values, single/double click, Enter and stale-search handling. Native Qt execution is still required.
