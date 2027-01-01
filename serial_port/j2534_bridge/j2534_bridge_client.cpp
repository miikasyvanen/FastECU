// SPDX-License-Identifier: GPL-3.0-only
// Adapted for FastECU from RcusStackwalker/FastECU (see README.md).
#if defined(_WIN32) && !defined(_WIN32_WINNT)
#define _WIN32_WINNT 0x0601
#endif
#include "j2534_bridge_client.h"
#include "j2534_bridge_protocol.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>
#include <utility>

using namespace j2534_bridge;

namespace
{

// Zero the unused part of a message and copy only the declared payload.
// Do not transmit uninitialised trailing bytes from the original application.
bool PackMsg(const PASSTHRU_MSG *msg, PASSTHRU_MSG& out)
{
    if (!msg || msg->DataSize > sizeof(msg->Data))
        return false;
    out = {};
    out.ProtocolID = msg->ProtocolID;
    out.RxStatus = msg->RxStatus;
    out.TxFlags = msg->TxFlags;
    out.Timestamp = msg->Timestamp;
    out.DataSize = msg->DataSize;
    out.ExtraDataIndex = msg->ExtraDataIndex;
    std::memcpy(out.Data, msg->Data, msg->DataSize);
    return true;
}

bool PackConfig(const SCONFIG_LIST *scl, PassThruIoctlRequest& req)
{
    if (!scl || scl->NumOfParams > req.config_params.size() || (scl->NumOfParams && !scl->ConfigPtr))
    {
        return false;
    }
    req.num_config_params = scl->NumOfParams;
    std::copy_n(scl->ConfigPtr, scl->NumOfParams, req.config_params.begin());
    return true;
}

bool PackBytes(const SBYTE_ARRAY *in_arr, PassThruIoctlRequest& req)
{
    if (!in_arr || in_arr->NumOfBytes > req.input_bytes.size() || (in_arr->NumOfBytes && !in_arr->BytePtr))
    {
        return false;
    }
    req.input_byte_count = in_arr->NumOfBytes;
    std::memcpy(req.input_bytes.data(), in_arr->BytePtr, in_arr->NumOfBytes);
    return true;
}

// Mirror image of j2534_bridge_host/main.cpp's CallIoctl: that function
// unpacks the typed Request fields back into the SCONFIG_LIST/SBYTE_ARRAY/
// unsigned-long* shapes PassThruIoctl's vendor signature expects; here we
// pack the caller's pInput into those same Request fields before sending.
// IoctlIDs the host doesn't give a typed shape to are sent as a bare request
// (channel_id/ioctl_id only) and rejected by the host's own default case with
// ERR_INVALID_IOCTL_ID -- no need to duplicate that validation on the client
// side. Returns false when the input does not fit the request.
bool PackIoctlInput(const void *p_input, PassThruIoctlRequest& req)
{
    switch (req.ioctl_id)
    {
    case SET_CONFIG:
        return PackConfig(static_cast<const SCONFIG_LIST *>(p_input), req);
    case FIVE_BAUD_INIT:
        return PackBytes(static_cast<const SBYTE_ARRAY *>(p_input), req);
    case FAST_INIT:
        return PackMsg(static_cast<const PASSTHRU_MSG *>(p_input), req.fast_init_msg);
    default:
        // NULL input (READ_VBATT/READ_PROG_VOLTAGE/CLEAR_*) or an
        // unrecognized id -- nothing to pack.
        return true;
    }
}

bool UnpackIoctlOutput(unsigned long ioctl_id, const PassThruIoctlResponse& resp, void *p_output)
{
    if (!p_output)
        return true;
    switch (ioctl_id)
    {
    case FIVE_BAUD_INIT:
    {
        auto& out_arr = *static_cast<SBYTE_ARRAY *>(p_output);
        if (resp.output_byte_count > out_arr.NumOfBytes || resp.output_byte_count > resp.output_bytes.size()) {
            out_arr.NumOfBytes = 0;
            return false;
        }
        out_arr.NumOfBytes = resp.output_byte_count;
        if (out_arr.NumOfBytes)
            std::memcpy(out_arr.BytePtr, resp.output_bytes.data(), out_arr.NumOfBytes);
        break;
    }
    case FAST_INIT:
        return PackMsg(&resp.fast_init_msg, *static_cast<PASSTHRU_MSG *>(p_output));
    case READ_VBATT:
    case READ_PROG_VOLTAGE:
        *static_cast<unsigned long *>(p_output) = resp.vbatt;
        break;
    default:
        break;
    }
    return true;
}

} // namespace

J2534BridgeClient::J2534BridgeClient(std::string host_exe_path, std::string vendor_dll_path)
    : host_exe_path_(std::move(host_exe_path)), vendor_dll_path_(std::move(vendor_dll_path))
{
}

J2534BridgeClient::~J2534BridgeClient()
{
    Stop();
}

bool J2534BridgeClient::IsRunning() const
{
    return running_ && process_info_.hProcess && WaitForSingleObject(process_info_.hProcess, 0) == WAIT_TIMEOUT;
}

bool J2534BridgeClient::Start()
{
    if (IsRunning())
        return true;
    Stop();
    exitConfirmed_ = false;
    last_error_.clear();
    HANDLE child_stdin_read = nullptr, child_stdin_write = nullptr;
    HANDLE child_stdout_read = nullptr, child_stdout_write = nullptr, child_stderr = nullptr;
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    auto closeHandle = [](HANDLE h) { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); };
    auto fail = [&](const char *stage) {
        const DWORD err = GetLastError();
        closeHandle(child_stdin_read); closeHandle(child_stdin_write);
        closeHandle(child_stdout_read); closeHandle(child_stdout_write); closeHandle(child_stderr);
        last_error_ = std::string(stage) + " (Win32 " + std::to_string(err) + ")";
        Stop();
        return false;
    };
    // Each complete request/response fits in the pipe buffer. No pipelining.
    constexpr DWORD pipeBuffer = 65536;
    if (!CreatePipe(&child_stdin_read, &child_stdin_write, &sa, pipeBuffer) ||
        !CreateReplyPipe(child_stdout_read, child_stdout_write, sa, pipeBuffer) ||
        !SetHandleInformation(child_stdin_write, HANDLE_FLAG_INHERIT, 0) ||
        !SetHandleInformation(child_stdout_read, HANDLE_FLAG_INHERIT, 0))
        return fail("Cannot create J2534 IPC pipes");
    child_stderr = CreateFileA("NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (child_stderr == INVALID_HANDLE_VALUE)
        return fail("Cannot create J2534 stderr handle");
    STARTUPINFOEXA si{};
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = child_stdin_read;
    si.StartupInfo.hStdOutput = child_stdout_write;
    si.StartupInfo.hStdError = child_stderr;
    SIZE_T attrSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attrSize);
    if (!attrSize)
        return fail("Cannot size J2534 handle list");
    std::vector<unsigned char> attributes(attrSize);
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
    if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &attrSize))
        return fail("Cannot initialize J2534 handle list");
    HANDLE inherited[] = {child_stdin_read, child_stdout_write, child_stderr};
    if (!UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                   inherited, sizeof(inherited), nullptr, nullptr))
    {
        const DWORD error = GetLastError();
        DeleteProcThreadAttributeList(si.lpAttributeList);
        SetLastError(error);
        return fail("Cannot restrict J2534 inherited handles");
    }
    std::string cmd_line = "\"" + host_exe_path_ + "\" \"" + vendor_dll_path_ + "\"";
    std::vector<char> cmd_line_buf(cmd_line.begin(), cmd_line.end());
    cmd_line_buf.push_back('\0');
    const BOOL created = CreateProcessA(host_exe_path_.c_str(), cmd_line_buf.data(), nullptr, nullptr, TRUE,
                        CREATE_SUSPENDED | CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT,
                        nullptr, nullptr, &si.StartupInfo, &process_info_);
    const DWORD createError = GetLastError();
    DeleteProcThreadAttributeList(si.lpAttributeList);
    if (!created)
    {
        SetLastError(createError);
        return fail("Cannot start x86 J2534 helper");
    }
    closeHandle(child_stdin_read); child_stdin_read = nullptr;
    closeHandle(child_stdout_write); child_stdout_write = nullptr;
    closeHandle(child_stderr); child_stderr = nullptr;
    // Refuse an untracked child: closing FastECU must release its adapter.
    job_object_ = CreateJobObjectA(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job_object_ || !SetInformationJobObject(job_object_, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) ||
        !AssignProcessToJobObject(job_object_, process_info_.hProcess) ||
        ResumeThread(process_info_.hThread) == static_cast<DWORD>(-1))
        return fail("Cannot initialize J2534 helper job");
    to_child_write_ = child_stdin_write;
    from_child_read_ = child_stdout_read;
    HelloResponse hello{};
    if (!ReadFrameExactTimed(from_child_read_, Function::kHello, &hello, sizeof(hello), 15000) ||
        hello.version != kProtocolVersion || hello.result != STATUS_NOERROR) {
        last_error_ = "J2534 helper/DLL initialization failed (Win32 " + std::to_string(hello.win_error) + ")";
        Stop();
        return false;
    }
    running_ = true;
    return true;
}

void J2534BridgeClient::Stop()
{
    running_ = false;
    // Closing stdin signals EOF, without a potentially blocked shutdown write.
    if (to_child_write_) { CloseHandle(to_child_write_); to_child_write_ = nullptr; }
    if (process_info_.hProcess) {
        DWORD result = WaitForSingleObject(process_info_.hProcess, 1000);
        if (result == WAIT_TIMEOUT) {
            TerminateProcess(process_info_.hProcess, 1);
            result = WaitForSingleObject(process_info_.hProcess, 1000);
        }
        exitConfirmed_ = result == WAIT_OBJECT_0;
    }
    if (from_child_read_) { CloseHandle(from_child_read_); from_child_read_ = nullptr; }
    if (job_object_) { CloseHandle(job_object_); job_object_ = nullptr; }
    if (process_info_.hProcess) CloseHandle(process_info_.hProcess);
    if (process_info_.hThread) CloseHandle(process_info_.hThread);
    process_info_ = {};
}

template <typename Req, typename Resp> bool J2534BridgeClient::Call(Function function, const Req& req, Resp& resp,
                                                                     std::uint64_t timeout_ms, IdleCallback idle)
{
    // A paint callback must never issue a second IPC request on these pipes.
    if (in_call_)
        return false;
    in_call_ = true;
    struct ResetCall { bool &active; ~ResetCall() { active = false; } } reset{in_call_};
    if (IsRunning() && WriteFrame(to_child_write_, function, &req, sizeof(req)) &&
        ReadFrameExactTimed(from_child_read_, function, &resp, sizeof(resp), timeout_ms, idle))
        return true;
    last_error_ = "J2534 helper IPC failed or timed out (function " + std::to_string(static_cast<unsigned>(function)) + ")";
    Stop();
    return false;
}

long J2534BridgeClient::PassThruOpen(const void *p_name, unsigned long *p_device_id)
{
    if (!p_device_id) return ERR_NULL_PARAMETER;
    PassThruOpenRequest req{};
    if (p_name)
    {
        req.has_name = true;
        const char *name = static_cast<const char *>(p_name);
        if (std::strlen(name) >= req.name.size()) return ERR_INVALID_IOCTL_VALUE;
        std::memcpy(req.name.data(), name, std::strlen(name) + 1);
    }
    PassThruOpenResponse resp{};
    if (!Call(Function::kPassThruOpen, req, resp))
    {
        return ERR_FAILED;
    }
    *p_device_id = resp.device_id;
    return resp.result;
}

long J2534BridgeClient::PassThruClose(unsigned long device_id)
{
    PassThruCloseRequest req{device_id};
    PassThruCloseResponse resp{};
    return Call(Function::kPassThruClose, req, resp) ? resp.result : ERR_FAILED;
}

long J2534BridgeClient::PassThruConnect(unsigned long device_id, unsigned long protocol_id, unsigned long flags,
                                        unsigned long baudrate, unsigned long *p_channel_id)
{
    if (!p_channel_id) return ERR_NULL_PARAMETER;
    PassThruConnectRequest req{device_id, protocol_id, flags, baudrate};
    PassThruConnectResponse resp{};
    if (!Call(Function::kPassThruConnect, req, resp))
    {
        return ERR_FAILED;
    }
    *p_channel_id = resp.channel_id;
    return resp.result;
}

long J2534BridgeClient::PassThruDisconnect(unsigned long channel_id)
{
    PassThruDisconnectRequest req{channel_id};
    PassThruDisconnectResponse resp{};
    return Call(Function::kPassThruDisconnect, req, resp) ? resp.result : ERR_FAILED;
}

long J2534BridgeClient::PassThruReadMsgs(unsigned long channel_id, PASSTHRU_MSG *p_msg, unsigned long *p_num_msgs,
                                         unsigned long timeout, IdleCallback idle)
{
    if (!p_msg || !p_num_msgs) return ERR_NULL_PARAMETER;
    const unsigned long count = *p_num_msgs;
    *p_num_msgs = 0;
    *p_msg = {};
    if (count != 1) return ERR_INVALID_IOCTL_VALUE;
    PassThruReadMsgsRequest req{channel_id, timeout};
    PassThruReadMsgsResponse resp{};
    if (!Call(Function::kPassThruReadMsgs, req, resp, std::max<std::uint64_t>(15000, std::uint64_t(timeout) + 5000), idle))
        return ERR_FAILED;
    if (resp.result != STATUS_NOERROR) return resp.result;
    if (resp.num_msgs > 1 || (resp.num_msgs && !PackMsg(&resp.msg, *p_msg)))
        return ERR_INVALID_MSG;
    *p_num_msgs = resp.num_msgs;
    return resp.result;
}

long J2534BridgeClient::PassThruWriteMsgs(unsigned long channel_id, const PASSTHRU_MSG *p_msg, unsigned long *p_num_msgs,
                                          unsigned long timeout)
{
    if (!p_msg || !p_num_msgs) return ERR_NULL_PARAMETER;
    const unsigned long count = *p_num_msgs;
    *p_num_msgs = 0;
    if (count != 1) return ERR_INVALID_IOCTL_VALUE;
    PassThruWriteMsgsRequest req{};
    req.channel_id = channel_id;
    req.timeout = timeout;
    if (!PackMsg(p_msg, req.msg)) return ERR_INVALID_MSG;
    PassThruWriteMsgsResponse resp{};
    if (!Call(Function::kPassThruWriteMsgs, req, resp, std::max<std::uint64_t>(15000, std::uint64_t(timeout) + 5000)))
        return ERR_FAILED;
    if (resp.num_msgs > 1) return ERR_INVALID_MSG;
    *p_num_msgs = resp.num_msgs;
    return resp.result;
}

long J2534BridgeClient::PassThruStartPeriodicMsg(unsigned long channel_id, const PASSTHRU_MSG *p_msg,
                                                 unsigned long *p_msg_id, unsigned long time_interval)
{
    PassThruStartPeriodicMsgRequest req{};
    req.channel_id = channel_id;
    req.time_interval = time_interval;
    if (!p_msg_id || !p_msg) return ERR_NULL_PARAMETER;
    if (!PackMsg(p_msg, req.msg)) return ERR_INVALID_MSG;
    PassThruStartPeriodicMsgResponse resp{};
    if (!Call(Function::kPassThruStartPeriodicMsg, req, resp))
    {
        return ERR_FAILED;
    }
    *p_msg_id = resp.msg_id;
    return resp.result;
}

long J2534BridgeClient::PassThruStopPeriodicMsg(unsigned long channel_id, unsigned long msg_id)
{
    PassThruStopPeriodicMsgRequest req{channel_id, msg_id};
    PassThruStopPeriodicMsgResponse resp{};
    return Call(Function::kPassThruStopPeriodicMsg, req, resp) ? resp.result : ERR_FAILED;
}

long J2534BridgeClient::PassThruStartMsgFilter(unsigned long channel_id, unsigned long filter_type,
                                               const PASSTHRU_MSG *p_mask_msg, const PASSTHRU_MSG *p_pattern_msg,
                                               const PASSTHRU_MSG *p_flow_control_msg, unsigned long *p_msg_id)
{
    PassThruStartMsgFilterRequest req{};
    req.channel_id = channel_id;
    req.filter_type = filter_type;
    if (!p_msg_id || !p_mask_msg || !p_pattern_msg) return ERR_NULL_PARAMETER;
    req.has_flow_control_msg = p_flow_control_msg != nullptr;
    if (!PackMsg(p_mask_msg, req.mask_msg) || !PackMsg(p_pattern_msg, req.pattern_msg) ||
        (p_flow_control_msg && !PackMsg(p_flow_control_msg, req.flow_control_msg)))
        return ERR_INVALID_MSG;
    PassThruStartMsgFilterResponse resp{};
    if (!Call(Function::kPassThruStartMsgFilter, req, resp))
    {
        return ERR_FAILED;
    }
    *p_msg_id = resp.msg_id;
    return resp.result;
}

long J2534BridgeClient::PassThruStopMsgFilter(unsigned long channel_id, unsigned long msg_id)
{
    PassThruStopMsgFilterRequest req{channel_id, msg_id};
    PassThruStopMsgFilterResponse resp{};
    return Call(Function::kPassThruStopMsgFilter, req, resp) ? resp.result : ERR_FAILED;
}

long J2534BridgeClient::PassThruSetProgrammingVoltage(unsigned long device_id, unsigned long pin, unsigned long voltage)
{
    PassThruSetProgrammingVoltageRequest req{device_id, pin, voltage};
    PassThruSetProgrammingVoltageResponse resp{};
    return Call(Function::kPassThruSetProgrammingVoltage, req, resp) ? resp.result : ERR_FAILED;
}

long J2534BridgeClient::PassThruReadVersion(char *p_api_version, char *p_dll_version, char *p_firmware_version,
                                            unsigned long device_id)
{
    PassThruReadVersionRequest req{device_id};
    PassThruReadVersionResponse resp{};
    if (!Call(Function::kPassThruReadVersion, req, resp))
    {
        return ERR_FAILED;
    }
    // Vendor-side buffers are 256 bytes; the J2534 caller is guaranteed
    // room for only 80 bytes. Preserve the original API and NUL-terminate.
    if (p_api_version)
    {
        std::memcpy(p_api_version, resp.api_version.data(), 79);
        p_api_version[79] = 0;
    }
    if (p_dll_version)
    {
        std::memcpy(p_dll_version, resp.dll_version.data(), 79);
        p_dll_version[79] = 0;
    }
    if (p_firmware_version)
    {
        std::memcpy(p_firmware_version, resp.firmware_version.data(), 79);
        p_firmware_version[79] = 0;
    }
    return resp.result;
}

long J2534BridgeClient::PassThruGetLastError(char *p_error_description)
{
    if (!p_error_description) return ERR_NULL_PARAMETER;
    if (!last_error_.empty() || !IsRunning()) {
        std::strncpy(p_error_description, last_error_.empty() ? "J2534 helper not running" : last_error_.c_str(), 79);
        p_error_description[79] = 0;
        return STATUS_NOERROR;
    }
    PassThruGetLastErrorRequest req{};
    PassThruGetLastErrorResponse resp{};
    if (!Call(Function::kPassThruGetLastError, req, resp)) {
        std::strncpy(p_error_description, last_error_.c_str(), 79);
        p_error_description[79] = 0;
        return ERR_FAILED;
    }
    std::memcpy(p_error_description, resp.error_description.data(), 79);
    p_error_description[79] = 0;
    return resp.result;
}

long J2534BridgeClient::PassThruIoctl(unsigned long channel_id, unsigned long ioctl_id, const void *p_input,
                                      void *p_output)
{
    PassThruIoctlRequest req{};
    req.channel_id = channel_id;
    req.ioctl_id = ioctl_id;
    if (ioctl_id == FIVE_BAUD_INIT) {
        auto *out = static_cast<SBYTE_ARRAY *>(p_output);
        if (!out || !out->BytePtr || !out->NumOfBytes || out->NumOfBytes > req.input_bytes.size())
            return ERR_INVALID_IOCTL_VALUE;
        req.output_capacity = out->NumOfBytes;
    }
    if ((ioctl_id == FAST_INIT || ioctl_id == READ_VBATT || ioctl_id == READ_PROG_VOLTAGE) && !p_output)
        return ERR_NULL_PARAMETER;
    if (!PackIoctlInput(p_input, req))
    {
        return ERR_FAILED;
    }
    PassThruIoctlResponse resp{};
    if (!Call(Function::kPassThruIoctl, req, resp))
    {
        return ERR_FAILED;
    }
    if (resp.result == STATUS_NOERROR && !UnpackIoctlOutput(ioctl_id, resp, p_output))
        return ERR_INVALID_MSG;
    return resp.result;
}
