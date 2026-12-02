# Data Terminal: checked local transport and logger handover

## Scope

The terminal uses the existing `SerialPortActions` facade and its existing
`SerialPortActionsDirect` backend. No additional J2534 instance or direct DLL
loading is introduced in the dialog. The existing native J2534 wrapper remains
the driver boundary; the optional bridge from PR #170 can be integrated there
without changing the terminal API.

New facade operations (local connections, called on the owning Qt thread):

* `open_serial_port_checked(QString &error)` acquires the selected device once,
  checks `PassThruOpen`, `PassThruConnect`, timing and filter setup, and returns
  an error instead of proceeding after failed acquisition. A registered J2534
  driver is never silently replaced by a plain serial port on failure.
* `release_serial_port_checked()` reports whether the existing connection was
  released; it cleans up only acquired device/channel IDs on the checked path.
  A failed checked release latches a reconnect refusal until FastECU restarts.
* `write_serial_frame_checked(const QByteArray &frame)` sends an already framed
  request once without additional headers or an implicit retry.
* `read_serial_frame_checked(uint16_t timeout, QByteArray &frame)` reads one
  bounded frame on Windows J2534, distinguishes an empty/timeout poll from
  transport failure, and skips transmit/indication frames. No implicit battery
  poll is performed by these frame methods.

The facade guards reentrant checked calls on the GUI thread. These are not a
thread-safe global ownership lock. The legacy transport entry points and remote
object contract are retained; existing consumers have not been migrated to the
checked API in this PR. Native driver calls can still block if a vendor DLL
ignores its timeout. Linux OpenPort uses the existing serial wrapper, which
cannot expose the same precise status/count guarantees; generic serial write
success means the bytes were accepted by Qt, not acknowledged by the ECU.

## Adapter ownership and handover

Before opening the terminal, MainWindow stops the logger and battery timers,
closes the datalog file, clears the realtime state and sends the existing
logger-stop request if logging was active on an initialized connection. Any
in-progress logger callback finishes before the deferred handover. The prior
connection must be released successfully before the terminal is displayed.
Programming, ECU initialization, other active interface calls and the legacy
CAN listener/simulator/display prevent handover. The terminal is modal and
owns the local UI's transport until it closes. Closing the terminal restores
transport configuration but does not restart the logger or reopen the old
connection automatically.

Availability is checked by acquiring the actual device/channel (no separate
open/close availability probe). `ERR_DEVICE_IN_USE`, `ERR_CHANNEL_IN_USE`,
other failures and OS serial-open refusal prevent exchanges. The driver/OS
reports availability; this does not prove that every unrelated process will
honor an exclusive-access convention. The terminal never kills another
application, forcibly acquires its handle or resets a foreign connection in the
checked local path. Remote ownership relies on the operator reservation below.

**Follow-up architecture:** FastECU already has a common transport facade, but
there is no common session owner shared by logger, terminal, flashing, DTC/BIU,
CAN listener and remote clients. The UI guards and checked calls introduced here
are a bounded improvement, not a complete solution. A future unified session
manager in `SerialPortActions` should acquire a named/typed owner, serialize I/O
and handover, reject conflicting consumers, cancel and await outstanding calls
before releasing the owner, and expose equivalent checked ownership on the
remote server. Avoid parallel J2534 stacks in individual dialogs.

## Remote compatibility

The existing QtRO interface (`serial_port_actions.rep`) remains unchanged.
The improved Terminal also works with the legacy remote transport after the
operator explicitly confirms that the adapter and its current connection are
reserved for this FastECU instance. This is not a server-enforced lease.
A remote handover during active logger I/O is refused without stopping timers;
retry manually when idle. The logger is stopped before handing over the
reserved connection, and is not restarted automatically. Upstream has no
active serial interface polling timer; Terminal does not create or start one.
The previous port selection is restored only when the remote channel is
confirmed closed and the transport remains valid.

Scoped RPCs require a valid source and a completed, error-free reply, with a
10-second per-call timeout. An open is checked against the reported port state.
The legacy send reply does not prove driver-level delivery; only a correlated
ECU response can confirm diagnostic success. Read-only Listen uses the same
remote API. Network latency may extend the overall wait beyond the nominal ECU
response budget; cancellation is cooperative between RPCs.
On ambiguous RPC failure, source loss (including reconnection), or inconsistent
open/release results, no new Terminal RPC, automatic reset, or retry is sent.
Check the remote adapter at the endpoint before restarting FastECU. Other
legacy remote workflows keep their existing API and behavior. Server-side
ownership remains a separate task requiring access to FastECU-client sources.

## Terminal behavior

Explicit Connect/Disconnect, user-supplied HEX, raw CAN or addressed ISO15765,
SSM and raw addressed KWP modes, receive-only Listen, full-frame log and
optional word wrap. Response correlation uses the selected address and echoed
service where applicable; nonstandard replies may use the raw-reply option.
The monotonic initial wait is 10 seconds; a matching Response Pending renews
its own 10-second budget. No automatic retry or extra diagnostic request is
sent. Command files are validated before sending and stop on failure or cancel.
The legacy Read ROM shortcut is not part of this general-purpose terminal.

## Reproducible offline tests

Run from the repository root with Python 3 and GCC (UBSan available):

```sh
python3 tests/test_terminal.py
python3 tests/test_terminal_listen.py
python3 tests/test_terminal_acquisition.py
python3 tests/test_terminal_handover.py
python3 tests/test_checked_serial_facade.py
python3 tests/test_remote_terminal_compat.py
```

These compile selected production functions and protocol helpers with C++
Qt/transport/driver doubles. They check exact frames and response handling,
monotonic timing, acquisition failure and partial cleanup, logger handover,
receive-only polling, full-frame logging and facade reentrancy. They are not
native Qt/Windows or adapter tests. No vendor DLL, real ROM, real vehicle trace
or adapter is included. The static UI wiring checks are additional to the 101
executed scenarios (30 exchange, 10 Listen, 21 acquisition/release, 17 logger
handover, 9 facade, 14 remote compatibility).

## Required native acceptance (not run)

* Qt5/Qt6 Linux and Windows x86/x64 builds, including #170 if accepted.
* With a dummy or real read-only bench connection, enable Logging and open
  Terminal during an idle period and a receive callback. Verify logger timers
  and file are closed, one stop request is issued, and the old adapter is
  released before terminal Connect. Close Terminal and verify no automatic
  logger restart. Verify the selected interface and mode settings are restored.
* Keep OpenPort occupied by another application; verify Connect refuses when
  the driver reports busy, no fallback/diagnostic send or foreign close occurs,
  and retry after normal external release works. Check device absent, failed
  channel creation, partial cleanup and failed release behavior.
* Verify legacy remote named-pipe and WebSocket connections with an unchanged
  FastECU-client; consent refusal, logger handover, Connect/Listen, transport
  loss and reconnect during an RPC. Use only a reserved read-only bench.
* Check native and bridged Windows drivers, Linux OpenPort and generic serial
  on a read-only bench, timeout/cancel/Listen, UI control transitions, and
  logger/diagnostic/remote regressions. Confirm local GUI handover guards do not
  interfere with legacy programming paths. Do not exercise erase or write
  merely to test connection ownership.

## Integration with the preceding contributions

This contribution is based directly on upstream master, not on the other open
PRs. The local three-way merge with #171 and #173 is clean. #170 and #172 have
textual overlap in shared lifecycle/transport guards; rebase after they land.
Keep both sets of guards, the bridge's active-read protection in reset/close,
and ROM Workspace's unsaved-document confirmation in closeEvent. Do not select
one entire file over the other. The local combined tree of #170–#173 and this
change required nine conflict resolutions across four files. The resolved local
copy passed the five terminal tests and all preceding synthetic/offline suites
(bridge, responsive receive, MXE layout, definitions, ROM history/workspace,
and checksum profiles). This was not a native application build. The combined
tree is not included in this branch.
