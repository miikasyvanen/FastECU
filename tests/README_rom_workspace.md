# ROM workspace validation

This change keeps the existing definition parsers, flash protocols, and map
formatting. Each main-window ROM owns a stable document ID, byte history, and
saved baseline. Tune actions are grouped into transactions, and visible maps
are refreshed from the authoritative bytes after a transaction or undo/redo.
The range check may conservatively refresh more maps than strictly necessary.
Legacy WRX02 still uses its existing normalized/padded buffer and full refresh.

Save/Save As resolves checksum from the document's own linked definition,
not the selected connection. It runs correction on a copy, checks the output
size, and uses QSaveFile. The live document and saved baseline change only
following successful commit. Unresolved/unsupported profiles require explicit
consent for an uncorrected save. Hitachi SH72543R/SH72544R correction is verified
before commit; other existing modules retain their arithmetic. Current Hitachi
status is refreshed after edits and history operations. Selecting an active ROM
also resolves its registered protocol independently, subject to connection-state
and compatibility checks. See README_hitachi_checksum_profiles.md for R17's
scope and limitations. New ECU readbacks have unique raw backup files and remain
unsaved documents until explicitly saved. The old detached HEX window remains a
snapshot, not a second linked editor; it now asks for an output filename.
Uncommitted inline cell edits and unsupported legacy multi/non-blob selectors
are disabled instead of presenting changes which are not written to ROM bytes.

## Offline checks

From the repository root, with Python 3 and g++:

```sh
python3 tests/test_rom_document_history.py
python3 tests/test_rom_workspace.py
```

Both compile production C++11 code with UBSan and minimal Qt doubles. The first
compares the real history implementation to a reference model, including 2,000
seeded operations. The second extracts the production document ID, history,
save/close confirmation, and overlap functions; it exercises independent
buffers, failure/cancellation, saved baselines, path aliases, checksum output
size, capacity, and data/axis range decisions. Its I/O and checksum calls are
doubles; the tests do not exercise a native QSaveFile or the actual checksum
algorithm. Static assertions additionally check the edit/refresh wiring.

## Native acceptance checklist (not run in the offline environment)

- Build with the project's Qt5/Qt6 toolchains on Linux and Windows.
- Open two different ROMs; reopen the same canonical path without duplicating
  a document. Attempt to exceed the existing 100-ROM capacity.
- Open maps for three ROMs; close the middle ROM and edit the remaining maps.
  Verify selection, window titles, check states, and history isolation.
- Test Tune increment/decrement, set, interpolation, clipboard paste, switches
  and blob choices; verify the bytes and overlapping data/axis maps, then undo
  and redo. Test selection/scroll restoration and static axes.
- Verify Save, Save As, canceled dialogs, failed disk writes, duplicate paths,
  unresolved-profile prompts, checksum cancellation, and saved-state indicators.
- Test Save/Discard/Cancel on document and application close. Verify all dialogs
  remain bound to the correct document while processing Qt events.
- Check the readback backup naming and unsaved lifecycle using a controlled
  diagnostic read; do not infer programming safety from offline tests.
- Confirm detached HEX snapshots do not silently save over the original file.
  A shared editable HEX document is intentionally left to a later contribution.
- Regression-test existing definitions, WRX02, special table types and native
  transport behavior; no real ROM, vendor DLL or private fixture is included.
