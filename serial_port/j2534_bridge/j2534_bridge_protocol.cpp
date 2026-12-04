// SPDX-License-Identifier: GPL-3.0-only
// Adapted for FastECU from RcusStackwalker/FastECU (see README.md).
#if defined(_WIN32) && !defined(_WIN32_WINNT)
#define _WIN32_WINNT 0x0601
#endif
#include "j2534_bridge_protocol.h"
#include <algorithm>
#include <atomic>
#include <string>

namespace j2534_bridge
{

namespace
{

bool WriteAll(HANDLE pipe, const void *data, std::uint32_t size)
{
    const auto *bytes = static_cast<const unsigned char *>(data);
    std::uint32_t written = 0;
    while (written < size)
    {
        DWORD chunk = 0;
        if (!WriteFile(pipe, bytes + written, size - written, &chunk, nullptr) || chunk == 0)
        {
            return false;
        }
        written += chunk;
    }
    return true;
}

bool ReadAll(HANDLE pipe, void *data, std::uint32_t size)
{
    auto *bytes = static_cast<unsigned char *>(data);
    std::uint32_t read = 0;
    while (read < size)
    {
        DWORD chunk = 0;
        if (!ReadFile(pipe, bytes + read, size - read, &chunk, nullptr) || chunk == 0)
        {
            return false;
        }
        read += chunk;
    }
    return true;
}

} // namespace

bool WriteFrame(HANDLE pipe, Function function, const void *payload, std::uint32_t payload_size)
{
    if (payload_size > kMaxFramePayload || (payload_size && !payload))
        return false;
    FrameHeader header{function, payload_size};
    if (!WriteAll(pipe, &header, sizeof(header)))
    {
        return false;
    }
    if (payload_size == 0)
    {
        return true;
    }
    return WriteAll(pipe, payload, payload_size);
}

bool ReadFrameHeader(HANDLE pipe, FrameHeader& out_header)
{
    return ReadAll(pipe, &out_header, sizeof(out_header)) && out_header.payload_size <= kMaxFramePayload;
}

bool ReadFramePayload(HANDLE pipe, void *payload, std::uint32_t payload_size)
{
    if (payload_size == 0)
    {
        return true;
    }
    return ReadAll(pipe, payload, payload_size);
}

bool ReadFrame(HANDLE pipe, FrameHeader& out_header, void *payload, std::uint32_t payload_capacity)
{
    if (!ReadFrameHeader(pipe, out_header))
    {
        return false;
    }
    if (out_header.payload_size > payload_capacity)
    {
        return false;
    }
    return ReadFramePayload(pipe, payload, out_header.payload_size);
}

bool CreateReplyPipe(HANDLE &reader, HANDLE &writer, SECURITY_ATTRIBUTES &childSecurity, DWORD bufferSize)
{
    reader = writer = nullptr;
    // One instance, one local client, a separate non-inheritable parent handle.
    // Open the synchronous writer ourselves before handing it to the child.
    static std::atomic<unsigned long> serial{0};
    const std::string name = "\\\\.\\pipe\\FastECU-J2534-" + std::to_string(GetCurrentProcessId()) +
        "-" + std::to_string(GetTickCount64()) + "-" + std::to_string(++serial);
    HANDLE server = CreateNamedPipeA(name.c_str(),
        PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1, bufferSize, bufferSize, 0, nullptr);
    if (server == INVALID_HANDLE_VALUE)
        return false;
    HANDLE client = CreateFileA(name.c_str(), GENERIC_WRITE, 0, &childSecurity,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    const auto fail = [&](DWORD error) {
        if (client != INVALID_HANDLE_VALUE) CloseHandle(client);
        CloseHandle(server);
        SetLastError(error);
        return false;
    };
    if (client == INVALID_HANDLE_VALUE)
        return fail(GetLastError());

    // CreateFile has already connected. ConnectNamedPipe normally reports
    // ERROR_PIPE_CONNECTED; a pending connect here is unexpected and fails closed.
    HANDLE event = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    if (!event)
        return fail(GetLastError());
    OVERLAPPED connect{};
    connect.hEvent = event;
    DWORD error = ConnectNamedPipe(server, &connect) ? ERROR_SUCCESS : GetLastError();
    if (error == ERROR_IO_PENDING) {
        CancelIoEx(server, &connect);
        DWORD ignored = 0;
        GetOverlappedResult(server, &connect, &ignored, TRUE);
        error = ERROR_INVALID_DATA;
    }
    CloseHandle(event);
    if (error != ERROR_SUCCESS && error != ERROR_PIPE_CONNECTED)
        return fail(error);
    ULONG peer = 0;
    if (!GetNamedPipeClientProcessId(server, &peer))
        return fail(GetLastError());
    if (peer != GetCurrentProcessId())
        return fail(ERROR_ACCESS_DENIED);
    reader = server;
    writer = client;
    return true;
}

// One response, one absolute deadline. An overlapped read is woken by the
// kernel as soon as data arrives; timer resolution no longer gates fast IPC.
bool ReadFrameExactTimed(HANDLE pipe, Function expected, void *payload, std::uint32_t size,
                         std::uint64_t timeout_ms, IdleCallback idle)
{
    if (!pipe || pipe == INVALID_HANDLE_VALUE || size > kMaxFramePayload || (size && !payload))
        return false;
    const auto start = GetTickCount64();
    const HANDLE event = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    if (!event)
        return false;
    struct CloseEvent { HANDLE h; ~CloseEvent() { CloseHandle(h); } } closeEvent{event};
    auto readTimed = [&](void *buffer, std::uint32_t count) {
        auto *bytes = static_cast<unsigned char *>(buffer);
        std::uint32_t done = 0;
        while (done < count) {
            if (GetTickCount64() - start >= timeout_ms || !ResetEvent(event))
                return false;
            OVERLAPPED operation{};
            operation.hEvent = event;
            // Never release a pending OVERLAPPED or its buffer before the
            // kernel has completed cancellation, including a completion race.
            struct PendingRead {
                HANDLE pipe;
                OVERLAPPED &operation;
                bool active = false;
                PendingRead(HANDLE handle, OVERLAPPED &overlapped)
                    : pipe(handle), operation(overlapped) {}
                ~PendingRead() {
                    if (active) {
                        CancelIoEx(pipe, &operation);
                        DWORD ignored = 0;
                        GetOverlappedResult(pipe, &operation, &ignored, TRUE);
                    }
                }
            } pending{pipe, operation};
            DWORD got = 0;
            if (!ReadFile(pipe, bytes + done, count - done, &got, &operation)) {
                if (GetLastError() != ERROR_IO_PENDING)
                    return false;
                pending.active = true;
                for (;;) {
                    const auto elapsed = GetTickCount64() - start;
                    if (elapsed >= timeout_ms)
                        return false;
                    // While the ECU is genuinely busy, preserve the existing
                    // restricted UI callback. Ready data does not wait a slice.
                    const DWORD wait = static_cast<DWORD>(std::min<std::uint64_t>(
                        timeout_ms - elapsed, idle ? 10ULL : 0xfffffffeULL));
                    const DWORD result = WaitForSingleObject(event, wait);
                    if (result == WAIT_OBJECT_0)
                        break;
                    if (result != WAIT_TIMEOUT || GetTickCount64() - start >= timeout_ms)
                        return false;
                    if (idle) idle();
                }
            }
            if (!GetOverlappedResult(pipe, &operation, &got, FALSE))
                return false;
            pending.active = false;
            if (!got || got > count - done)
                return false;
            done += got;
        }
        return true;
    };
    FrameHeader header{};
    return readTimed(&header, sizeof(header)) &&
        header.function == expected && header.payload_size == size && readTimed(payload, size);
}

} // namespace j2534_bridge
