# formula_compare — FastECU vs RomRaider conversion comparison

Independent comparison of every logger conversion (storage decoding +
expression) in the RomRaider logger definition files against the real
RomRaider 1.2.0 conversion engine, on identical RAW data.

Part of the P0 work item "Независимое сравнение формул FastECU и RomRaider
на одинаковых RAW-данных" / "Проверка всех преобразований v370 и Jengacat".

## What is compared

* **FastECU side** — `fastecu_eval.cpp`, compiled against the production
  `ecu_logger_core.h` (`storage()`, `decode()`, `Expression`). No conversion
  logic is re-implemented. The load-time acceptance rule mirrors
  `parseParameter()` in `ecu_logger_definitions.h` (an expression survives
  when it evaluates for x = 1, 0 or 100).
* **RomRaider side** — `RomRaiderEval.java`. Byte decoding mirrors
  `EcuParameterConvertorImpl.convert()` (RomRaider 1.2.0); every expression is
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

Protocols FastECU loads: SSM, OBD and the SUBUDS family (SH725XX, RH850,
MPC574XR, SUBUDS). DS2/NCS and other protocols are counted as out of scope.
Switches are compared through the expression FastECU synthesizes in
production, `(x>>bit)&1`. Calculated (`depends`) channels are expanded exactly
like `parseCalculated()`/`calculateRows()` do (dependency values come from the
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

## Categories

| Category | Meaning |
|---|---|
| MATCH | identical value on identical RAW data |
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
| DERIVED_REJECT | expanded calculated formula divides by zero for the sampled dependency values |
| DERIVED_CYCLE | circular/too deep calculated reference (not compared) |
| ORACLE_NOT_APPLICABLE | record outside the oracle's faithful range (see below); excluded from the numeric comparison |

## Oracle applicability (review tail-2)

A comparison only means something when both engines decode the identical RAW
bytes with identical semantics. `oracle_applicability()` classifies records the
RomRaider oracle cannot represent faithfully and reports them as
ORACLE_NOT_APPLICABLE instead of comparing them, so a vacuous "match" can never
prop up the verdict and a documented engine difference is not flagged as a
MISMATCH:

* storage types the oracle misreads - anything outside `uint8/uint16/uint32/
  int8/int16/int32/float` (`uint24` decodes capacity 3 as 0, `float32` takes
  the integer branch, an unknown or empty `storagetype` is decoded signed);
* 24-bit widths - with or without a `storagetype` attribute (a fallback width
  of 3 is decoded as 0 by the oracle just the same);
* non-SUBUDS rows carrying `endian="little"` - FastECU applies the endian
  attribute to SUBUDS only (`ecu_logger_definitions.h`), the oracle would
  decode a different byte order.

Records without a `storagetype` attribute stay comparable: FastECU uses the
unsigned fallback width and the oracle uses "uint8" with capacity-based
masking, the same unsigned decode for widths 1/2/4. Excluded records are
itemized in the report with their reason and are explicitly **not** counted
as verified coverage. The classification is pure Python; `--selftest` covers
it with dedicated cases.

The four independent reference contracts are unsigned: `reference_value()`
additionally requires a matching explicit `uint16`/`uint32` `storagetype`
(or a fallback width equal to the contract width when the attribute is
missing), so a signed or differently-typed storage stays
REFERENCE_UNVERIFIED instead of being checked against a meaningless
reference value.

## Independent reference values for parse-fail contracts (review P1-8)

The Jengacat OBD definitions use four C-style expressions that JEP cannot
parse (`(x>>8)/200`, `(x>>16)/32768`, `(x>>16)/32768*14.7`,
`(x&65535)/256-128`), so those comparisons have no oracle on the RomRaider
side. `run_compare.py` evaluates the identical RAW bytes with an independent
Python reference (unsigned big-endian decode plus the documented contract,
without reusing FastECU's expression parser) and classifies every
parse-fail comparison as REFERENCE_MATCH / REFERENCE_MISMATCH /
REFERENCE_UNVERIFIED. The `--selftest` run cross-checks the same reference
against FastECU on deterministic harness vectors (boundary set plus a seeded
sample), CI-safe without the RomRaider tree.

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

Exit code: 0 when no unexpected mismatch remains, 1 otherwise. Known and
documented divergence categories are reported but do not fail the run.

Requirements: Python 3 (stdlib only), g++ (C++11), JDK (javac/java) and a
RomRaider source tree with `lib/common/jep.jar`. The `--jengacat` argument
accepts a directory (all `*.xml` inside) or single files.