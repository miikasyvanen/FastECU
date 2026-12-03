# ROM-bound checksum and protocol selection (R17)

Checksum correction during Save/Save As is based on the document, not the
currently selected vehicle or connection. The linked XML's original
flashmethod, memmodel, checksummodule, image size and internal ID determine the
Hitachi profile. Explicit contradictory metadata is rejected. An absent checksum
module is accepted for an otherwise matching family or explicit protocol name.
The optional make must be Subaru if present.

| MCU | Expected FastECU protocol | Size | BE16 sum range (end exclusive) |
| --- | --- | --- | --- |
| SH7059 | sub_ecu_hitachi_sh7059_can | 0x180000 | [0x8000, 0x180000) |
| SH72543R | sub_ecu_hitachi_sh72543r_can | 0x200000 | [0x6000, 0x200000) |
| SH72544R | sub_ecu_hitachi_sh72544r_can_2_5mb | 0x280000 | [0x6000, 0x280000) |

All three sums are modulo 65536 with target 0x5AA5. Expected start/end
markers and matching boot/application format words are mandatory. SH7059
also checks the ASCII calibration ID at the known LF6A200A or upstream AF5G
catalog offset and mirrored part number. Upstream now registers SH7059 with
MCU `SH7059` and implements its transport and Test Write. For all three sizes,
correction adjusts only the existing final BE16 balance
word and verifies the result. The arithmetic is shared with the existing
checksum module. An already valid image is unchanged. The live document is
updated only after successful atomic file commit. Invalid or unsupported
profiles require explicit consent to save an uncorrected image; they cannot
silently select a different checksum. The current Hitachi checksum status is
refreshed after document edits, Undo/Redo and successful Save/Save As.

Other existing checksum modules retain their calculations. Local save uses a
resolved document catalog row, including its checksum policy and MCU, with an
explicit uncorrected-save decision when the profile is unresolved or invalid.
No live arithmetic verification is newly claimed for those legacy modules.

## Connection binding

The active ROM in Calibration Files selects an unambiguous registered protocol.
Both transport lists and the selection metadata are updated together. The
`subaruhitachi` family alias resolves using the exact Hitachi profile, not the
first/last XML alias match. Legacy aliases resolve by exact name or equivalent
catalog rows, with memory model and known image size used to disambiguate.
Conflicting catalog rows and unknown images are not automatically bound.
The current compatible vehicle row is preferred; otherwise the first equivalent
row supplies the display/connection settings. This does not identify a vehicle.

Manual connection selection is available without a document. An explicit
manual choice remains scoped to the current document until it is reselected
or another document becomes active. An unresolved ROM cannot inherit write
permission from another ROM; legacy/raw workflows require explicit manual
selection, and a known Hitachi profile cannot be bypassed by selecting a
mismatched protocol. Compare pane focus does not change the main-window target.
During an active terminal, diagnostic operation or logger, the connection is
not switched; the status indicates a mismatch, and write admission requires
an appropriate document binding in addition to the existing catalog permissions.
Reselect the document once the connection is idle if necessary.

Write/Test Write also use the existing permission checks. The Hitachi
preparation path verifies the same profile and correction; it rejects invalid
or mismatched images. No flash transport, driver, command sequence, recovery
functionality, or new programming permission is introduced by this PR beyond
what is already present in upstream master. The new SH7059 transport has not
been hardware-validated by this synchronization. A valid checksum
is not proof of ECU compatibility.

## Offline checks

```sh
python3 tests/test_hitachi_checksum_profiles.py
python3 tests/test_rom_workspace.py
python3 tests/test_r17_protocol_binding.py
```

These compile production C++11 core and extracted adapter/workspace/UI logic
with UBSan and minimal Qt/I/O/transport doubles. Tests cover profile/identity
conflicts, invalid markers, all three Hitachi sizes, registered SH7059, unchanged
valid images, two-byte correction, independent checksum sums, ambiguous/duplicate
catalog rows, local save independence, failed/canceled save, document selection,
manual selection, transport list updates and active-operation guards. They are
not native Qt or hardware tests.

Optional matching real XML/BIN fixtures (not included):

```sh
python3 tests/test_hitachi_checksum_profiles.py \
  --templates /path/to/read-templates.zip \
  --fixture /path/to/definition.xml /path/to/rom.bin
```

The original profile development used two matching 2 MiB SH72543R images
with independently confirmed sums of 0x5AA5. R17's new offline tests use
synthetic images; real SH7059/SH72544R verification and native builds remain
pending. No real ECU operation was executed.
