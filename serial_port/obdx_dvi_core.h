#ifndef FASTECU_OBDX_DVI_CORE_H
#define FASTECU_OBDX_DVI_CORE_H

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace obdx_dvi {

// ============================================================================
// OBDX Pro VX Native DVI (Direct Vehicle Interface) binary framing
// Matches RayTuned.Core.ObdxDvi:
//   [command][length][data...][checksum]
//   checksum = (~(command + length + sum(data))) & 0xFF
// ============================================================================

constexpr std::uint8_t kCmdSend   = 0x10u; // send one raw CAN frame (4-byte BE id + payload)
constexpr std::uint8_t kCmdRecv   = 0x08u; // received CAN frame pushed by adapter
constexpr std::uint8_t kCmdProto  = 0x31u; // protocol select / networking on-off / exit DVI
constexpr std::uint8_t kCmdConfig = 0x34u; // bus speed, auto-formatting, acceptance filters
constexpr std::uint8_t kCmdOpt    = 0x24u; // options (e.g. disable network write-response status)
constexpr std::uint8_t kCmdInfo   = 0x22u; // info read (firmware/model) — liveness probe
constexpr std::uint8_t kCmdReset  = 0x25u; // reset — avoided so USB CDC never re-enumerates

// A real DVI CAN frame never carries more than 4-byte ID + 8-byte payload.
// Matches RayTuned ObdxDvi.MaxFrameData = 12 so stray ELM ASCII bytes
// (e.g. '>' = 0x3E = 62) are rejected immediately instead of stalling resync.
// CmdInfo (0x22) replies may carry up to 31 bytes (still below printable ASCII 0x20).
constexpr std::size_t kMaxCanFrameData  = 12u;
constexpr std::size_t kMaxInfoFrameData = 31u;
constexpr std::size_t kMaxIsoTpPayload  = 4095u;

constexpr std::uint16_t kUsbVendorId  = 0x0483u; // STMicroelectronics Virtual COM Port
constexpr std::uint16_t kUsbProductId = 0x5740u;

struct DviFrame {
    std::uint8_t command = 0;
    std::vector<std::uint8_t> data;
};

struct CanFrame {
    std::uint32_t id = 0;
    std::vector<std::uint8_t> data;
    bool extended = false;
    std::uint64_t seq = 0;
};

inline std::uint8_t checksum(std::uint8_t command, const std::uint8_t *data, std::size_t len) {
    unsigned sum = static_cast<unsigned>(command) + static_cast<unsigned>(len);
    for (std::size_t i = 0; i < len; ++i) sum += static_cast<unsigned>(data[i]);
    return static_cast<std::uint8_t>((~sum) & 0xFFu);
}

inline std::vector<std::uint8_t> encode(std::uint8_t command, const std::vector<std::uint8_t> &data) {
    std::vector<std::uint8_t> out;
    out.reserve(3u + data.size());
    out.push_back(command);
    out.push_back(static_cast<std::uint8_t>(data.size()));
    out.insert(out.end(), data.begin(), data.end());
    out.push_back(checksum(command, data.data(), data.size()));
    return out;
}

inline std::vector<std::uint8_t> encode(std::uint8_t command, std::initializer_list<std::uint8_t> data) {
    return encode(command, std::vector<std::uint8_t>(data));
}

inline std::vector<std::uint8_t> sendCan(std::uint32_t id, const std::uint8_t *payload, std::size_t len) {
    const std::size_t capped = std::min<std::size_t>(len, 8u);
    std::vector<std::uint8_t> data;
    data.reserve(4u + capped);
    data.push_back(static_cast<std::uint8_t>((id >> 24) & 0xFFu));
    data.push_back(static_cast<std::uint8_t>((id >> 16) & 0xFFu));
    data.push_back(static_cast<std::uint8_t>((id >> 8) & 0xFFu));
    data.push_back(static_cast<std::uint8_t>(id & 0xFFu));
    data.insert(data.end(), payload, payload + capped);
    return encode(kCmdSend, data);
}

inline std::vector<std::uint8_t> sendCan(const CanFrame &frame) {
    return sendCan(frame.id, frame.data.data(), frame.data.size());
}

// Hardware CAN acceptance filter configuration frame.
inline std::vector<std::uint8_t> filterFrame(std::uint8_t slot,
                                             std::uint32_t id,
                                             std::uint32_t mask = 0x7FFu,
                                             bool extended = false,
                                             bool enabled = true) {
    const std::uint8_t idMode = extended ? 0x01u : 0x00u;
    const std::uint8_t en = enabled ? 0x01u : 0x00u;
    return encode(kCmdConfig, {
        0x00u, slot,
        idMode, // 0 = 11-bit, 1 = 29-bit
        0x00u,  // filter type = pass
        en,
        static_cast<std::uint8_t>((id >> 24) & 0xFFu),
        static_cast<std::uint8_t>((id >> 16) & 0xFFu),
        static_cast<std::uint8_t>((id >> 8) & 0xFFu),
        static_cast<std::uint8_t>(id & 0xFFu),
        static_cast<std::uint8_t>((mask >> 24) & 0xFFu),
        static_cast<std::uint8_t>((mask >> 16) & 0xFFu),
        static_cast<std::uint8_t>((mask >> 8) & 0xFFu),
        static_cast<std::uint8_t>(mask & 0xFFu),
        0x00u, 0x00u, 0x00u, 0x00u,
    });
}

inline std::optional<std::uint8_t> canSpeedCode(std::uint32_t baudrate) {
    switch (baudrate) {
        case 125000u: return std::uint8_t(0x02u);
        case 250000u: return std::uint8_t(0x04u);
        case 500000u: return std::uint8_t(0x06u);
        case 1000000u: return std::uint8_t(0x07u);
        default: return std::nullopt;
    }
}

inline std::optional<CanFrame> recvCan(const DviFrame &frame) {
    if (frame.command != kCmdRecv || frame.data.size() < 4u || frame.data.size() > kMaxCanFrameData) {
        return std::nullopt;
    }
    CanFrame out;
    out.id = (static_cast<std::uint32_t>(frame.data[0]) << 24) |
             (static_cast<std::uint32_t>(frame.data[1]) << 16) |
             (static_cast<std::uint32_t>(frame.data[2]) << 8) |
             static_cast<std::uint32_t>(frame.data[3]);
    out.extended = out.id > 0x7FFu;
    out.data.assign(frame.data.begin() + 4, frame.data.end());
    return out;
}

// Streaming byte-resync DVI frame parser.
// A stray ASCII byte (e.g. ELM->DVI switch ack) or checksum mismatch advances
// by 1 byte instead of stalling.
class Parser {
public:
    explicit Parser(std::size_t maxData = kMaxCanFrameData) : maxData_(maxData) {}

    std::vector<DviFrame> feed(const std::uint8_t *chunk, std::size_t count) {
        if (chunk && count > 0) buf_.insert(buf_.end(), chunk, chunk + count);
        std::vector<DviFrame> frames;
        std::size_t pos = 0;
        while (buf_.size() - pos >= 3u) {
            const std::uint8_t cmd = buf_[pos];
            const std::size_t len = buf_[pos + 1u];
            const std::size_t limit = (cmd == kCmdInfo) ? kMaxInfoFrameData : maxData_;
            if (len > limit) {
                ++pos;
                continue;
            }
            const std::size_t total = len + 3u;
            if (buf_.size() - pos < total) break;
            const std::uint8_t expected = checksum(cmd, buf_.data() + pos + 2u, len);
            if (buf_[pos + total - 1u] == expected) {
                DviFrame f;
                f.command = cmd;
                f.data.assign(buf_.begin() + static_cast<std::ptrdiff_t>(pos + 2u),
                              buf_.begin() + static_cast<std::ptrdiff_t>(pos + 2u + len));
                frames.push_back(std::move(f));
                pos += total;
            } else {
                ++pos;
            }
        }
        if (pos > 0) {
            buf_.erase(buf_.begin(), buf_.begin() + static_cast<std::ptrdiff_t>(pos));
        }
        return frames;
    }

    void reset() { buf_.clear(); }
    std::size_t bufferedBytes() const { return buf_.size(); }

private:
    std::size_t maxData_;
    std::vector<std::uint8_t> buf_;
};

// ============================================================================
// ISO-TP (ISO 15765-2) segmentation & reassembly over raw CAN frames
// Matches RayTuned.Core.IsoTp (padded 8-byte CAN frames, CTS/WAIT/OVFLW,
// STmin handling, sequence-number verification).
// ============================================================================

inline std::vector<std::uint8_t> padTo8(const std::vector<std::uint8_t> &b) {
    if (b.size() >= 8u) return b;
    std::vector<std::uint8_t> out = b;
    out.resize(8u, 0x00u);
    return out;
}

inline std::vector<CanFrame> segmentIsoTp(std::uint32_t txId,
                                          const std::uint8_t *payload,
                                          std::size_t len,
                                          bool padFrames = true,
                                          bool extended = false) {
    std::vector<CanFrame> frames;
    if (len == 0u || len > kMaxIsoTpPayload) return frames;

    if (len <= 7u) {
        std::vector<std::uint8_t> body;
        body.reserve(8u);
        body.push_back(static_cast<std::uint8_t>(len & 0x0Fu));
        body.insert(body.end(), payload, payload + len);
        frames.push_back({txId, padFrames ? padTo8(body) : std::move(body), extended});
        return frames;
    }

    std::vector<std::uint8_t> first(8u, 0x00u);
    first[0] = static_cast<std::uint8_t>(0x10u | ((len >> 8) & 0x0Fu));
    first[1] = static_cast<std::uint8_t>(len & 0xFFu);
    std::memcpy(first.data() + 2u, payload, 6u);
    frames.push_back({txId, std::move(first), extended});

    std::size_t offset = 6u;
    std::uint8_t seq = 1u;
    while (offset < len) {
        const std::size_t chunk = std::min<std::size_t>(7u, len - offset);
        std::vector<std::uint8_t> body;
        body.reserve(8u);
        body.push_back(static_cast<std::uint8_t>(0x20u | (seq & 0x0Fu)));
        body.insert(body.end(), payload + offset, payload + offset + chunk);
        frames.push_back({txId, padFrames ? padTo8(body) : std::move(body), extended});
        offset += chunk;
        seq = static_cast<std::uint8_t>((seq + 1u) & 0x0Fu);
    }
    return frames;
}

inline unsigned separationMs(std::uint8_t raw) {
    if (raw >= 1u && raw <= 0x7Fu) return static_cast<unsigned>(raw);
    if (raw >= 0xF1u && raw <= 0xF9u) return 1u;
    return 0u;
}

enum class IsoTpStatus {
    Ok,
    Timeout,
    Overflow,
    ProtocolError,
    TransportError,
};

struct IsoTpLink {
    // Send one raw CAN frame. Returns false on transport failure.
    std::function<bool(const CanFrame &)> sendFrame;
    // Wait up to timeoutMs for a raw CAN frame matching `accept`.
    // Sets `transportError = true` if the link died; returns nullopt on timeout or error.
    std::function<std::optional<CanFrame>(unsigned long timeoutMs,
                                          const std::function<bool(const CanFrame &)> &accept,
                                          bool &transportError)> recvFrame;
    // High-resolution sleep for STmin delays.
    std::function<void(unsigned ms)> sleepMs;
};

inline IsoTpStatus sendIsoTp(const IsoTpLink &link,
                             std::uint32_t txId,
                             std::uint32_t rxId,
                             const std::uint8_t *payload,
                             std::size_t len,
                             unsigned long fcTimeoutMs,
                             bool padFrames,
                             bool extended,
                             std::string &errorOut) {
    errorOut.clear();
    const auto frames = segmentIsoTp(txId, payload, len, padFrames, extended);
    if (frames.empty()) {
        errorOut = "Invalid ISO-TP payload length";
        return IsoTpStatus::ProtocolError;
    }
    if (!link.sendFrame(frames[0])) {
        errorOut = "Failed to transmit CAN frame";
        return IsoTpStatus::TransportError;
    }
    std::size_t index = 1u;
    int waitCount = 0;
    while (index < frames.size()) {
        bool transportErr = false;
        const auto fc = link.recvFrame(
            fcTimeoutMs,
            [rxId](const CanFrame &f) {
                return f.id == rxId && f.data.size() >= 3u && (f.data[0] & 0xF0u) == 0x30u;
            },
            transportErr);
        if (transportErr) {
            errorOut = "Transport error while waiting for ISO-TP flow control";
            return IsoTpStatus::TransportError;
        }
        if (!fc.has_value()) {
            errorOut = "ECU did not send ISO-TP flow control (timeout)";
            return IsoTpStatus::Timeout;
        }
        const std::uint8_t fs = fc->data[0] & 0x0Fu;
        if (fs == 0x01u) {
            // WAIT: ECU asks us to wait for another Flow Control frame.
            if (++waitCount > 20) {
                errorOut = "ECU sent too many ISO-TP WAIT flow control frames";
                return IsoTpStatus::Timeout;
            }
            continue;
        }
        if (fs == 0x02u) {
            errorOut = "ECU reported ISO-TP buffer overflow";
            return IsoTpStatus::Overflow;
        }
        if (fs != 0x00u) {
            errorOut = "ECU sent invalid ISO-TP flow control status";
            return IsoTpStatus::ProtocolError;
        }
        waitCount = 0;
        const unsigned blockSize = fc->data[1];
        const unsigned stMin = separationMs(fc->data[2]);
        unsigned sentInBlock = 0u;
        while (index < frames.size() && (blockSize == 0u || sentInBlock < blockSize)) {
            if (stMin > 0u && link.sleepMs) link.sleepMs(stMin);
            if (!link.sendFrame(frames[index])) {
                errorOut = "Failed to transmit ISO-TP consecutive frame";
                return IsoTpStatus::TransportError;
            }
            ++index;
            ++sentInBlock;
        }
    }
    return IsoTpStatus::Ok;
}

inline IsoTpStatus recvIsoTp(const IsoTpLink &link,
                             const std::function<std::optional<std::uint32_t>(std::uint32_t rxId)> &flowTxForRx,
                             unsigned long firstFrameTimeoutMs,
                             unsigned long cfTimeoutMs,
                             bool padFrames,
                             std::uint32_t &rxIdOut,
                             std::vector<std::uint8_t> &payloadOut,
                             std::string &errorOut,
                             unsigned long overallTimeoutMs = 0ul) {
    payloadOut.clear();
    errorOut.clear();
    rxIdOut = 0u;

    bool transportErr = false;
    const auto first = link.recvFrame(
        firstFrameTimeoutMs,
        [&](const CanFrame &f) {
            if (f.data.empty()) return false;
            const std::uint8_t pci = f.data[0] & 0xF0u;
            if (pci != 0x00u && pci != 0x10u) return false;
            return flowTxForRx(f.id).has_value();
        },
        transportErr);
    if (transportErr) {
        errorOut = "Transport error while waiting for ECU response";
        return IsoTpStatus::TransportError;
    }
    if (!first.has_value()) {
        return IsoTpStatus::Timeout;
    }

    rxIdOut = first->id;
    const std::uint64_t ffSeq = first->seq;
    const std::uint8_t pci = first->data[0] & 0xF0u;
    if (pci == 0x00u) {
        const std::size_t len = first->data[0] & 0x0Fu;
        if (len == 0u || len > 7u || first->data.size() < 1u + len) {
            errorOut = "Malformed ISO-TP single frame";
            return IsoTpStatus::ProtocolError;
        }
        payloadOut.assign(first->data.begin() + 1, first->data.begin() + static_cast<std::ptrdiff_t>(1u + len));
        return IsoTpStatus::Ok;
    }

    // First Frame (0x10): must carry 2 PCI bytes + 6 initial payload bytes.
    if (first->data.size() < 8u) {
        errorOut = "Truncated ISO-TP first frame";
        return IsoTpStatus::ProtocolError;
    }
    const std::size_t totalLen = (static_cast<std::size_t>(first->data[0] & 0x0Fu) << 8) | first->data[1];
    if (totalLen < 8u || totalLen > kMaxIsoTpPayload) {
        errorOut = "Invalid ISO-TP multi-frame length";
        return IsoTpStatus::ProtocolError;
    }
    const auto txId = flowTxForRx(rxIdOut);
    if (!txId.has_value()) {
        errorOut = "No ISO-TP flow control TX ID registered for RX ID";
        return IsoTpStatus::ProtocolError;
    }

    payloadOut.reserve(totalLen);
    const std::size_t initialBytes = std::min<std::size_t>(first->data.size() - 2u, totalLen);
    payloadOut.insert(payloadOut.end(), first->data.begin() + 2,
                      first->data.begin() + static_cast<std::ptrdiff_t>(2u + initialBytes));

    // Send Flow Control CTS (BS=0, STmin=0).
    std::vector<std::uint8_t> fcBytes = {0x30u, 0x00u, 0x00u};
    if (padFrames) fcBytes = padTo8(fcBytes);
    if (!link.sendFrame({*txId, std::move(fcBytes), first->extended})) {
        errorOut = "Failed to transmit ISO-TP flow control frame";
        return IsoTpStatus::TransportError;
    }

    const unsigned long totalBudgetMs = (overallTimeoutMs > 0ul)
        ? overallTimeoutMs
        : std::max(firstFrameTimeoutMs, cfTimeoutMs);
    const auto overallDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(totalBudgetMs);

    std::uint8_t expectedSeq = 1u;
    while (payloadOut.size() < totalLen) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= overallDeadline) {
            errorOut = "ISO-TP multi-frame reassembly deadline expired";
            return IsoTpStatus::Timeout;
        }
        const auto remainingOverall = static_cast<unsigned long>(
            std::chrono::duration_cast<std::chrono::milliseconds>(overallDeadline - now).count());
        const unsigned long stepTimeout = std::min(cfTimeoutMs, std::max(1ul, remainingOverall));

        bool cfErr = false;
        const auto cf = link.recvFrame(
            stepTimeout,
            [rxIdOut, ffSeq](const CanFrame &f) {
                if (f.id != rxIdOut || f.data.empty() || (f.data[0] & 0xF0u) != 0x20u) return false;
                if (ffSeq != 0u && f.seq != 0u && f.seq <= ffSeq) return false;
                return true;
            },
            cfErr);
        if (cfErr) {
            errorOut = "Transport error during ISO-TP multi-frame receive";
            return IsoTpStatus::TransportError;
        }
        if (!cf.has_value()) {
            errorOut = "ECU stopped mid-message (ISO-TP consecutive frame timeout)";
            return IsoTpStatus::Timeout;
        }
        const std::uint8_t seq = cf->data[0] & 0x0Fu;
        if (seq != expectedSeq) {
            errorOut = "ISO-TP consecutive frame arrived out of order";
            return IsoTpStatus::ProtocolError;
        }
        if (cf->data.size() <= 1u) {
            errorOut = "Empty ISO-TP consecutive frame";
            return IsoTpStatus::ProtocolError;
        }
        const std::size_t avail = cf->data.size() - 1u;
        const std::size_t remaining = totalLen - payloadOut.size();
        if (remaining > 7u && avail < 7u) {
            errorOut = "Truncated non-final ISO-TP consecutive frame";
            return IsoTpStatus::ProtocolError;
        }
        if (remaining <= 7u && avail < remaining) {
            errorOut = "Truncated final ISO-TP consecutive frame";
            return IsoTpStatus::ProtocolError;
        }
        expectedSeq = static_cast<std::uint8_t>((expectedSeq + 1u) & 0x0Fu);
        const std::size_t need = std::min(avail, remaining);
        payloadOut.insert(payloadOut.end(), cf->data.begin() + 1,
                          cf->data.begin() + static_cast<std::ptrdiff_t>(1u + need));
    }

    return IsoTpStatus::Ok;
}

} // namespace obdx_dvi

#endif // FASTECU_OBDX_DVI_CORE_H
