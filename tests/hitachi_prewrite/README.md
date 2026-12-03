# Hitachi regression suites

Candidate based on verified upstream commit `7e66efea` (merged PR #177).
The full scope and validation limitations are documented in the pull request.
These offline tests do not establish native build or hardware compatibility.
Known open issues: SH72543R/SH72544R target CAL ID admission is incomplete,
and a larger ECU can be read using a smaller selected model without proof
of the physical flash size. Treat this as a draft integration candidate.

Run from the extracted source root:

```bash
python3 tests/hitachi_prewrite/run_tests.py --no-sanitizers
```

Default tests use UBSan with a compatible g++ toolchain. Pass `--bin PATH`
to optionally verify a valid local SH7059 ROM read-only, including simulated
wrong-size readback and geometry checks; correction/reversal occurs only in memory. No private ROM, captures, adapter DLL, old installer or
backup directories are included. These tests are not native Qt or ECU tests.


Fix5: the preparation suite now executes the actual `connect_bootloader()`
with ECU/geometry boundary doubles. It asserts voltage and RPM are sampled
exactly once before the first programming authorization and before the SH7059
read-only geometry boundary; both normal entry routes, fallback, recovery,
read-only operations, Test Write and unresolved transport failures are checked.
The real geometry/read-session functions remain covered by the read suite.
