# Comparing FastECU and RomRaider logger conversions

Run from the repository root with Python 3 and g++ (C++11). The Java
checks also need a JDK and a RomRaider source tree with `lib/common/jep.jar`.

## What is compared

* **FastECU side** — `fastecu_eval.cpp`, compiled against the production
  `ecu_logger_core.h` (`storage()`, `decode()`, `Expression`). No conversion
  logic is re-implemented. The load-time acceptance rule mirrors
  `parseParameter()` in `ecu_logger_definitions.h` (an expression survives
  when it evaluates for x = 1, 0 or 100).
* **RomRaider side** — `RomRaiderEval.java`. Byte decoding mirrors
  `EcuParameterConvertorImpl.convert()`; every expression is
  evaluated by the **real** `JEPUtil`/`BitWise` classes compiled from the
  RomRaider tree with its own `lib/common/jep.jar`. Switch records mirror
  `EcuSwitchConvertorImpl.convert()`.

`--verify-oracle` differentially tests the Java mirror against the real
`EcuParameterConvertorImpl`/`EcuSwitchConvertorImpl` classes (compiled with a
minimal `Settings` stub; `GaugeMinMax` and the converter interfaces come from
the real tree). One documented deviation: escaping exceptions (e.g.
`BufferUnderflowException` for a short "float") are classified as
`ROMRAIDER_ERROR` instead of crashing the batch.

## Scope

SSM and OBD accept decimal XML target masks 1 (ECU, default), 2 (TCU)
and 3 (both). SUBUDS, SH725XX, RH850 and MPC574XR use only the ECU bit.
DS2 and NCS are outside scope. The report counts direct conversions per
unit and ROM variant, plus switches. Shared entries count once. JSON
`stats[].records_by_target` separates ECU, TCU and shared records.
Identical conversion signatures reuse one set of RAW vectors across
controllers. Vector counts therefore differ from channel counts.

Switches are compared through the expression FastECU synthesizes in
production, `(x>>bit)&1`. Calculated (`depends`) channels resolve dependencies
by file, protocol, controller, ID and requested units (dependency values come from the
oracle, so both engines expand the identical expression); nested calculated
references (e.g. P242 -> P200) are resolved in rounds.

Not covered by this harness (documented limitations):

* Address-length resolution on the wire (the comparison is conversion-level:
  both engines receive the same value bytes).
* The two intentional v370 OBD rewrites applied by production `parseParameter`
  (PID1b, wideband O2). The core layer compares the literal XML expressions;
  the rewrites are asserted by `tests/ecu_logger/xml_test.cpp`.
* `replace` elements (display-only string substitution, unused by these files).
* Transport/endpoint selection (conversions are transport-independent).

## RAW vectors

Fixed seed 20261231. One-byte storages: all 256 values. Two/Three/Four-byte:
boundary sets plus 96/48/96 random values. Floats: 25 curated values plus 48
random finite patterns plus `+inf`, `-inf`, `NaN` patterns. Both engines
receive identical bytes; endianness is applied by each engine per its own
production rule (FastECU reads `endian` for SUBUDS only, RomRaider for all
conversions).

## Reading the verdict

PASS means zero MISMATCH, DERIVED_MISMATCH and REFERENCE_MISMATCH cases.
Numeric comparisons use `math.isclose` with relative tolerance `1e-9` and
absolute tolerance `1e-12`. Check the input filenames and hashes, rejected
parameters, unverified records and unresolved dependencies separately.
A passing run can include skipped inputs. It cannot certify wire routing
or availability on a specific ROM.

| Category | Meaning |
|---|---|
| MATCH | values within tolerance on identical RAW data |
| MISMATCH | both engines computed different numbers (unexpected; fails the run) |
| FASTECU_EXPR_REJECTED | FastECU load-time acceptance rejects the expression (conversion not loaded) |
| FASTECU_CONVERT_SKIPPED | production `parseParameter` width/endian rules skip the conversion |
| FASTECU_ENDIAN_INVALID | SUBUDS conversion with an endian value FastECU rejects |
| FASTECU_DECODE_FAIL | FastECU decode rejects the RAW bytes |
| ROMRAIDER_PARSE_FAIL | JEP cannot parse the expression; stock RomRaider shows 0 (superseded by the REFERENCE_* categories below) |
| REFERENCE_MATCH | JEP cannot parse the expression, but FastECU agrees with the independent Python reference value for one of the four known contracts |
| REFERENCE_MISMATCH | FastECU disagrees with the independent Python reference (unexpected; fails the run) |
| REFERENCE_UNVERIFIED | JEP cannot parse this expression and no independent reference contract covers it |
| ROMRAIDER_NAN_ZERO | RomRaider maps a non-finite result to 0 |
| ROMRAIDER_ERROR | exception escaped the RomRaider conversion |
| EXPR_FAIL_VS_ROMRAIDER_OK | FastECU fails for this value, RomRaider computes |
| NONFINITE_INPUT | RAW float is inf/NaN: FastECU invalidates the sample, RomRaider shows 0 |
| BOTH_REJECT | both engines fail (e.g. division by zero at RAW=0): FastECU invalidates the sample, RomRaider shows 0 |
| DERIVED_MISMATCH | calculated-channel expansion differs (fails the run) |
| DERIVED_REJECT | one or both engines rejected an expanded expression |
| DERIVED_CYCLE | circular/too deep calculated reference (not compared) |
| ORACLE_NOT_APPLICABLE | record outside the oracle's faithful range (see below); excluded from the numeric comparison |

## Oracle applicability

The following cases are excluded from verified numeric coverage.

* storage types the oracle misreads - anything outside `uint8/uint16/uint32/
  int8/int16/int32/float` (`uint24` decodes capacity 3 as 0, `float32` takes
  the integer branch, an unknown or empty `storagetype` is decoded signed);
* 24-bit widths - with or without a `storagetype` attribute (a fallback width
  of 3 is decoded as 0 by the oracle just the same);
* non-SUBUDS rows carrying `endian="little"` - FastECU applies the endian
  attribute to SUBUDS only (`ecu_logger_definitions.h`), the oracle would
  decode a different byte order.

Without `storagetype`, unsigned fallback widths of 1, 2 and 4 bytes
remain comparable subject to the same byte-order restriction.

## Independent reference values

JEP cannot parse four C-style expressions used by Jengacat OBD. Python
evaluates their unsigned big-endian contracts independently. A mismatched
storage type or an unknown contract leaves a result REFERENCE_UNVERIFIED.
`--selftest` checks the C++ evaluator against fixtures and Python references,
target selection and oracle applicability without running RomRaider.
`--verify-oracle` checks the Java mirror against the original converters.
Run the full comparison separately with the desired XML files.

## Usage

```bash
# FastECU side only (CI-safe, needs g++ only):
python3 tests/ecu_logger/formula_compare/run_compare.py --selftest

# Mirror verification against the real RomRaider classes (needs javac):
python3 tests/ecu_logger/formula_compare/run_compare.py --verify-oracle \
    --romraider /path/to/romraider

# Full comparison (needs the definition files and the RomRaider tree):
python3 tests/ecu_logger/formula_compare/run_compare.py \
    --v370 /path/to/logger_METRIC_EN_v370.xml \
    --jengacat /path/to/jengacat-dir \
    --romraider /path/to/romraider \
    --out REPORT.md --json results.json
```

Pass a single XML file or a directory of `*.xml` files to `--jengacat`.
