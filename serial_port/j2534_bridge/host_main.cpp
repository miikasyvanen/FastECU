// SPDX-License-Identifier: GPL-3.0-only
// Adapted for FastECU from RcusStackwalker/FastECU (see README.md).
#include "j2534_bridge_protocol.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <vector>
#include <windows.h>

using namespace j2534_bridge;

namespace
{

using PfPassThruOpen = long(PT_CALL *)(const void *, unsigned long *);
using PfPassThruClose = long(PT_CALL *)(unsigned long);
using PfPassThruConnect = long(PT_CALL *)(unsigned long, unsigned long, unsigned long, unsigned long, unsigned long *);
using PfPassThruDisconnect = long(PT_CALL *)(unsigned long);
using PfPassThruReadMsgs = long(PT_CALL *)(unsigned long, PASSTHRU_MSG *, unsigned long *, unsigned long);
using PfPassThruWriteMsgs = long(PT_CALL *)(unsigned long, const PASSTHRU_MSG *, unsigned long *, unsigned long);
using PfPassThruStartPeriodicMsg = long(PT_CALL *)(unsigned long, const PASSTHRU_MSG *, unsigned long *, unsigned long);
using PfPassThruStopPeriodicMsg = long(PT_CALL *)(unsigned long, unsigned long);
using PfPassThruStartMsgFilter = long(PT_CALL *)(unsigned long, unsigned long, const PASSTHRU_MSG *, const PASSTHRU_MSG *,
                                                 const PASSTHRU_MSG *, unsigned long *);
using PfPassThruStopMsgFilter = long(PT_CALL *)(unsigned long, unsigned long);
using PfPassThruSetProgrammingVoltage = long(PT_CALL *)(unsigned long, unsigned long, unsigned long);
using PfPassThruReadVersion = long(PT_CALL *)(unsigned long, char *, char *, char *);
using PfPassThruGetLastError = long(PT_CALL *)(char *);
using PfPassThruIoctl = long(PT_CALL *)(unsigned long, unsigned long, const void *, void *);

struct VendorApi
{
    HMODULE module = nullptr;
    PfPassThruOpen open = nullptr;
    PfPassThruClose close = nullptr;
    PfPassThruConnect connect = nullptr;
    PfPassThruDisconnect disconnect = nullptr;
    PfPassThruReadMsgs read_msgs = nullptr;
    PfPassThruWriteMsgs write_msgs = nullptr;
    PfPassThruStartPeriodicMsg start_periodic_msg = nullptr;
    PfPassThruStopPeriodicMsg stop_periodic_msg = nullptr;
    PfPassThruStartMsgFilter start_msg_filter = nullptr;
    PfPassThruStopMsgFilter stop_msg_filter = nullptr;
    PfPassThruSetProgrammingVoltage set_programming_voltage = nullptr;
    PfPassThruReadVersion read_version = nullptr;
    PfPassThruGetLastError get_last_error = nullptr;
    PfPassThruIoctl ioctl = nullptr;
};

bool LoadVendorApi(const char *dll_path, VendorApi& api)
{
    // Use the absolute registered path; search dependencies next to that DLL.
    api.module = LoadLibraryExA(dll_path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!api.module)
    {
        return false;
    }
    // GetProcAddress names must match the DLL's exported symbol names exactly
    // (the synthetic fixture exports the undecorated J2534 names).
    api.open = reinterpret_cast<PfPassThruOpen>(GetProcAddress(api.module, "PassThruOpen"));
    api.close = reinterpret_cast<PfPassThruClose>(GetProcAddress(api.module, "PassThruClose"));
    api.connect = reinterpret_cast<PfPassThruConnect>(GetProcAddress(api.module, "PassThruConnect"));
    api.disconnect = reinterpret_cast<PfPassThruDisconnect>(GetProcAddress(api.module, "PassThruDisconnect"));
    api.read_msgs = reinterpret_cast<PfPassThruReadMsgs>(GetProcAddress(api.module, "PassThruReadMsgs"));
    api.write_msgs = reinterpret_cast<PfPassThruWriteMsgs>(GetProcAddress(api.module, "PassThruWriteMsgs"));
    api.start_periodic_msg =
        reinterpret_cast<PfPassThruStartPeriodicMsg>(GetProcAddress(api.module, "PassThruStartPeriodicMsg"));
    api.stop_periodic_msg =
        reinterpret_cast<PfPassThruStopPeriodicMsg>(GetProcAddress(api.module, "PassThruStopPeriodicMsg"));
    api.start_msg_filter =
        reinterpret_cast<PfPassThruStartMsgFilter>(GetProcAddress(api.module, "PassThruStartMsgFilter"));
    api.stop_msg_filter =
        reinterpret_cast<PfPassThruStopMsgFilter>(GetProcAddress(api.module, "PassThruStopMsgFilter"));
    api.set_programming_voltage =
        reinterpret_cast<PfPassThruSetProgrammingVoltage>(GetProcAddress(api.module, "PassThruSetProgrammingVoltage"));
    api.read_version = reinterpret_cast<PfPassThruReadVersion>(GetProcAddress(api.module, "PassThruReadVersion"));
    api.get_last_error = reinterpret_cast<PfPassThruGetLastError>(GetProcAddress(api.module, "PassThruGetLastError"));
    api.ioctl = reinterpret_cast<PfPassThruIoctl>(GetProcAddress(api.module, "PassThruIoctl"));

    return api.open && api.close && api.connect && api.disconnect && api.read_msgs && api.write_msgs &&
           api.start_periodic_msg && api.stop_periodic_msg && api.start_msg_filter && api.stop_msg_filter &&
           api.set_programming_voltage && api.read_version && api.get_last_error && api.ioctl;
}

// Every dispatch has the same shape: read the fixed-size payload (the header
// has already been consumed by runLoop), call the resolved vendor function,
// encode the fixed-size Response, send it. Serve() owns the framing; each
// Call*() only maps a Request onto its vendor call and the Response.

// Framing errors end the private connection; never try to resynchronise a
// truncated or unknown request and never dispatch it to the adapter.
template <typename Req, typename Resp>
bool Serve(const VendorApi& api, HANDLE in, HANDLE out, const FrameHeader& header,
           void (*call)(const VendorApi&, Req&, Resp&))
{
    Req req{};
    if (header.payload_size != sizeof(req) || !ReadFramePayload(in, &req, sizeof(req)))
        return false;
    Resp resp{};
    call(api, req, resp);
    return WriteFrame(out, header.function, &resp, sizeof(resp));
}

void CallOpen(const VendorApi& api, PassThruOpenRequest& req, PassThruOpenResponse& resp)
{
    req.name.back() = 0;
    unsigned long device_id = 0;
    resp.result = api.open(req.has_name ? req.name.data() : nullptr, &device_id);
    resp.device_id = device_id;
}

void CallClose(const VendorApi& api, PassThruCloseRequest& req, PassThruCloseResponse& resp)
{
    resp.result = api.close(req.device_id);
}

void CallConnect(const VendorApi& api, PassThruConnectRequest& req, PassThruConnectResponse& resp)
{
    unsigned long channel_id = 0;
    resp.result = api.connect(req.device_id, req.protocol_id, req.flags, req.baudrate, &channel_id);
    resp.channel_id = channel_id;
}

void CallDisconnect(const VendorApi& api, PassThruDisconnectRequest& req, PassThruDisconnectResponse& resp)
{
    resp.result = api.disconnect(req.channel_id);
}

void CallReadMsgs(const VendorApi& api, PassThruReadMsgsRequest& req, PassThruReadMsgsResponse& resp)
{
    unsigned long num_msgs = 1;
    resp.result = api.read_msgs(req.channel_id, &resp.msg, &num_msgs, req.timeout);
    if (num_msgs > 1 || (num_msgs && resp.msg.DataSize > sizeof(resp.msg.Data))) {
        resp.result = ERR_INVALID_MSG;
        num_msgs = 0;
    }
    if (resp.result != STATUS_NOERROR) num_msgs = 0;
    resp.num_msgs = num_msgs;
}

void CallWriteMsgs(const VendorApi& api, PassThruWriteMsgsRequest& req, PassThruWriteMsgsResponse& resp)
{
    if (req.msg.DataSize > sizeof(req.msg.Data)) { resp.result = ERR_INVALID_MSG; return; }
    unsigned long num_msgs = 1;
    resp.result = api.write_msgs(req.channel_id, &req.msg, &num_msgs, req.timeout);
    resp.num_msgs = num_msgs;
}

void CallStartPeriodicMsg(const VendorApi& api, PassThruStartPeriodicMsgRequest& req,
                          PassThruStartPeriodicMsgResponse& resp)
{
    if (req.msg.DataSize > sizeof(req.msg.Data)) { resp.result = ERR_INVALID_MSG; return; }
    unsigned long msg_id = 0;
    resp.result = api.start_periodic_msg(req.channel_id, &req.msg, &msg_id, req.time_interval);
    resp.msg_id = msg_id;
}

void CallStopPeriodicMsg(const VendorApi& api, PassThruStopPeriodicMsgRequest& req,
                         PassThruStopPeriodicMsgResponse& resp)
{
    resp.result = api.stop_periodic_msg(req.channel_id, req.msg_id);
}

void CallStartMsgFilter(const VendorApi& api, PassThruStartMsgFilterRequest& req, PassThruStartMsgFilterResponse& resp)
{
    if (req.mask_msg.DataSize > sizeof(req.mask_msg.Data) || req.pattern_msg.DataSize > sizeof(req.pattern_msg.Data) ||
        (req.has_flow_control_msg && req.flow_control_msg.DataSize > sizeof(req.flow_control_msg.Data))) {
        resp.result = ERR_INVALID_MSG; return;
    }
    unsigned long msg_id = 0;
    resp.result = api.start_msg_filter(req.channel_id, req.filter_type, &req.mask_msg, &req.pattern_msg,
                                       req.has_flow_control_msg ? &req.flow_control_msg : nullptr, &msg_id);
    resp.msg_id = msg_id;
}

void CallStopMsgFilter(const VendorApi& api, PassThruStopMsgFilterRequest& req, PassThruStopMsgFilterResponse& resp)
{
    resp.result = api.stop_msg_filter(req.channel_id, req.msg_id);
}

void CallSetProgrammingVoltage(const VendorApi& api, PassThruSetProgrammingVoltageRequest& req,
                               PassThruSetProgrammingVoltageResponse& resp)
{
    resp.result = api.set_programming_voltage(req.device_id, req.pin, req.voltage);
}

void CallReadVersion(const VendorApi& api, PassThruReadVersionRequest& req, PassThruReadVersionResponse& resp)
{
    resp.result =
        api.read_version(req.device_id, resp.firmware_version.data(), resp.dll_version.data(), resp.api_version.data());
}

void CallGetLastError(const VendorApi& api, PassThruGetLastErrorRequest& /*req*/, PassThruGetLastErrorResponse& resp)
{
    resp.result = api.get_last_error(resp.error_description.data());
}

void CallIoctl(const VendorApi& api, PassThruIoctlRequest& req, PassThruIoctlResponse& resp)
{
    switch (req.ioctl_id)
    {
    case SET_CONFIG:
    {
        if (req.num_config_params > req.config_params.size()) { resp.result = ERR_INVALID_IOCTL_VALUE; break; }
        SCONFIG_LIST scl{req.num_config_params, req.config_params.data()};
        resp.result = api.ioctl(req.channel_id, req.ioctl_id, &scl, nullptr);
        break;
    }
    case FIVE_BAUD_INIT:
    {
        if (req.input_byte_count > req.input_bytes.size() || !req.output_capacity || req.output_capacity > resp.output_bytes.size()) {
            resp.result = ERR_INVALID_IOCTL_VALUE; break;
        }
        SBYTE_ARRAY in_arr{req.input_byte_count, req.input_bytes.data()};
        SBYTE_ARRAY out_arr{req.output_capacity, resp.output_bytes.data()};
        resp.result = api.ioctl(req.channel_id, req.ioctl_id, &in_arr, &out_arr);
        if (out_arr.NumOfBytes > req.output_capacity) { resp.result = ERR_INVALID_MSG; break; }
        resp.output_byte_count = out_arr.NumOfBytes;
        break;
    }
    case FAST_INIT:
        if (req.fast_init_msg.DataSize > sizeof(req.fast_init_msg.Data)) { resp.result = ERR_INVALID_MSG; break; }
        resp.result = api.ioctl(req.channel_id, req.ioctl_id, &req.fast_init_msg, &resp.fast_init_msg);
        if (resp.fast_init_msg.DataSize > sizeof(resp.fast_init_msg.Data)) resp.result = ERR_INVALID_MSG;
        break;
    case READ_VBATT:
    case READ_PROG_VOLTAGE:
    {
        unsigned long vbatt = 0;
        resp.result = api.ioctl(req.channel_id, req.ioctl_id, nullptr, &vbatt);
        resp.vbatt = vbatt;
        break;
    }
    case CLEAR_RX_BUFFER:
    case CLEAR_TX_BUFFER:
    case CLEAR_PERIODIC_MSGS:
    case CLEAR_MSG_FILTERS:
        resp.result = api.ioctl(req.channel_id, req.ioctl_id, nullptr, nullptr);
        break;
    default:
        resp.result = ERR_INVALID_IOCTL_ID;
        break;
    }
}

using Handler = bool (*)(const VendorApi&, HANDLE, HANDLE, const FrameHeader&);

template <auto Call> bool Handle(const VendorApi& api, HANDLE in, HANDLE out, const FrameHeader& header)
{
    return Serve(api, in, out, header, Call);
}

struct Route
{
    Function function;
    Handler handler;
};

constexpr std::array kRoutes{
    Route{Function::kPassThruOpen, Handle<CallOpen>},
    Route{Function::kPassThruClose, Handle<CallClose>},
    Route{Function::kPassThruConnect, Handle<CallConnect>},
    Route{Function::kPassThruDisconnect, Handle<CallDisconnect>},
    Route{Function::kPassThruReadMsgs, Handle<CallReadMsgs>},
    Route{Function::kPassThruWriteMsgs, Handle<CallWriteMsgs>},
    Route{Function::kPassThruStartPeriodicMsg, Handle<CallStartPeriodicMsg>},
    Route{Function::kPassThruStopPeriodicMsg, Handle<CallStopPeriodicMsg>},
    Route{Function::kPassThruStartMsgFilter, Handle<CallStartMsgFilter>},
    Route{Function::kPassThruStopMsgFilter, Handle<CallStopMsgFilter>},
    Route{Function::kPassThruSetProgrammingVoltage, Handle<CallSetProgrammingVoltage>},
    Route{Function::kPassThruReadVersion, Handle<CallReadVersion>},
    Route{Function::kPassThruGetLastError, Handle<CallGetLastError>},
    Route{Function::kPassThruIoctl, Handle<CallIoctl>},
};

// runLoop() reads the fixed-size FrameHeader first via readFrameHeader (the
// header alone is enough to know the Function tag; the payload's shape isn't
// known until then), then dispatches on it. Each route's Serve() reads its
// own payload via readFramePayload once its Request type is known.
bool RunLoop(const VendorApi& api)
{
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);

    for (;;)
    {
        FrameHeader header{};
        if (!ReadFrameHeader(in, header))
        {
            return true; // pipe closed (parent exited) -- exit cleanly, not an error
        }
        if (header.function == Function::kShutdown)
        {
            return true;
        }
        const auto route = std::find_if(kRoutes.begin(), kRoutes.end(), [&](const Route& item) { return item.function == header.function; });
        if (route == kRoutes.end() || !route->handler(api, in, out, header))
            return false;
    }
}

} // namespace

int main(int argc, char **argv)
{
    if (argc != 2)
    {
        std::fprintf(stderr, "usage: j2534_bridge_host <vendor-dll-path>\n");
        return 1;
    }

    VendorApi api;
    const bool loaded = LoadVendorApi(argv[1], api);
    HelloResponse hello{kProtocolVersion, loaded ? STATUS_NOERROR : ERR_DEVICE_NOT_CONNECTED, loaded ? 0u : static_cast<std::uint32_t>(api.module ? ERROR_PROC_NOT_FOUND : GetLastError())};
    if (!WriteFrame(GetStdHandle(STD_OUTPUT_HANDLE), Function::kHello, &hello, sizeof(hello)) || !loaded) {
        if (api.module) FreeLibrary(api.module);
        return 1;
    }
    const bool ok = RunLoop(api);
    FreeLibrary(api.module);
    return ok ? 0 : 1;
}
