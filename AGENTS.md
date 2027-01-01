# FastECU coding agent instructions

Read [CONTRIBUTING.md](CONTRIBUTING.md) before editing. Apply its engineering, ECU safety, compatibility and testing rules to every change in this repository. Check for additional instructions in the directories you touch.

## Before editing

1. Check the current branch, working tree, upstream revision and relevant history. Preserve uncommitted changes and work by other contributors.
2. Trace the affected code path and inspect existing tests. State the expected behaviour and how you will verify it. Reproduce reported defects where practical.
3. Stay within the requested scope. Fix the root cause with the smallest maintainable change. Avoid unrelated refactoring, dependency changes and formatting churn.

## While implementing

- Reuse FastECU's transport, configuration and path helpers. Keep UI, communication, decoding and file handling separate.
- Preserve supported Qt 5 and Qt 6 builds, portable mode, custom paths and differences in user directories across OS versions. Keep old settings readable.
- For logger work, leave ROM programming, kernels, checksums and driver internals untouched unless the task specifically requires changes there.
- Enforce exclusive adapter ownership on every connection attempt. Cancel outstanding retries when the user stops, closes or changes the connection. Verify the ECU identity and recording state before resuming.
- Use mocks or recorded fixtures for automated tests. Never initiate a live flash, reset, DTC clear or other state-changing vehicle operation without explicit operator authorisation for that operation.
- For conversion changes, trace raw bytes through the production parser and decoder to the displayed and saved values. Test bit fields, byte order, signedness, units and invalid inputs as applicable. Record any intentional differences from the reference.
- Keep secrets, private logs, ROM images and machine-specific settings out of commits. Preserve useful vehicle identifiers in local diagnostics when requested. Review public test fixtures for sensitive data.

## Before handing back the change

1. Add a regression test for each fixed defect. Run the relevant checks in [CONTRIBUTING.md](CONTRIBUTING.md) and inspect the complete diff, including staged and new files. Run `git diff --check` and `git diff --cached --check`.
2. Report each check as **PASS**, **FAIL**, **PARTIAL**, **NOT TESTED** or **BLOCKED**. Include commands, results, environment and remaining risks. Distinguish static checks, simulated tests, native builds, bench tests and vehicle tests. Never claim that a simulated result proves hardware compatibility.
3. Summarise the root cause, changes and affected files. Flag unresolved safety issues explicitly. Include reproduction steps for remaining defects.
4. Commit, push or open a pull request only within the authorised scope. Use the agreed topic branch. Do not push directly to `master` or `develop`, rewrite shared history or delete branches without explicit approval.
5. If publishing, verify the remote branch and commit SHA. Provide the commit link and appropriate update instructions. If the change is local, say so.
