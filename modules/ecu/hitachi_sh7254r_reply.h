#ifndef HITACHI_SH7254R_REPLY_H
#define HITACHI_SH7254R_REPLY_H

#include <cstddef>
#include <cstdint>
#include <initializer_list>

namespace HitachiSh7254rReply
{
enum class Result { Positive, Pending, Negative, Foreign, Invalid, Timeout, Cancelled, TransportError, PendingTimeout };

// A complete positive Mode 09 PID 02 reply may contain an unprogrammed VIN.
// Validate the field without changing transport or ECU admission decisions.
enum class VinState { Valid, NotProgrammed, Invalid };
template <typename Field>
VinState classifyVin(const Field &vin)
{
    if (vin.size() != 17) return VinState::Invalid;
    bool allZero = true, allFF = true, valid = true;
    for (int i = 0; i < 17; ++i) {
        const auto c = static_cast<uint8_t>(vin.at(i));
        allZero = allZero && c == 0;
        allFF = allFF && c == 0xFF;
        valid = valid && ((c >= '0' && c <= '9') ||
            (c >= 'A' && c <= 'Z' && c != 'I' && c != 'O' && c != 'Q'));
    }
    if (allZero || allFF) return VinState::NotProgrammed;
    return valid ? VinState::Valid : VinState::Invalid;
}

// J2534 ISO15765 frames carry a four-byte CAN identifier before the payload.
// A positive response must match the complete expected prefix, not just its SID.
template <typename Frame>
Result classify(const Frame &frame, uint8_t service,
                std::initializer_list<uint8_t> positive, std::size_t exactSize = 0)
{
    const auto size = static_cast<std::size_t>(frame.size());
    if (size < 4) return Result::Invalid;
    if (uint8_t(frame.at(0)) != 0 || uint8_t(frame.at(1)) != 0 ||
        uint8_t(frame.at(2)) != 7 || uint8_t(frame.at(3)) != 0xE8)
        return Result::Foreign;
    if (size < 5) return Result::Invalid;
    if (uint8_t(frame.at(4)) == 0x7F) {
        if (size < 7 || uint8_t(frame.at(5)) != service) return Result::Invalid;
        return uint8_t(frame.at(6)) == 0x78 ? Result::Pending : Result::Negative;
    }
    if (size < 4 + positive.size() || (exactSize && size != exactSize))
        return Result::Invalid;
    int i = 4;
    for (const auto value : positive)
        if (uint8_t(frame.at(i++)) != value) return Result::Invalid;
    return Result::Positive;
}

// elapsed() is a monotonic millisecond clock starting at zero. A matching
// Response Pending starts one bounded additional wait; further pending frames
// cannot extend it. No request is retransmitted here.
struct NeverReceiveFailed { bool operator()() const { return false; } };

inline const char *failureReason(Result result)
{
    switch (result) {
    case Result::TransportError: return "Receive/transport error";
    case Result::Timeout: return "no ECU response (timeout)";
    case Result::PendingTimeout: return "Response Pending deadline expired";
    case Result::Negative: return "negative ECU response";
    case Result::Cancelled: return "cancelled";
    default: return "invalid ECU response";
    }
}

template <typename Frame, typename Read, typename Elapsed, typename Cancelled,
          typename Failed = NeverReceiveFailed>
Result wait(Frame &frame, uint8_t service, std::initializer_list<uint8_t> positive,
            std::size_t exactSize, int answerMs, int pendingMs,
            Read read, Elapsed elapsed, Cancelled cancelled, Failed failed = Failed{})
{
    int64_t deadline = answerMs;
    bool pending = false;
    for (;;) {
        if (cancelled()) return Result::Cancelled;
        const int64_t remaining = deadline - elapsed();
        if (remaining <= 0) return pending ? Result::PendingTimeout : Result::Timeout;
        frame = read(static_cast<int>(remaining));
        if (failed()) return Result::TransportError;
        if (cancelled()) return Result::Cancelled;
        if (frame.size() == 0) {
            if (!pending) return Result::Timeout;
            // Silence between pending replies is not final; do not resend.
            continue;
        }
        const auto result = classify(frame, service, positive, exactSize);
        if (result == Result::Foreign) continue;
        if (result != Result::Pending) return result;
        if (!pending) {
            pending = true;
            deadline = elapsed() + pendingMs;
        }
    }
}
// A long-running programming operation may be silent before its final reply.
// Poll under a fixed overall deadline; neither silence nor pending nor a
// foreign frame restarts that deadline. Never send or resend from this helper.
template <typename Frame, typename Read, typename Elapsed, typename Failed = NeverReceiveFailed>
Result waitCompletion(Frame &frame, uint8_t service,
                      std::initializer_list<uint8_t> positive,
                      int totalMs, int pollMs, Read read, Elapsed elapsed, Failed failed = Failed{})
{
    bool pending = false;
    for (;;) {
        const int64_t remaining = totalMs - elapsed();
        if (remaining <= 0 || pollMs <= 0) return pending ? Result::PendingTimeout : Result::Timeout;
        frame = read(static_cast<int>(remaining < pollMs ? remaining : pollMs));
        if (failed()) return Result::TransportError;
        if (frame.size() == 0) continue;
        const auto result = classify(frame, service, positive);
        if (result == Result::Pending) { pending = true; continue; }
        if (result == Result::Foreign) continue;
        return result;
    }
}
} // namespace HitachiSh7254rReply

#endif
