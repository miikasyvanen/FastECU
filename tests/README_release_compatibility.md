# HEX editor and release compatibility verification

This contribution adds the unified HEX/ROM comparison and Table Inspector on top
of the integrated upstream PRs #170-174, then addresses the release-compatibility
findings. The existing Remote Terminal compatibility path is retained; no new
server-side exclusive ownership protocol is claimed.

## Compatibility changes

- Restore valid 1x1 2D XML tables as scalar values in the legacy calibration
  view, preserving their real geometry in Table Inspector. Validate data and
  axis ranges before normalizing. Accept legacy direct static X-axis data, but
  reject ambiguous mixed axis layouts.
- Find/Replace counts only successful changes, advances in the correct direction,
  honors skip/cancel, and rejects length-changing edits to workspace ROMs.
- Tools > Raw Binary Editor (menu action `raw_binary_editor`) opens detached
  copies using physical file offsets, including legacy WRX02. It permits length
  changes, never attaches files to a programming workspace, and saves only to a
  new path without checksum correction. Linked legacy layouts remain protected.
- `--portable <absolute-directory>` opts into a separate profile; normal startup
  still uses Documents/FastECU. `--external-resources` opts into external menu,
  protocol and kernel files. Catalog validation retains protocol identities,
  vehicle indices, dispatch and transport contracts; operation permissions can
  only be narrowed. Missing or invalid external catalogs do not authorize a new
  operation. An external kernel is not an independently verified kernel: Test
  Write remains blocked for unverified external kernels. No hardware
  compatibility claim is made for those kernels.

## Offline verification

The candidate passed 40/40 test invocations (34 Python suites and six C++ test
executables, including source-wiring checks). Compiled C++ tests used C++11,
`-Wall -Wextra -Werror` and libxml2 where required. Results include 18
Find/Replace cases (compiled production logic with Qt/undo doubles), 670
resolver checks, 21 resource catalog assertions, 391 inspector-core scenarios,
53 target/geometry checks, 230475 RomRaider layout assertions and 1222 export
checks. The Denso reference comparison matched 648 geometries, types and
float32 coefficients; the Hitachi descriptor comparison matched 12356 rows
across 41 differential fixtures. Existing Remote Terminal, bridge, logger,
workspace and profile regressions also passed.

An additional libxml2 adapter using production normalization was checked on
four real ROMs and their definitions: A8DH200O 274/274 (previously 226 in the
legacy view), LF9F000R 1552/1552, LF76400Q 1717/1717 and LF76500Q 1717/1717.
All 5260 addressed tables normalized in both views. The ROMs and private XML
inputs are not included. These checks are not a native Qt loader test.

Example reproducible checks from the repository root:

```sh
python3 tests/test_find_replace_r14.py
python3 tests/test_user_paths.py
g++ -std=c++11 -O2 -Wall -Wextra -Werror -I. $(pkg-config --cflags libxml-2.0) tests/r14_catalog_test.cpp $(pkg-config --libs libxml-2.0) -o /tmp/r14_catalog_test
/tmp/r14_catalog_test config/menu.cfg config/protocols.cfg
```

The full native Qt build, interactive GUI tests (including raw-copy file dialogs
and saves), Windows J2534 ABI, and real ECU/remote hardware validation remain
NOT_RUN. The candidate must remain a draft until dependency and build review.
