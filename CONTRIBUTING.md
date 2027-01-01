# Contributing to FastECU

Thank you for helping improve FastECU. Bug reports, documentation, test cases and code changes are all welcome. You can contribute without access to a vehicle.

These guidelines apply to both human and AI-assisted contributions. If you use a coding agent, give it the [repository instructions](AGENTS.md) and review the resulting diff and test evidence before submitting.

## Before you start

- Check existing issues and pull requests for related work. For a substantial feature, a new dependency or a change to ECU communication, discuss the approach with the maintainer early.
- For a bug report, include the FastECU version or commit, operating system and version, steps to reproduce, expected behaviour and actual result. For connection issues, include the adapter, driver, protocol and relevant ECU details.
- Remove credentials, personal paths and unrelated vehicle data from public attachments. A VIN can help identify a vehicle in a local diagnostic log. Mask it before posting publicly unless sharing it is necessary and authorised.

## Prepare a focused change

First inspect the affected code, its history and nearby tests. Reproduce the problem where possible, identify the root cause and define a result that can be verified. Keep assumptions separate from observations.

1. Fork the repository and create a topic branch from the latest upstream `master`, unless the maintainer suggests another base.
2. Follow the style of the surrounding code. Keep unrelated refactoring, formatting changes and line-ending conversions out of the patch.
3. Keep each commit focused. Use clear English commit messages and explain non-obvious decisions in the code.
4. Add or update a regression test when fixing a bug. Update documentation when behaviour, configuration or build requirements change.
5. Review the diff and run `git diff --check` before submitting. Exclude build products, SDKs, personal settings, vehicle logs and ROM dumps.

Preserve other contributors’ work, file encodings and line endings. Avoid rewriting shared history. If the branch changes while you work, review the new commits before publishing.

Check the [project licence](LICENSE) and any file-specific notices before incorporating third-party material. Preserve attribution and include the source and licence of new dependencies or assets. Only contribute material you have the right to share.

## Protect the ECU and the adapter

FastECU can change the state of a real vehicle. Apply these checks to changes that touch communication or diagnostics.

- Keep adapter ownership exclusive. Manual connections and automatic retries must use the same ownership checks. Never reset or release an interface held by another operation.
- Cancel pending retries when the user disconnects, closes the window or changes the adapter or protocol. Bound retry attempts and recheck ECU identity before resuming.
- Check the response source, service, identifiers, payload length and checksum where applicable. Handle negative responses, pending replies, timeouts and malformed data explicitly.
- Keep read-only diagnostics separate from actions that change ECU state. Explain the consequences and require explicit confirmation before clearing DTCs, resetting learned values or programming an ECU. Never automatically repeat a destructive command after a timeout.
- Preserve existing programming safeguards. Describe any change to a pre-write check, checksum, recovery path or supported ECU in the pull request. Never assume that similar ECUs share the same memory layout.
- Treat connection loss and bad data as separate failures. Reset the retry budget only after polling is stable. After a successful reconnect, restore the actual recording state, including a manual start or stop.
- Use documented protocol behaviour or verified traces. Do not guess addresses or bypass response validation to increase polling speed.

## Keep the application compatible

- Reuse the existing transport, configuration and file-handling code. Keep protocol and conversion logic separate from Qt widgets where practical. Keep module-specific logic out of `mainwindow.cpp` when it belongs in an existing component.
- Preserve compatibility with supported Qt 5 and Qt 6 builds. Add new source files to the relevant project files and document any new build requirements.
- **Account for portable mode and differences in FastECU user directories across operating systems and OS versions.** Use the existing [path helpers](user_paths.h). Respect custom locations and avoid hard-coded paths. Test paths containing spaces and non-ASCII characters, missing directories and permission failures.
- Give new settings safe defaults. Existing configurations should load without losing user preferences or requiring manual edits.
- Keep the UI responsive. Use translatable English strings, support display scaling and keep restored windows within the available screen area. Preserve user selections and units. Explain what failed and how to recover without repeated modal dialogs.

## Check definitions and recorded data

For changes to XML definitions, conversions or logging, include a small reproducible example where possible.

- Identify the definition file and revision. Check the target module, ECU mapping, width, signedness, byte order, bit selection, units and dependencies.
- For RomRaider-compatible definitions, check the relevant XML and DTD alongside the [RomRaider implementation](https://github.com/RomRaider/RomRaider). Include [Jengacat definitions](https://github.com/Jengacat/subaru-dit-defs) when relevant. Report unsupported definitions and ambiguous mappings. Never execute arbitrary code from XML.
- For a conversion change, provide sample raw bytes, the expected physical value and the reason for that expectation. When comparing against another application, use the same input bytes and explain any differences.
- Distinguish invalid measurements from a valid zero. If the reply is structurally sound, an undefined value in one channel should not interrupt the remaining channels.
- Keep acquisition independent of graph refresh and display pauses. Check timestamps, column order, units, rounding and missing values in the saved file.
- Preserve completed samples on interruption. Never offer an active recording for deletion or recovery. Report save failures and keep the original file until recovery has been verified.
- Bound memory use during long recordings. Check file creation, writes, flushing and finalisation. Verify the last complete row after an interrupted save. Keep debug logging optional and avoid expensive work when it is off.

## Test your change

Run the checks relevant to your patch from the repository root. The [CI workflow](.github/workflows/ci.yml) lists dependencies and commands, including the native Qt tests.

| Area | Example command |
| --- | --- |
| ECU logger | `python3 tests/ecu_logger/run_tests.py` |
| J2534 bridge | `python3 tests/test_j2534_bridge_offline.py` |
| Hitachi pre-write checks | `python3 tests/hitachi_prewrite/run_tests.py` |

For UI changes, exercise the affected window in a native build. For communication changes, test successful and failed replies, interruption, cancellation and reconnection with a simulated adapter first. Use a controlled bench setup for hardware checks when available. Do not perform a live flash solely to satisfy a pull request checklist.

Exercise the production implementation and substitute only the external dependencies needed for the test. Include failure and boundary cases. Do not weaken assertions or exclude known discrepancies to obtain a passing result.

Report source checks, automated tests, application builds, bench tests and vehicle tests separately. State what you could not verify and what remains to be tested. A passing simulated test does not establish hardware support.

## Open a pull request

Use the following outline, omitting sections that do not apply.

- **Problem** — What happens, who is affected and how can it be reproduced?
- **Change** — What did you change and why?
- **Compatibility and safety** — Which platforms, configurations, adapters or ECUs are affected? What happens on failure?
- **Verification** — Which commands did you run, on which OS and Qt versions, and what were the results? Include screenshots for visible changes or raw test vectors for conversions.
- **Remaining checks** — What still needs a maintainer, a bench setup or a vehicle?
