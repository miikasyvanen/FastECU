# Optional x86 J2534 bridge for 64-bit FastECU on Windows

The existing Windows build uses MXE. For a single native executable, use the
existing `deployment/build_windows.sh qt6 64` command. To additionally support
registered 32-bit J2534 drivers, install the MXE `i686-w64-mingw32.static`
C++17 compiler and run:

```sh
deployment/build_windows.sh qt6 64 --j2534-bridge
```

The same build option is available for Qt5. The output bundle is
`deployment/dist/FastECU-<version>-win64-<qt>-j2534/`. Keep `FastECU.exe`
and `j2534_bridge/j2534_bridge_host.exe` in that layout. The helper does not
link Qt, does not install a driver, and is not included in the default MXE
output. No MSYS2 deployment or launcher is required. The 64-bit application
uses native x64 DLLs directly and x86 DLLs via the x86 helper. On x86 Windows
builds, drivers remain native. Linux and remote J2534 transport are unchanged.

## Design and restrictions

- Discover registered J2534 DLLs in both Windows registry views on x64;
  use the absolute registered library path, not a same-name DLL in the CWD.
  DLL path support uses the same ANSI WinAPI encoding as the existing driver.
- Private anonymous pipes, a versioned handshake and one in-flight request
  at a time. Restrict inherited handles to stdin/stdout/stderr. A job object
  terminates the child when the parent goes away. A failed IPC transaction
  stops the helper rather than reconnecting automatically during an operation.
- The bridge implements the single-message J2534 calls and typed IOCTLs
  used by FastECU. Other vendor-specific extensions are not guaranteed.
  The bridge does not change diagnostic commands, checksums, security access,
  or ECU flash algorithms. Existing callers still use their legacy transport
  return contract; this PR does not certify safe programming after driver errors.
- The existing SH72543R/SH72544R dialog opts into 50 ms ISO15765 read slices
  with one monotonic timeout budget; ordinary unscoped reads retain their
  existing behavior. Main-window connection and logging polls are suspended
  while the dialog owns the transport. Inside a pending pipe response, only
  widget update/paint events are dispatched; between slices, user-input and
  socket-notifier events remain excluded. This is cooperative synchronous
  waiting, not a new asynchronous API. It does not enable cancellation inside
  legacy flash sequences, change NRC/UDS policy, or guarantee responsiveness
  for a hung native DLL call. The helper response watchdog is separate from
  the normal driver timeout. No automatic resend is introduced.

## Provenance

Bridge architecture and adapted code originate in the GPLv3-licensed
[RcusStackwalker/FastECU](https://github.com/RcusStackwalker/FastECU/tree/5c263eb10df45bf22a75a37697efa5182814d31e)
implementation (commit `5c263eb10df45bf22a75a37697efa5182814d31e`,
`src/platform/desktop/windows/j2534/`). Adapted for this project's qmake/MXE
layout on 2026-12-01; existing Tactrix attribution is retained. The source
in this directory is distributed under GPLv3. No vendor DLL or ROM image is
included.

## Offline checks (Linux, Python 3 and GCC)

```sh
python3 tests/test_j2534_bridge_offline.py
python3 tests/test_j2534_responsive_read.py
python3 tests/test_j2534_mxe_layout.py
```

33 assertions using the production PE reader, IPC framing, host dispatch and
client with WinAPI doubles; 18 actual receive-function replay cases using
clock/driver/UI doubles; 7 mocked MXE build and package cases. These do not
exercise actual Windows processes, the Windows x86/x64 ABI, or an ECU.

## Native acceptance still required before merge

1. Build the unchanged default MXE configurations (Qt5/Qt6, x86/x64) and the
   optional x64 bundle. Verify the x86 helper and x64 application PE headers.
2. Test registered x86 and x64 dummy J2534 DLLs, including absent DLL/helper,
   wrong version, timeout, malformed reply, process crash, reconnect only
   after an explicit close/reset, version, filters, IOCTLs and read/write
   counts. Check that helper termination releases the device.
3. Run a Qt GUI read-only bench test with an actual supported adapter; verify
   that a delayed/no response does not trigger a nested transport call and
   the dialog continues painting. Check native x86/x64 and remote/Linux paths.
4. Perform hardware programming validation independently before declaring
   write support safe. Do not infer this from synthetic IPC tests.

Windows/MXE and native Qt execution have not been performed in the Linux
review environment; this contribution is a draft pending those tests.
