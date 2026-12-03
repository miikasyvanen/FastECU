# Hitachi checksum profiles (read-only)

The EcuFlash `subaruhitachi` family alias is ambiguous. The checksum profile
is derived independently from the linked definition's flashmethod, memmodel,
checksummodule, actual image size and matching eight-byte ASCII internal ID.
Explicit contradictory metadata is rejected. An absent checksum module is
accepted for an otherwise matching family or explicit protocol name. The
optional make must be Subaru if present.

| MCU | Expected FastECU protocol | Size | BE16 sum range (end exclusive) |
| --- | --- | --- | --- |
| SH7059 | sub_ecu_hitachi_sh7059_can | 0x180000 | [0x8000, 0x180000) |
| SH72543R | sub_ecu_hitachi_sh72543r_can | 0x200000 | [0x6000, 0x200000) |
| SH72544R | sub_ecu_hitachi_sh72544r_can_2_5mb | 0x280000 | [0x6000, 0x280000) |

All three sums are modulo 65536 with target 0x5AA5. Before inspection the
image must have the expected start/end markers and matching boot/application
format words. The SH7059 layout also checks the fixed ASCII calibration ID
and mirrored part number. SH7059 is **offline only** in the current upstream:
there is no factory Hitachi SH7059 dispatcher. A configuration entry alone
cannot establish transport support.

The two SH7254x profiles are checked against the existing vehicle-expanded
protocol catalog (make, exact protocol name, MCU, checksum policy). Missing
or contradictory entries are reported separately from the arithmetic result.
The range matches the existing `checksum_ecu_subaru_hitachi_sh72543r.cpp`.
No correction algorithm, firmware data, flash driver or programming path is
changed. The SH7059 geometry comes from our existing offline Hitachi profile.

The common ROM-open hook runs before the existing checksum-module display
rewrite. Only the known Hitachi family/explicit aliases are deferred from the
old first/last-match XML parsing. Their original alias lookup is replayed to
preserve legacy transport selection (EcuFlash first match, RomRaider last
match). This avoids requiring changes to either legacy parser or the new XML
resolver proposed in PR #171. A disagreement with the expected checksum
profile is visible in ROM Info; this PR does not fix or authorize automatic
transport selection. In particular a generic SH72544R definition can still
map to SH72543R in the legacy selection path. Binding and enforcing the
correct programming protocol is deliberately a separate contribution.

The additional ROM Info entries are explicitly labeled **Checksum on open
(not live)**. They are a snapshot of the loaded bytes, not a validation of
subsequent edits, the selected adapter, the current ECU or programming safety.
A matching checksum does not establish ECU compatibility.

## Offline checks

From the repository root, with Python 3 and g++:

```sh
python3 tests/test_hitachi_checksum_profiles.py
```

Optional external fixtures (not included in this repository):

```sh
python3 tests/test_hitachi_checksum_profiles.py \
  --templates /path/to/read-templates.zip \
  --fixture /path/to/definition.xml /path/to/rom.bin
```

Repeat `--fixture` for each matching definition/BIN pair. The read templates
only establish metadata mappings, not image identities. The test compiles the
actual C++11 core and the production ROM-open profile helper with UBSan and
minimal Qt doubles. The checks cover geometry, alias/explicit method
conflicts, missing IDs, invalid/overflowing addresses, marker mismatches,
valid and invalid sums, both legacy alias lookup orders, registry conflicts,
SH7059 offline-only behavior, and unrelated aliases in the actual catalog.
The optional tests compare the C++ result against an independent Python
big-endian sum and ensure the original XML/BIN hashes remain unchanged.

The fixtures used during development were two matching 2 MiB SH72543R images
and their EcuFlash definitions. Both independent sums were 0x5AA5. SH7059 and
SH72544R have synthetic image coverage, not real image validation.

## Native acceptance (not run in the offline environment)

- Build on the supported Qt5/Qt6 Linux and Windows toolchains.
- Open matched EcuFlash and RomRaider definitions, verify the expected profile
  and the independently calculated checksum in ROM Info. Open several ROMs
  and ensure each retains its own load-time status.
- Test explicit method/MCU/module conflicts, incorrect identity, wrong sizes,
  missing registration, invalid markers, and no linked definition.
- Compare behavior with the original protocol catalog and a custom catalog;
  verify that unrelated aliases and the legacy checksum dispatch are retained.
- Edit a map and verify the information is clearly marked as an open-time
  snapshot. No live checksum calculation or shared HEX editor is added here.
- Test real SH7059/SH72544R images separately. Do not infer write compatibility
  or safe hardware operation from the offline checksum tests.
