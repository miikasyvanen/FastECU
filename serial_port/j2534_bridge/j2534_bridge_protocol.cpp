// SPDX-License-Identifier: GPL-3.0-only
// Adapted for FastECU from RcusStackwalker/FastECU (see README.md).
#include "j2534_bridge_protocol.h"
#include <algorithm>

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

// Parent reads only bytes already available in the pipe. No indefinite blocking
// read if the vendor DLL stalls. One caller and one response at a time.
bool ReadFrameExactTimed(HANDLE pipe, Function expected, void *payload, std::uint32_t size,
                         std::uint64_t timeout_ms, IdleCallback idle)
{
    const auto start = GetTickCount64();
    auto lastIdle = start;
    auto readTimed = [&](void *buffer, std::uint32_t count) {
        auto *bytes = static_cast<unsigned char *>(buffer);
        std::uint32_t done = 0;
        while (done < count) {
            if (GetTickCount64() - start >= timeout_ms)
                return false;
            DWORD available = 0;
            if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr))
                return false;
            if (!available) {
                const auto now = GetTickCount64();
                if (idle && now - lastIdle >= 10) {
                    lastIdle = now;
                    idle();
                }
                Sleep(1);
                continue;
            }
            DWORD got = 0;
            if (!ReadFile(pipe, bytes + done, std::min<DWORD>(available, count - done), &got, nullptr) || !got)
                return false;
            done += got;
        }
        return true;
    };
    FrameHeader header{};
    return size <= kMaxFramePayload && (!size || payload) &&
        readTimed(&header, sizeof(header)) && header.function == expected && header.payload_size == size &&
        readTimed(payload, size);
}

} // namespace j2534_bridge
