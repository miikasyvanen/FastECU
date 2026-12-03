#ifndef TERMINAL_PROTOCOL_H
#define TERMINAL_PROTOCOL_H

#include "terminal_wait.h"
#include "terminal_reply.h"
#include <cstdint>
#include <string>

namespace terminal_protocol {
enum class Mode { Iso15765, RawCan, Ssm, Kwp };
enum class Reply { Unrelated, Pending, Negative, Positive, Raw };

inline bool canMode(Mode mode) { return mode == Mode::Iso15765 || mode == Mode::RawCan; }
inline unsigned maxPayload(Mode mode)
{
    switch (mode)
    {
    case Mode::Iso15765: return 4095;
    case Mode::RawCan: return 8;
    case Mode::Ssm: return 255;
    case Mode::Kwp: return 4128; // already framed by the operator
    }
    return 0;
}
inline int nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
// Syntax and transport size ONLY; this parser does not authorize service IDs.
inline bool parseHex(const std::string &text, unsigned limit, std::string &bytes)
{
    bytes.clear();
    int high = -1;
    for (char c : text)
    {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        const int low = nibble(c);
        if (low < 0) { bytes.clear(); return false; }
        if (high < 0) high = low;
        else
        {
            if (bytes.size() == limit) { bytes.clear(); return false; }
            bytes += char((high << 4) | low);
            high = -1;
        }
    }
    if (high >= 0 || bytes.empty()) { bytes.clear(); return false; }
    return true;
}
inline std::string hex(const std::string &bytes)
{
    std::string result;
    for (unsigned char b : bytes)
    {
        result += "0123456789abcdef"[b >> 4];
        result += "0123456789abcdef"[b & 15];
    }
    return result;
}
inline std::string canId(std::uint32_t id)
{
    std::string result;
    for (int shift = 24; shift >= 0; shift -= 8) result += char((id >> shift) & 0xff);
    return result;
}
inline unsigned char checksum(const std::string &bytes, std::size_t count)
{
    unsigned char sum = 0;
    for (std::size_t i = 0; i < count; ++i) sum += static_cast<unsigned char>(bytes[i]);
    return sum;
}
inline std::string frame(Mode mode, const std::string &bytes, std::uint32_t tester, std::uint32_t target)
{
    if (bytes.empty() || bytes.size() > maxPayload(mode)) return {};
    if (canMode(mode)) return canId(tester) + bytes;
    if (mode == Mode::Kwp) return bytes;
    std::string result(1, char(0x80));
    result += char(target); result += char(tester); result += char(bytes.size()); result += bytes;
    result += char(checksum(result, result.size()));
    return result;
}
// ISO-TP single frames can be recognized in raw CAN mode, but no automatic
// segmentation, Flow Control, or additional diagnostic requests are generated.
inline std::string singleFramePayload(const std::string &data)
{
    if (data.empty() || data.size() > 8) return {};
    const unsigned n = static_cast<unsigned char>(data[0]);
    return n >= 1 && n <= 7 && n < data.size() ? data.substr(1, n) : std::string{};
}
inline std::string klinePayload(Mode mode, const std::string &data, std::uint32_t source, std::uint32_t destination)
{
    if (data.size() < 5 || static_cast<unsigned char>(data[1]) != destination ||
        static_cast<unsigned char>(data[2]) != source ||
        checksum(data, data.size() - 1) != static_cast<unsigned char>(data.back())) return {};
    const unsigned fmt = static_cast<unsigned char>(data[0]);
    if (mode == Mode::Ssm && fmt != 0x80) return {};
    if (mode == Mode::Kwp && (fmt & 0x80) == 0) return {};
    const bool explicitLength = mode == Mode::Ssm || (fmt & 0x3f) == 0;
    const unsigned offset = explicitLength ? 4 : 3;
    const unsigned n = explicitLength ? static_cast<unsigned char>(data[3]) : (fmt & 0x3f);
    return n && data.size() == offset + n + 1 ? data.substr(offset, n) : std::string{};
}
// Addressed K-Line stream framing. Keep incomplete frames for the next poll;
// the caller owns the buffer and clears it on every new connection.
inline bool takeKlineFrame(Mode mode, std::string &buffer, std::string &frame)
{
    frame.clear();
    if (mode != Mode::Ssm && mode != Mode::Kwp) return false;
    while (!buffer.empty())
    {
        const unsigned fmt = static_cast<unsigned char>(buffer[0]);
        if ((mode == Mode::Ssm && fmt != 0x80) || (mode == Mode::Kwp && (fmt & 0x80) == 0))
        {
            buffer.erase(0, 1);
            continue;
        }
        const bool explicitLength = mode == Mode::Ssm || (fmt & 0x3f) == 0;
        const unsigned header = explicitLength ? 4 : 3;
        if (buffer.size() < header) return false;
        const unsigned size = explicitLength ? static_cast<unsigned char>(buffer[3]) : (fmt & 0x3f);
        if (!size) { buffer.erase(0, 1); continue; }
        const std::size_t total = header + size + 1;
        if (buffer.size() < total) return false;
        if (checksum(buffer, total - 1) != static_cast<unsigned char>(buffer[total - 1]))
        {
            buffer.erase(0, 1);
            continue;
        }
        frame = buffer.substr(0, total);
        buffer.erase(0, total);
        return true;
    }
    return false;
}
inline std::string requestPayload(Mode mode, const std::string &bytes, std::uint32_t tester, std::uint32_t target)
{
    if (mode == Mode::RawCan) return singleFramePayload(bytes);
    if (mode == Mode::Kwp) return klinePayload(mode, bytes, tester, target);
    return bytes;
}
inline bool targetFrame(Mode mode, const std::string &received, std::uint32_t target)
{
    return !canMode(mode) || (received.size() > 4 && received.compare(0, 4, canId(target)) == 0);
}
inline std::string replyPayload(Mode mode, const std::string &received, std::uint32_t tester, std::uint32_t target)
{
    if (!targetFrame(mode, received, target)) return {};
    if (mode == Mode::Iso15765) return received.substr(4);
    if (mode == Mode::RawCan) return singleFramePayload(received.substr(4));
    return klinePayload(mode, received, target, tester);
}

inline Reply classify(const std::string &request, const std::string &reply, bool correlate)
{
    if (request.empty() || reply.empty()) return Reply::Raw;
    if (terminal_wait::negative(request, reply))
        return static_cast<unsigned char>(reply[2]) == 0x78 ? Reply::Pending : Reply::Negative;
    // Never renew a transaction on a different service's NRC or a malformed NRC.
    if (static_cast<unsigned char>(reply[0]) == 0x7f) return Reply::Unrelated;
    if (!correlate) return Reply::Raw;
    const auto known = terminal_reply::replyPrefix(hex(request));
    if (!known.empty())
        return hex(reply).compare(0, known.size() - 8, known.substr(8)) == 0 ? Reply::Positive : Reply::Unrelated;
    const unsigned sid = static_cast<unsigned char>(request[0]);
    if (static_cast<unsigned char>(reply[0]) != ((sid + 0x40) & 0xff)) return Reply::Unrelated;
    // Generic echoed UDS subfunction: no fixed length or key format.
    if (request.size() >= 2 && (sid == 0x10 || sid == 0x11 || sid == 0x19 || sid == 0x27 ||
                               sid == 0x28 || sid == 0x3e || sid == 0x85))
        return reply.size() >= 2 && static_cast<unsigned char>(reply[1]) ==
               (static_cast<unsigned char>(request[1]) & 0x7f) ? Reply::Positive : Reply::Unrelated;
    if (request.size() >= 3 && (sid == 0x22 || sid == 0x2e || sid == 0x2f))
        return reply.size() >= 3 && reply.compare(1, 2, request, 1, 2) == 0 ? Reply::Positive : Reply::Unrelated;
    return Reply::Positive;
}
inline std::string describe(const std::string &request, const std::string &reply)
{
    // The existing decoder uses a four-byte CAN address prefix in its offsets.
    // Only verified application payloads reach it; the displayed actual ID is unchanged.
    return terminal_reply::describeReply(hex(request), "000007e8" + hex(reply));
}
} // namespace terminal_protocol
#endif
