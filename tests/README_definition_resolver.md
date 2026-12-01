# Definition resolver regression checks

The EcuFlash and RomRaider loaders now share an inheritance core. XML IDs are
lookup keys; a ROM is identified by its explicit `internalidaddress` and
`internalidstring` (ASCII or hexadecimal), not by the XML file name. The
resolver follows EcuFlash `include` and RomRaider `base` references, applies
child overrides to metadata, named scalings, tables and axes, diagnoses missing
references, cycles and conflicting duplicates, and does not inherit a parent's
ROM identity. An invalid primary definition can fall back to the enabled
secondary format without leaving partially parsed tables.

This contribution deliberately targets the existing calibration editor and
keeps the existing build configuration (including C++11), flash protocol alias
selection, checksum dispatch, and compact WRX02 padding path. It does not
introduce a new ROM document model. Tables are checked for a complete in-ROM
linear footprint, including storage width, dimensions, start position and
interval. ROM and definition files are only read by the resolver.

The legacy editor cannot correctly represent every RomRaider layout. Masked
cells, bitwise switches, padding, swapped/flipped axes, unsupported storage,
little-endian floats, invalid dimensions, missing inverse scaling,
and other unsupported layouts are excluded with log messages rather than
silently mapped to incorrect bytes. Only the preferred scaling is exposed;
interactive alternative scaling and advanced layouts belong to later editor
contributions. Existing legacy WRX02 flash/padding behavior is not validated
by this work. Do not treat successful table loading as proof that an ECU can
be programmed safely.

## Offline regression test

Requires a C++11 compiler and libxml2 development files. The application still
uses Qt for XML parsing; libxml2 is only a dependency of this test.

From the repository root:

```sh
g++ -std=c++11 -Wall -Wextra -Werror -O1 -fsanitize=undefined \
    -fno-sanitize-recover=all tests/definition_resolver_test.cpp \
    $(pkg-config --cflags --libs libxml-2.0) -o /tmp/definition_resolver_test
/tmp/definition_resolver_test
```

Optional external regression inputs (not distributed with FastECU): the
FB16DIT EcuFlash Metric base definition, LF76400Q and LF76500Q leaf definitions,
and their respective 2 MiB ROM files. Run the same test with five arguments:

```sh
/tmp/definition_resolver_test BASE.xml LF76400Q.xml LF76400Q.bin LF76500Q.xml LF76500Q.bin
```

The test exercises the production C++ inheritance/normalization code through an
independent XML adapter. It checks explicit ROM identities, file selection,
inheritance precedence, malformed/ambiguous definitions, static axes,
selectables, format fallback and linear bounds. The optional inputs verify both
real identities, mapped tables and axis footprints. No original file is edited.

## Native acceptance before merging

- Build on a supported Qt 5 and Qt 6 configuration using the existing qmake
  project (no libxml2 dependency in the application).
- Open representative EcuFlash and RomRaider definitions and ROMs in the main
  calibration editor, including a multi-level inherited definition, a scalar,
  a 2D curve, a 3D table, a static axis and a selectable table.
- Verify table names, addresses, scaling, units, row/column counts and values
  against the source definitions. Edit a disposable ROM copy and independently
  check which bytes changed. Verify the source ROM/XML remain unchanged.
- Test missing/ambiguous definitions, primary-format failure and successful
  fallback. Change the configured definition path/list and reopen a ROM.
- Check existing legacy WRX02 files and native supported table types that are
  not represented by the optional fixture pair; report exclusions and any
  differences from the existing editor.

The offline checks are not a native Qt build, a GUI acceptance test, or a
hardware test. Keep the contribution in draft until these are completed.
