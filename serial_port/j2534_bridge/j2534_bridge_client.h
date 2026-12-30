// SPDX-License-Identifier: GPL-3.0-only
// Adapted for FastECU from RcusStackwalker/FastECU (see README.md).
#pragma once

#include "../J2534_tactrix_win.h"
#include "j2534_bridge_protocol.h"

#include <string>
#include <windows.h>

class J2534BridgeClient
{
  public:
    J2534BridgeClient(std::string host_exe_path, std::string vendor_dll_path);
    ~J2534BridgeClient();

    bool Start();
    bool IsRunning() const;
    bool StopAndConfirm() { Stop(); return exitConfirmed_; }
    const std::string& LastError() const { return last_error_; }
    J2534BridgeClient(const J2534BridgeClient&) = delete;
    J2534BridgeClient& operator=(const J2534BridgeClient&) = delete;

    long PassThruOpen(const void *p_name, unsigned long *p_device_id);
    long PassThruClose(unsigned long device_id);
    long PassThruConnect(unsigned long device_id, unsigned long protocol_id, unsigned long flags,
                         unsigned long baudrate, unsigned long *p_channel_id);
    long PassThruDisconnect(unsigned long channel_id);
    long PassThruReadMsgs(unsigned long channel_id, PASSTHRU_MSG *p_msg, unsigned long *p_num_msgs,
                          unsigned long timeout, j2534_bridge::IdleCallback idle = nullptr);
    long PassThruWriteMsgs(unsigned long channel_id, const PASSTHRU_MSG *p_msg, unsigned long *p_num_msgs,
                           unsigned long timeout);
    long PassThruStartPeriodicMsg(unsigned long channel_id, const PASSTHRU_MSG *p_msg, unsigned long *p_msg_id,
                                  unsigned long time_interval);
    long PassThruStopPeriodicMsg(unsigned long channel_id, unsigned long msg_id);
    long PassThruStartMsgFilter(unsigned long channel_id, unsigned long filter_type, const PASSTHRU_MSG *p_mask_msg,
                                const PASSTHRU_MSG *p_pattern_msg, const PASSTHRU_MSG *p_flow_control_msg,
                                unsigned long *p_msg_id);
    long PassThruStopMsgFilter(unsigned long channel_id, unsigned long msg_id);
    long PassThruSetProgrammingVoltage(unsigned long device_id, unsigned long pin, unsigned long voltage);
    long PassThruReadVersion(char *p_api_version, char *p_dll_version, char *p_firmware_version,
                             unsigned long device_id);
    long PassThruGetLastError(char *p_error_description);
    long PassThruIoctl(unsigned long channel_id, unsigned long ioctl_id, const void *p_input, void *p_output);

  private:
    std::string host_exe_path_;
    std::string vendor_dll_path_;
    bool running_ = false;
    bool exitConfirmed_ = false;
    bool in_call_ = false;
    std::string last_error_;

    HANDLE to_child_write_ = nullptr;
    HANDLE from_child_read_ = nullptr;
    HANDLE job_object_ = nullptr;
    PROCESS_INFORMATION process_info_{};

    void Stop();
    // Sends one request and reads its response; on any pipe or protocol
    // failure, stops the host and returns false.
    template <typename Req, typename Resp> bool Call(j2534_bridge::Function function, const Req& req, Resp& resp,
                                                       std::uint64_t timeout_ms = 15000, j2534_bridge::IdleCallback idle = nullptr);
};
