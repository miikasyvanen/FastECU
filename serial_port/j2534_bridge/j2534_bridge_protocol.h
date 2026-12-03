// SPDX-License-Identifier: GPL-3.0-only
// Adapted for FastECU from RcusStackwalker/FastECU (see README.md).
#pragma once

#include "../J2534_tactrix_win.h"

#include <array>
#include <cstdint>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace j2534_bridge
{

enum class Function : std::uint32_t
{
    // Never sent. The value of a zero-initialised FrameHeader before
    // readFrameHeader() fills it in, and what a corrupt frame decodes to.
    kInvalid = 0,
    kPassThruOpen = 1,
    kPassThruClose = 2,
    kPassThruConnect = 3,
    kPassThruDisconnect = 4,
    kPassThruReadMsgs = 5,
    kPassThruWriteMsgs = 6,
    kPassThruStartPeriodicMsg = 7,
    kPassThruStopPeriodicMsg = 8,
    kPassThruStartMsgFilter = 9,
    kPassThruStopMsgFilter = 10,
    kPassThruSetProgrammingVoltage = 11,
    kPassThruReadVersion = 12,
    kPassThruGetLastError = 13,
    kPassThruIoctl = 14,
    kHello = 254,
    kShutdown = 255,
};

struct FrameHeader
{
    Function function;
    std::uint32_t payload_size;
};

// Reject a mismatched helper before issuing any adapter command.
constexpr std::uint32_t kProtocolVersion = 2;
constexpr std::uint32_t kMaxFramePayload = 16384;
struct HelloResponse
{
    std::uint32_t version;
    long result;
    std::uint32_t win_error;
};

struct PassThruOpenRequest
{
    std::uint8_t has_name;
    std::array<char, 256> name;
};
struct PassThruOpenResponse
{
    long result;
    unsigned long device_id;
};

struct PassThruCloseRequest
{
    unsigned long device_id;
};
struct PassThruCloseResponse
{
    long result;
};

struct PassThruConnectRequest
{
    unsigned long device_id;
    unsigned long protocol_id;
    unsigned long flags;
    unsigned long baudrate;
};
struct PassThruConnectResponse
{
    long result;
    unsigned long channel_id;
};

struct PassThruDisconnectRequest
{
    unsigned long channel_id;
};
struct PassThruDisconnectResponse
{
    long result;
};

// This codebase always passes NumMsgs == 1 (see serial_port_actions_direct.cpp) --
// the bridge is deliberately single-message, not a general array marshaler.
struct PassThruReadMsgsRequest
{
    unsigned long channel_id;
    unsigned long timeout;
};
struct PassThruReadMsgsResponse
{
    long result;
    unsigned long num_msgs; // 0 or 1
    PASSTHRU_MSG msg;
};

struct PassThruWriteMsgsRequest
{
    unsigned long channel_id;
    unsigned long timeout;
    PASSTHRU_MSG msg;
};
struct PassThruWriteMsgsResponse
{
    long result;
    unsigned long num_msgs; // 0 or 1
};

struct PassThruStartPeriodicMsgRequest
{
    unsigned long channel_id;
    unsigned long time_interval;
    PASSTHRU_MSG msg;
};
struct PassThruStartPeriodicMsgResponse
{
    long result;
    unsigned long msg_id;
};

struct PassThruStopPeriodicMsgRequest
{
    unsigned long channel_id;
    unsigned long msg_id;
};
struct PassThruStopPeriodicMsgResponse
{
    long result;
};

struct PassThruStartMsgFilterRequest
{
    unsigned long channel_id;
    unsigned long filter_type;
    std::uint32_t has_flow_control_msg; // false for PASS_FILTER/BLOCK_FILTER (pFlowControlMsg == NULL)
    PASSTHRU_MSG mask_msg;
    PASSTHRU_MSG pattern_msg;
    PASSTHRU_MSG flow_control_msg; // meaningful only when has_flow_control_msg is true
};
struct PassThruStartMsgFilterResponse
{
    long result;
    unsigned long msg_id;
};

struct PassThruStopMsgFilterRequest
{
    unsigned long channel_id;
    unsigned long msg_id;
};
struct PassThruStopMsgFilterResponse
{
    long result;
};

struct PassThruSetProgrammingVoltageRequest
{
    unsigned long device_id;
    unsigned long pin;
    unsigned long voltage;
};
struct PassThruSetProgrammingVoltageResponse
{
    long result;
};

struct PassThruReadVersionRequest
{
    unsigned long device_id;
};
struct PassThruReadVersionResponse
{
    long result;
    std::array<char, 256> api_version;
    std::array<char, 256> dll_version;
    std::array<char, 256> firmware_version;
};

struct PassThruGetLastErrorRequest
{
    std::uint8_t unused; // no real fields; kept non-empty for a well-defined sizeof
};
struct PassThruGetLastErrorResponse
{
    long result;
    std::array<char, 256> error_description;
};

// PassThruIoctl: only the closed set of IoctlIDs this codebase actually issues
// (see J2534_tactrix_win.h's IOCTL ID table and serial_port_actions_direct.cpp's
// call sites) gets a typed shape. Any other IoctlID is rejected by the host
// with ERR_INVALID_IOCTL_ID before it ever reaches the vendor DLL.
struct PassThruIoctlRequest
{
    unsigned long channel_id;
    unsigned long ioctl_id;
    unsigned long num_config_params;           // SET_CONFIG only
    std::array<SCONFIG, 16> config_params;     // SET_CONFIG only; this codebase never sets more than a handful
    unsigned long input_byte_count;            // FIVE_BAUD_INIT only
    unsigned long output_capacity;
    std::array<unsigned char, 64> input_bytes; // FIVE_BAUD_INIT only
    PASSTHRU_MSG fast_init_msg;                // FAST_INIT uses PASSTHRU_MSG, not SBYTE_ARRAY
};
struct PassThruIoctlResponse
{
    long result;
    unsigned long output_byte_count;            // FIVE_BAUD_INIT only
    std::array<unsigned char, 64> output_bytes; // FIVE_BAUD_INIT only
    PASSTHRU_MSG fast_init_msg;
    unsigned long vbatt;                        // READ_VBATT / READ_PROG_VOLTAGE only
};

// The helper and client must agree on the Windows LLP64/ILP32 layouts.
#ifdef _WIN32
static_assert(sizeof(long) == 4 && sizeof(unsigned long) == 4, "J2534 Windows ABI");
static_assert(sizeof(FrameHeader) == 8 && sizeof(PASSTHRU_MSG) == 4152, "Bridge wire ABI");
static_assert(sizeof(HelloResponse) == 12 && sizeof(PassThruOpenRequest) == 257, "Bridge wire ABI");
static_assert(sizeof(PassThruReadMsgsResponse) == 4160 && sizeof(PassThruWriteMsgsRequest) == 4160, "Bridge wire ABI");
static_assert(sizeof(PassThruStartMsgFilterRequest) == 12468, "Bridge wire ABI");
static_assert(sizeof(SCONFIG) == 8 && sizeof(PassThruIoctlRequest) == 4364 && sizeof(PassThruIoctlResponse) == 4228, "Bridge wire ABI");
static_assert(sizeof(PassThruReadVersionResponse) == 772 && sizeof(PassThruGetLastErrorResponse) == 260, "Bridge wire ABI");
#endif

bool WriteFrame(HANDLE pipe, Function function, const void *payload, std::uint32_t payload_size);

// Split out of readFrame so callers that don't yet know which *Request struct
// to decode (e.g. the bridge host's dispatch loop) can read the fixed-size
// header first and only then read the payload once the Function tag is known.
bool ReadFrameHeader(HANDLE pipe, FrameHeader& out_header);
bool ReadFramePayload(HANDLE pipe, void *payload, std::uint32_t payload_size);

// Convenience wrapper for callers that already know their expected payload
// type up front (e.g. the protocol test): reads the header, then the payload.
bool ReadFrame(HANDLE pipe, FrameHeader& out_header, void *payload, std::uint32_t payload_capacity);
// The parent reads asynchronously; the child keeps a synchronous, inheritable
// stdout handle. Only the local, single-instance connection is accepted.
bool CreateReplyPipe(HANDLE &reader, HANDLE &writer, SECURITY_ATTRIBUTES &childSecurity, DWORD bufferSize);
// A single deadline covers header and payload, rejecting wrong tags and short frames.
// pipe must be the overlapped reader returned by CreateReplyPipe.
using IdleCallback = void (*)();
bool ReadFrameExactTimed(HANDLE pipe, Function expected, void *payload, std::uint32_t size,
                         std::uint64_t timeout_ms, IdleCallback idle = nullptr);

} // namespace j2534_bridge
