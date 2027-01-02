#!/usr/bin/env python3
"""Offline regression tests for the native OBDX Pro VX DVI transport."""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def read_text(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8", errors="replace")


def test_wiring_and_safety_invariants() -> None:
    pro = read_text("FastECU.pro")
    assert "serial_port/obdx_dvi_j2534_win.cpp" in pro, "FastECU.pro missing obdx_dvi_j2534_win.cpp"
    assert "serial_port/obdx_dvi_j2534_win.h" in pro, "FastECU.pro missing obdx_dvi_j2534_win.h"
    assert "serial_port/obdx_dvi_core.h" in pro, "FastECU.pro missing obdx_dvi_core.h"

    j2534_h = read_text("serial_port/J2534_win.h")
    j2534_cpp = read_text("serial_port/J2534_win.cpp")
    assert '#include "obdx_dvi_j2534_win.h"' in j2534_h
    assert "std::unique_ptr<obdx_dvi::ObdxDviJ2534> obdx;" in j2534_h
    assert 'strncmp(dllName, "obdx-dvi://", 11) == 0' in j2534_cpp
    for method in (
        "PassThruOpen",
        "PassThruClose",
        "PassThruConnect",
        "PassThruDisconnect",
        "PassThruReadMsgs",
        "PassThruWriteMsgs",
        "PassThruStartPeriodicMsg",
        "PassThruStopPeriodicMsg",
        "PassThruStartMsgFilter",
        "PassThruStopMsgFilter",
        "PassThruSetProgrammingVoltage",
        "PassThruReadVersion",
        "PassThruGetLastError",
        "PassThruIoctl",
    ):
        assert f"obdx->{method}(" in j2534_cpp, f"J2534_win.cpp does not dispatch {method} to obdx"

    direct_cpp = read_text("serial_port/serial_port_actions_direct.cpp")
    assert '#include "obdx_dvi_core.h"' in direct_cpp
    assert "obdx_dvi::kUsbVendorId" in direct_cpp
    assert "obdx_dvi::kUsbProductId" in direct_cpp
    assert "OBDX Pro VX (%1) [Native DVI]" in direct_cpp
    assert 'QStringLiteral("obdx-dvi://") + port' in direct_cpp

    win_cpp = read_text("serial_port/obdx_dvi_j2534_win.cpp")
    assert "FILE_FLAG_OVERLAPPED" in win_cpp, "OBDX serial port must use overlapped Win32 I/O"
    assert "CancelIoEx(" in win_cpp, "OBDX reader shutdown must cancel pending overlapped I/O"
    assert "sendDvi(kCmdProto, {0x06u, 0x00u})" in win_cpp, "Close must switch cleanly back to ELM"
    assert "sendDvi(kCmdReset" not in win_cpp, "Must never send 0x25 reset (re-enumerates STM32 USB CDC)"
    assert "0x7FFu" in win_cpp, "11-bit CAN filter mask must be narrowed to 0x7FF"
    assert "ERR_NO_FLOW_CONTROL" in win_cpp, "ISO-TP FC timeout on write must not masquerade as async ERR_TIMEOUT"
    assert "sawInfoReply_" in win_cpp, "DVI-03: handshake must verify CmdInfo/0x7F reply"
    assert "sendDviChecked(" in win_cpp, "DVI-04: configuration commands must validate DVI acknowledgements"
    assert "inFlightPeriodicId_" in win_cpp, "DVI-08: PassThruStopPeriodicMsg must wait for in-flight send"
    assert "ERR_INVALID_IOCTL_ID" in win_cpp, "DVI-07: unsupported IOCTL must return ERR_INVALID_IOCTL_ID"
    assert "ERR_NOT_SUPPORTED" in win_cpp, "DVI-07: unimplemented voltage/config must return ERR_NOT_SUPPORTED"

    logger_cpp = read_text("ecu_logger_window.cpp")
    assert "lowLatencyDvi_&&serial_->supports_low_latency_polling()" in logger_cpp, (
        "DVI-06/DVI-09: logger fast DVI polling must be gated by backend capability and user option"
    )
    assert "[Native DVI]" not in logger_cpp, "DVI-09: logger must not match UI display string"
    assert "pollTimer_->start(fastDvi?0:(d->subuds?subudsInterval_:10));" in logger_cpp


CPP_TEST_SOURCE = r"""
#include "obdx_dvi_core.h"

#include <cassert>
#include <cstdint>
#include <deque>
#include <iostream>
#include <map>
#include <string>
#include <vector>

using namespace obdx_dvi;

static void testFramingAndChecksum() {
    // RayTuned exact vector: CmdProto (0x31), data {0x01, 0x02}
    // sum = 0x31 + 0x02 + 0x01 + 0x02 = 0x36; ~0x36 & 0xFF = 0xC9
    const auto f = encode(kCmdProto, {0x01u, 0x02u});
    assert((f == std::vector<std::uint8_t>{0x31u, 0x02u, 0x01u, 0x02u, 0xC9u}));

    // Clean ELM switchback: 31 02 06 00 -> sum=0x39, ~0x39 = 0xC6
    const auto exitElm = encode(kCmdProto, {0x06u, 0x00u});
    assert((exitElm == std::vector<std::uint8_t>{0x31u, 0x02u, 0x06u, 0x00u, 0xC6u}));

    // CAN speed codes
    assert(canSpeedCode(125000u) == std::optional<std::uint8_t>(0x02u));
    assert(canSpeedCode(250000u) == std::optional<std::uint8_t>(0x04u));
    assert(canSpeedCode(500000u) == std::optional<std::uint8_t>(0x06u));
    assert(canSpeedCode(1000000u) == std::optional<std::uint8_t>(0x07u));
    assert(!canSpeedCode(33333u).has_value());

    // sendCan + recvCan round-trip
    const std::uint8_t payload[] = {0x02u, 0x10u, 0x03u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u};
    const auto txBytes = sendCan(0x7E0u, payload, sizeof(payload));
    assert(txBytes.size() == 15u);
    assert(txBytes[0] == kCmdSend);
    assert(txBytes[1] == 12u);
    assert(txBytes[2] == 0x00u && txBytes[3] == 0x00u && txBytes[4] == 0x07u && txBytes[5] == 0xE0u);

    DviFrame rxDvi;
    rxDvi.command = kCmdRecv;
    rxDvi.data = {0x00u, 0x00u, 0x07u, 0xE8u, 0x02u, 0x50u, 0x03u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u};
    const auto can = recvCan(rxDvi);
    assert(can.has_value());
    assert(can->id == 0x7E8u);
    assert(!can->extended);
    assert(can->data.size() == 8u);
    assert(can->data[1] == 0x50u);

    // Extended 29-bit CAN ID
    DviFrame rxExt;
    rxExt.command = kCmdRecv;
    rxExt.data = {0x18u, 0xDAu, 0xF1u, 0x10u, 0x01u, 0x7Fu};
    const auto extCan = recvCan(rxExt);
    assert(extCan.has_value());
    assert(extCan->id == 0x18DAF110u);
    assert(extCan->extended);
    assert(extCan->data.size() == 2u);

    // Hardware acceptance filter frame layout (matches RayTuned ObdxDvi.FilterFrame)
    const auto flt = filterFrame(0u, 0x7E8u, 0x7FFu, false, true);
    assert(flt.size() == 20u); // cmd + len(17) + 17 data + cksum
    assert(flt[0] == kCmdConfig);
    assert(flt[1] == 17u);
    assert(flt[2] == 0x00u && flt[3] == 0x00u && flt[4] == 0x00u && flt[5] == 0x00u && flt[6] == 0x01u);
    assert(flt[7] == 0x00u && flt[8] == 0x00u && flt[9] == 0x07u && flt[10] == 0xE8u);
    assert(flt[11] == 0x00u && flt[12] == 0x00u && flt[13] == 0x07u && flt[14] == 0xFFu);

    const auto fltOff = filterFrame(3u, 0x18DAF110u, 0x1FFFFFFFu, true, false);
    assert(fltOff[3] == 0x03u && fltOff[4] == 0x01u && fltOff[6] == 0x00u);
}

static void testStreamingParserResync() {
    Parser parser;

    // 1. Stray ELM ASCII prefix + valid CAN frame + corrupted frame + valid Info frame
    std::vector<std::uint8_t> stream;
    const char *elmNoise = "OK\r\n>";
    stream.insert(stream.end(), elmNoise, elmNoise + 5);

    const auto validRx = encode(kCmdRecv, {0x00u, 0x00u, 0x07u, 0xE8u, 0x02u, 0x50u, 0x01u});
    stream.insert(stream.end(), validRx.begin(), validRx.end());

    // Corrupted checksum frame should be skipped byte-by-byte without losing the next frame
    auto badFrame = encode(kCmdRecv, {0x00u, 0x00u, 0x07u, 0xE8u, 0xAAu});
    badFrame.back() ^= 0xFFu;
    stream.insert(stream.end(), badFrame.begin(), badFrame.end());

    // Longer CmdInfo reply (20 bytes > kMaxCanFrameData) must still parse cleanly
    std::vector<std::uint8_t> fwText = {'O','B','D','X',' ','P','r','o',' ','V','X',' ','v','2','.','0','0','.','0','1'};
    const auto infoFrame = encode(kCmdInfo, fwText);
    stream.insert(stream.end(), infoFrame.begin(), infoFrame.end());

    // Feed 1 byte at a time to exercise incremental buffering
    std::vector<DviFrame> got;
    for (std::uint8_t b : stream) {
        auto chunk = parser.feed(&b, 1u);
        got.insert(got.end(), chunk.begin(), chunk.end());
    }

    assert(got.size() == 2u);
    assert(got[0].command == kCmdRecv);
    const auto c0 = recvCan(got[0]);
    assert(c0.has_value() && c0->id == 0x7E8u && c0->data.size() == 3u && c0->data[1] == 0x50u);
    assert(got[1].command == kCmdInfo);
    assert(got[1].data == fwText);
    assert(parser.bufferedBytes() == 0u);
}

static void testIsoTpSegmentationAndTiming() {
    assert(separationMs(0x00u) == 0u);
    assert(separationMs(0x01u) == 1u);
    assert(separationMs(0x7Fu) == 127u);
    assert(separationMs(0x80u) == 0u);
    assert(separationMs(0xF1u) == 1u);
    assert(separationMs(0xF9u) == 1u);
    assert(separationMs(0xFAu) == 0u);

    // Invalid lengths
    std::uint8_t dummy[1] = {0x3Eu};
    assert(segmentIsoTp(0x7E0u, dummy, 0u).empty());
    std::vector<std::uint8_t> tooBig(4096u, 0x55u);
    assert(segmentIsoTp(0x7E0u, tooBig.data(), tooBig.size()).empty());

    // 7-byte single frame padded to 8
    const std::uint8_t sf7[7] = {1, 2, 3, 4, 5, 6, 7};
    const auto sfFrames = segmentIsoTp(0x7E0u, sf7, 7u, true);
    assert(sfFrames.size() == 1u);
    assert(sfFrames[0].data.size() == 8u);
    assert(sfFrames[0].data[0] == 0x07u && sfFrames[0].data[7] == 7u);

    // 260-byte multi-frame (6 bytes in FF + 37 CFs, exercises 0x2F -> 0x20 wraparound)
    std::vector<std::uint8_t> big(260u);
    for (std::size_t i = 0; i < big.size(); ++i) big[i] = static_cast<std::uint8_t>(i & 0xFFu);
    const auto mf = segmentIsoTp(0x7E0u, big.data(), big.size(), true);
    assert(mf.size() == 38u);
    assert(mf[0].data[0] == 0x11u && mf[0].data[1] == 0x04u); // 0x104 = 260
    assert(mf[15].data[0] == 0x2Fu);
    assert(mf[16].data[0] == 0x20u);
    assert(mf[17].data[0] == 0x21u);
    assert(mf.back().data.size() == 8u);
}

static void testIsoTpSendReceiveProtocols() {
    // 1. Multi-frame TX with BS=2, STmin=0xF1, preceded by WAIT (0x31)
    {
        std::vector<CanFrame> txLog;
        std::deque<CanFrame> rxBus;
        unsigned sleepTotal = 0;

        // First FC: WAIT, then CTS (BS=2, STmin=0xF1 -> 1ms), then CTS (BS=0, STmin=2ms)
        rxBus.push_back({0x7E8u, {0x31u, 0x00u, 0x00u, 0, 0, 0, 0, 0}, false});
        rxBus.push_back({0x7E8u, {0x30u, 0x02u, 0xF1u, 0, 0, 0, 0, 0}, false});
        rxBus.push_back({0x7E8u, {0x30u, 0x00u, 0x02u, 0, 0, 0, 0, 0}, false});

        IsoTpLink link;
        link.sendFrame = [&](const CanFrame &f) {
            txLog.push_back(f);
            return true;
        };
        link.recvFrame = [&](unsigned long, const std::function<bool(const CanFrame &)> &acc, bool &err) -> std::optional<CanFrame> {
            err = false;
            for (auto it = rxBus.begin(); it != rxBus.end(); ++it) {
                if (acc(*it)) {
                    CanFrame out = *it;
                    rxBus.erase(it);
                    return out;
                }
            }
            return std::nullopt;
        };
        link.sleepMs = [&](unsigned ms) { sleepTotal += ms; };

        // 30 bytes = FF (6) + 4 CFs (7+7+7+3) => 2 CFs @ 1ms + 2 CFs @ 2ms = 6ms
        std::vector<std::uint8_t> payload(30u, 0xA5u);
        std::string errText;
        const auto st = sendIsoTp(link, 0x7E0u, 0x7E8u, payload.data(), payload.size(), 1000u, true, false, errText);
        assert(st == IsoTpStatus::Ok);
        assert(txLog.size() == 5u);
        assert(sleepTotal == 6u);
        assert(rxBus.empty());
    }

    // 2. Multi-frame TX Overflow (0x32)
    {
        std::deque<CanFrame> rxBus = {{0x7E8u, {0x32u, 0x00u, 0x00u}, false}};
        IsoTpLink link;
        link.sendFrame = [](const CanFrame &) { return true; };
        link.recvFrame = [&](unsigned long, const std::function<bool(const CanFrame &)> &acc, bool &err) -> std::optional<CanFrame> {
            err = false;
            if (!rxBus.empty() && acc(rxBus.front())) {
                auto f = rxBus.front();
                rxBus.pop_front();
                return f;
            }
            return std::nullopt;
        };
        std::vector<std::uint8_t> payload(20u, 0x11u);
        std::string errText;
        const auto st = sendIsoTp(link, 0x7E0u, 0x7E8u, payload.data(), payload.size(), 500u, true, false, errText);
        assert(st == IsoTpStatus::Overflow);
    }

    // 3. Multi-frame RX (256-byte ROM page read) + unrelated traffic + multi-ECU flow lookup
    {
        std::vector<std::uint8_t> expected(256u);
        for (std::size_t i = 0; i < expected.size(); ++i) expected[i] = static_cast<std::uint8_t>((i * 7u + 3u) & 0xFFu);

        auto ecuFrames = segmentIsoTp(0x7AAu, expected.data(), expected.size(), true);
        std::deque<CanFrame> rxBus;
        // Inject unrelated traffic before FF
        rxBus.push_back({0x123u, {0x02u, 0xFFu, 0xFFu, 0, 0, 0, 0, 0}, false});
        for (const auto &f : ecuFrames) rxBus.push_back(f);

        std::vector<CanFrame> txLog;
        IsoTpLink link;
        link.sendFrame = [&](const CanFrame &f) {
            txLog.push_back(f);
            return true;
        };
        link.recvFrame = [&](unsigned long, const std::function<bool(const CanFrame &)> &acc, bool &err) -> std::optional<CanFrame> {
            err = false;
            for (auto it = rxBus.begin(); it != rxBus.end(); ++it) {
                if (acc(*it)) {
                    CanFrame out = *it;
                    rxBus.erase(it);
                    return out;
                }
            }
            return std::nullopt;
        };

        std::map<std::uint32_t, std::uint32_t> rxToTx = {{0x7E8u, 0x7E0u}, {0x7AAu, 0x7A2u}};
        auto lookup = [&](std::uint32_t rx) -> std::optional<std::uint32_t> {
            auto it = rxToTx.find(rx);
            return it == rxToTx.end() ? std::nullopt : std::optional<std::uint32_t>(it->second);
        };

        std::uint32_t rxId = 0;
        std::vector<std::uint8_t> got;
        std::string errText;
        const auto st = recvIsoTp(link, lookup, 500u, 1500u, true, rxId, got, errText);
        assert(st == IsoTpStatus::Ok);
        assert(rxId == 0x7AAu);
        assert(got == expected);
        // Must have sent exactly one padded FC CTS frame on 0x7A2
        assert(txLog.size() == 1u);
        assert(txLog[0].id == 0x7A2u);
        assert((txLog[0].data == std::vector<std::uint8_t>{0x30u, 0x00u, 0x00u, 0, 0, 0, 0, 0}));
    }

    // 4. Out-of-order CF rejected as ProtocolError
    {
        std::deque<CanFrame> rxBus = {
            {0x7E8u, {0x10u, 0x10u, 1, 2, 3, 4, 5, 6}, false},
            {0x7E8u, {0x22u, 7, 8, 9, 10, 11, 12, 13}, false}, // expected 0x21!
        };
        IsoTpLink link;
        link.sendFrame = [](const CanFrame &) { return true; };
        link.recvFrame = [&](unsigned long, const std::function<bool(const CanFrame &)> &acc, bool &err) -> std::optional<CanFrame> {
            err = false;
            for (auto it = rxBus.begin(); it != rxBus.end(); ++it) {
                if (acc(*it)) {
                    CanFrame out = *it;
                    rxBus.erase(it);
                    return out;
                }
            }
            return std::nullopt;
        };
        std::uint32_t rxId = 0;
        std::vector<std::uint8_t> got;
        std::string errText;
        const auto st = recvIsoTp(link, [](std::uint32_t rx) -> std::optional<std::uint32_t> {
            return rx == 0x7E8u ? std::optional<std::uint32_t>(0x7E0u) : std::nullopt;
        }, 500u, 500u, true, rxId, got, errText);
        assert(st == IsoTpStatus::ProtocolError);
    }

    // 5. Transport error propagates cleanly
    {
        IsoTpLink link;
        link.sendFrame = [](const CanFrame &) { return true; };
        link.recvFrame = [](unsigned long, const std::function<bool(const CanFrame &)> &, bool &err) -> std::optional<CanFrame> {
            err = true;
            return std::nullopt;
        };
        std::uint32_t rxId = 0;
        std::vector<std::uint8_t> got;
        std::string errText;
        const auto st = recvIsoTp(link, [](std::uint32_t) -> std::optional<std::uint32_t> {
            return 0x7E0u;
        }, 500u, 500u, true, rxId, got, errText);
        assert(st == IsoTpStatus::TransportError);
    }

    // 6. DVI-01: Stale CF before FF on same CAN ID must not corrupt new message,
    //    while frames on other CAN IDs (0x7AA) remain preserved.
    {
        std::deque<CanFrame> rxBus = {
            {0x7E8u, {0x21u, 0xAAu, 0xBBu}, false, 1u},
            {0x7AAu, {0x02u, 0x50u, 0x03u, 0, 0, 0, 0, 0}, false, 2u},
            {0x7E8u, {0x10u, 0x08u, 1, 2, 3, 4, 5, 6}, false, 3u},
            {0x7E8u, {0x21u, 7, 8}, false, 4u},
        };
        IsoTpLink link;
        link.sendFrame = [](const CanFrame &) { return true; };
        link.recvFrame = [&](unsigned long, const std::function<bool(const CanFrame &)> &acc, bool &err) -> std::optional<CanFrame> {
            err = false;
            for (auto it = rxBus.begin(); it != rxBus.end(); ++it) {
                if (acc(*it)) {
                    CanFrame out = *it;
                    rxBus.erase(it);
                    return out;
                }
            }
            return std::nullopt;
        };
        auto lookup = [](std::uint32_t rx) -> std::optional<std::uint32_t> {
            if (rx == 0x7E8u) return 0x7E0u;
            if (rx == 0x7AAu) return 0x7A2u;
            return std::nullopt;
        };
        std::uint32_t rxId = 0;
        std::vector<std::uint8_t> got;
        std::string errText;
        // First message popped is 0x7AA SF (index 1, seq 2)
        assert(recvIsoTp(link, lookup, 500u, 500u, true, rxId, got, errText) == IsoTpStatus::Ok);
        assert(rxId == 0x7AAu && (got == std::vector<std::uint8_t>{0x50u, 0x03u}));
        // Next message is 0x7E8 FF (seq 3) + CF (seq 4); stale CF (seq 1) must be ignored!
        assert(recvIsoTp(link, lookup, 500u, 500u, true, rxId, got, errText) == IsoTpStatus::Ok);
        assert(rxId == 0x7E8u && (got == std::vector<std::uint8_t>{1, 2, 3, 4, 5, 6, 7, 8}));
    }

    // 7. DVI-02 Case A: Empty CF (0x21 only) must fail as ProtocolError
    {
        std::deque<CanFrame> rxBus = {
            {0x7E8u, {0x10u, 0x08u, 1, 2, 3, 4, 5, 6}, false, 1u},
            {0x7E8u, {0x21u}, false, 2u},
            {0x7E8u, {0x22u, 7, 8}, false, 3u},
        };
        IsoTpLink link;
        link.sendFrame = [](const CanFrame &) { return true; };
        link.recvFrame = [&](unsigned long, const std::function<bool(const CanFrame &)> &acc, bool &err) -> std::optional<CanFrame> {
            err = false;
            for (auto it = rxBus.begin(); it != rxBus.end(); ++it) {
                if (acc(*it)) { CanFrame out = *it; rxBus.erase(it); return out; }
            }
            return std::nullopt;
        };
        std::uint32_t rxId = 0;
        std::vector<std::uint8_t> got;
        std::string errText;
        const auto st = recvIsoTp(link, [](std::uint32_t rx) -> std::optional<std::uint32_t> {
            return rx == 0x7E8u ? std::optional<std::uint32_t>(0x7E0u) : std::nullopt;
        }, 500u, 500u, true, rxId, got, errText);
        assert(st == IsoTpStatus::ProtocolError);
    }

    // 8. DVI-02 Case B: Truncated CF (21 07 when 2 bytes remain) must fail as ProtocolError
    {
        std::deque<CanFrame> rxBus = {
            {0x7E8u, {0x10u, 0x08u, 1, 2, 3, 4, 5, 6}, false, 1u},
            {0x7E8u, {0x21u, 7}, false, 2u},
            {0x7E8u, {0x22u, 8}, false, 3u},
        };
        IsoTpLink link;
        link.sendFrame = [](const CanFrame &) { return true; };
        link.recvFrame = [&](unsigned long, const std::function<bool(const CanFrame &)> &acc, bool &err) -> std::optional<CanFrame> {
            err = false;
            for (auto it = rxBus.begin(); it != rxBus.end(); ++it) {
                if (acc(*it)) { CanFrame out = *it; rxBus.erase(it); return out; }
            }
            return std::nullopt;
        };
        std::uint32_t rxId = 0;
        std::vector<std::uint8_t> got;
        std::string errText;
        const auto st = recvIsoTp(link, [](std::uint32_t rx) -> std::optional<std::uint32_t> {
            return rx == 0x7E8u ? std::optional<std::uint32_t>(0x7E0u) : std::nullopt;
        }, 500u, 500u, true, rxId, got, errText);
        assert(st == IsoTpStatus::ProtocolError);
    }

    // 9. DVI-02 Case C: Truncated FF (< 8 bytes) must fail as ProtocolError
    {
        std::deque<CanFrame> rxBus = {
            {0x7E8u, {0x10u, 0x08u, 1, 2, 3, 4, 5}, false, 1u},
        };
        IsoTpLink link;
        link.sendFrame = [](const CanFrame &) { return true; };
        link.recvFrame = [&](unsigned long, const std::function<bool(const CanFrame &)> &acc, bool &err) -> std::optional<CanFrame> {
            err = false;
            for (auto it = rxBus.begin(); it != rxBus.end(); ++it) {
                if (acc(*it)) { CanFrame out = *it; rxBus.erase(it); return out; }
            }
            return std::nullopt;
        };
        std::uint32_t rxId = 0;
        std::vector<std::uint8_t> got;
        std::string errText;
        const auto st = recvIsoTp(link, [](std::uint32_t rx) -> std::optional<std::uint32_t> {
            return rx == 0x7E8u ? std::optional<std::uint32_t>(0x7E0u) : std::nullopt;
        }, 500u, 500u, true, rxId, got, errText);
        assert(st == IsoTpStatus::ProtocolError);
    }
}

int main() {
    testFramingAndChecksum();
    testStreamingParserResync();
    testIsoTpSegmentationAndTiming();
    testIsoTpSendReceiveProtocols();
    std::cout << "OBDX DVI C++17 unit tests passed.\n";
    return 0;
}
"""


def test_cpp_core() -> None:
    compiler = shutil.which("g++") or shutil.which("clang++")
    if not compiler:
        print("NOTE: C++ compiler not found locally; skipping native C++17 obdx_dvi_core test (runs on Linux CI).")
        return

    with tempfile.TemporaryDirectory(prefix="fastecu_obdx_dvi_") as tmp:
        src = Path(tmp) / "test_obdx_dvi.cpp"
        exe = Path(tmp) / ("test_obdx_dvi.exe" if os.name == "nt" else "test_obdx_dvi")
        src.write_text(CPP_TEST_SOURCE, encoding="utf-8")
        cmd = [
            compiler,
            "-std=c++17",
            "-O1",
            "-Wall",
            "-Wextra",
            "-Werror",
            f"-I{ROOT / 'serial_port'}",
            str(src),
            "-o",
            str(exe),
        ]
        if os.name != "nt":
            cmd.insert(3, "-fsanitize=undefined")
        subprocess.run(cmd, check=True)
        subprocess.run([str(exe)], check=True)


def main() -> int:
    test_wiring_and_safety_invariants()
    test_cpp_core()
    print("PASS: test_obdx_dvi")
    return 0


if __name__ == "__main__":
    sys.exit(main())
