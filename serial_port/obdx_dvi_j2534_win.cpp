#include "obdx_dvi_j2534_win.h"

#if defined(_WIN32) || defined(WIN32) || defined(_WIN64) || defined(WIN64)

#include <algorithm>
#include <cctype>
#include <cstring>

namespace obdx_dvi {

namespace {

constexpr unsigned long kDeviceId = 1;
constexpr unsigned long kChannelId = 1;
constexpr std::size_t kMaxRxQueue = 4096;
constexpr int kMaxConsecutiveReadFaults = 100; // ~2 s tolerance during writes
constexpr std::uint8_t kMaxHardwareFilterSlots = 10;

std::wstring toWidePortPath(const std::string &port) {
    std::wstring w;
    w.reserve(port.size() + 4);
    if (port.rfind("\\\\.\\", 0) != 0) w = L"\\\\.\\";
    for (unsigned char c : port) w.push_back(static_cast<wchar_t>(c));
    return w;
}

void sleepMsSimple(unsigned ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

} // namespace

ObdxDviJ2534::ObdxDviJ2534(const std::string &portName)
    : portName_(portName) {}

ObdxDviJ2534::~ObdxDviJ2534() {
    PassThruClose(kDeviceId);
}

std::string ObdxDviJ2534::lastError() const {
    std::lock_guard<std::mutex> lock(errorMutex_);
    return lastError_;
}

void ObdxDviJ2534::setError(const std::string &msg) {
    std::lock_guard<std::mutex> lock(errorMutex_);
    lastError_ = msg;
}

std::uint32_t ObdxDviJ2534::readBe32(const unsigned char *p) {
    return (static_cast<std::uint32_t>(p[0]) << 24) |
           (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) |
           static_cast<std::uint32_t>(p[3]);
}

void ObdxDviJ2534::writeBe32(unsigned char *p, std::uint32_t v) {
    p[0] = static_cast<unsigned char>((v >> 24) & 0xFFu);
    p[1] = static_cast<unsigned char>((v >> 16) & 0xFFu);
    p[2] = static_cast<unsigned char>((v >> 8) & 0xFFu);
    p[3] = static_cast<unsigned char>(v & 0xFFu);
}

void ObdxDviJ2534::sleepHighRes(unsigned ms) {
    if (ms == 0) return;
    if (ms > 16) {
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        return;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < deadline) {
        std::this_thread::yield();
    }
}

bool ObdxDviJ2534::writeRaw(const std::uint8_t *data, std::size_t len) {
    std::lock_guard<std::mutex> lock(writeMutex_);
    if (hPort_ == INVALID_HANDLE_VALUE || !hWriteEvent_ || linkLost_.load()) return false;
    std::size_t sent = 0;
    while (sent < len) {
        ResetEvent(hWriteEvent_);
        OVERLAPPED ov = {};
        ov.hEvent = hWriteEvent_;
        DWORD written = 0;
        const DWORD toWrite = static_cast<DWORD>(len - sent);
        if (!WriteFile(hPort_, data + sent, toWrite, &written, &ov)) {
            if (GetLastError() != ERROR_IO_PENDING) return false;
            const DWORD waitRes = WaitForSingleObject(hWriteEvent_, 1000);
            if (waitRes != WAIT_OBJECT_0) {
                CancelIoEx(hPort_, &ov);
                DWORD ignored = 0;
                GetOverlappedResult(hPort_, &ov, &ignored, TRUE);
                return false;
            }
            if (!GetOverlappedResult(hPort_, &ov, &written, FALSE)) return false;
        }
        if (written == 0) return false;
        sent += written;
    }
    return true;
}

bool ObdxDviJ2534::writeAscii(const char *text) {
    return writeRaw(reinterpret_cast<const std::uint8_t *>(text), std::strlen(text));
}

bool ObdxDviJ2534::sendDvi(std::uint8_t cmd, std::initializer_list<std::uint8_t> data) {
    const auto frame = encode(cmd, data);
    return writeRaw(frame.data(), frame.size());
}

bool ObdxDviJ2534::sendDviBytes(const std::vector<std::uint8_t> &frame) {
    return writeRaw(frame.data(), frame.size());
}

bool ObdxDviJ2534::sendDviBytesChecked(const std::vector<std::uint8_t> &frame, std::uint8_t cmd,
                                       unsigned long timeoutMs, bool requireAck) {
    {
        std::lock_guard<std::mutex> dl(dviReplyMutex_);
        dviReplyQueue_.clear();
    }
    if (!sendDviBytes(frame)) return false;

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    const std::uint8_t ackCmd = static_cast<std::uint8_t>(cmd + 0x10u);
    std::unique_lock<std::mutex> dl(dviReplyMutex_);
    for (;;) {
        for (auto it = dviReplyQueue_.begin(); it != dviReplyQueue_.end(); ++it) {
            if (it->command == ackCmd || it->command == cmd) {
                dviReplyQueue_.erase(it);
                return true;
            }
            if (it->command == 0x7Fu && !it->data.empty() && it->data[0] == cmd) {
                dviReplyQueue_.erase(it);
                setError("OBDX Pro VX rejected DVI configuration command.");
                return false;
            }
        }
        if (linkLost_.load()) return false;
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            if (requireAck) {
                setError("OBDX Pro VX did not acknowledge DVI command.");
                return false;
            }
            return true;
        }
        dviReplyCv_.wait_until(dl, deadline);
    }
}

bool ObdxDviJ2534::sendDviChecked(std::uint8_t cmd, std::initializer_list<std::uint8_t> data,
                                  unsigned long timeoutMs, bool requireAck) {
    return sendDviBytesChecked(encode(cmd, data), cmd, timeoutMs, requireAck);
}

bool ObdxDviJ2534::setNetworking(bool enabled) {
    std::lock_guard<std::mutex> nl(netMutex_);
    if (networkingEnabled_ == enabled) return true;
    if (!sendDviChecked(kCmdProto, {0x02u, static_cast<std::uint8_t>(enabled ? 0x01u : 0x00u)}, 150, true)) {
        return false;
    }
    networkingEnabled_ = enabled;
    return true;
}

bool ObdxDviJ2534::clearAllFiltersLocked() {
    if (!setNetworking(false)) return false;
    for (const auto &f : filters_) {
        sendDviBytes(filterFrame(f.slot, 0, 0x7FFu, f.extended, false));
        sleepMsSimple(10);
    }
    filters_.clear();
    rxToTx_.clear();
    txToRx_.clear();
    return true;
}

void ObdxDviJ2534::stopReader() {
    running_.store(false);
    if (hPort_ != INVALID_HANDLE_VALUE) {
        CancelIoEx(hPort_, nullptr);
    }
    if (readerThread_.joinable()) {
        readerThread_.join();
    }
}

void ObdxDviJ2534::stopPeriodicThread() {
    {
        std::lock_guard<std::mutex> lock(periodicMutex_);
        periodicRunning_.store(false);
        periodicMsgs_.clear();
    }
    periodicCv_.notify_all();
    if (periodicThread_.joinable()) {
        periodicThread_.join();
    }
}

bool ObdxDviJ2534::frameMatchesFiltersLocked(const CanFrame &frame) const {
    if (filters_.empty()) return true;
    for (const auto &f : filters_) {
        if ((frame.id & f.mask) == (f.pattern & f.mask)) return true;
    }
    return false;
}

void ObdxDviJ2534::onDviFrame(const DviFrame &frame) {
    if (auto can = recvCan(frame)) {
        bool accepted = false;
        {
            std::lock_guard<std::mutex> fl(filterMutex_);
            accepted = frameMatchesFiltersLocked(*can);
        }
        if (!accepted) return;
        {
            std::lock_guard<std::mutex> rl(rxMutex_);
            can->seq = nextRxSeq_++;
            if (rxQueue_.size() >= kMaxRxQueue) rxQueue_.pop_front();
            rxQueue_.push_back(std::move(*can));
        }
        rxCv_.notify_all();
        return;
    }
    if (frame.command == kCmdInfo || (frame.command == 0x7Fu && !frame.data.empty() && frame.data[0] == kCmdInfo)) {
        sawInfoReply_.store(true);
    }
    if (frame.command == kCmdInfo && !frame.data.empty()) {
        std::string ascii;
        for (std::uint8_t b : frame.data) {
            if (b >= 0x20u && b <= 0x7Eu) ascii.push_back(static_cast<char>(b));
        }
        if (!ascii.empty()) {
            std::lock_guard<std::mutex> el(errorMutex_);
            if (!firmwareInfo_.empty()) firmwareInfo_ += " ";
            firmwareInfo_ += ascii;
        }
    }
    {
        std::lock_guard<std::mutex> dl(dviReplyMutex_);
        if (dviReplyQueue_.size() >= 64u) dviReplyQueue_.pop_front();
        dviReplyQueue_.push_back(frame);
    }
    dviReplyCv_.notify_all();
}

void ObdxDviJ2534::readerLoop() {
    std::uint8_t buf[4096];
    int faults = 0;
    while (running_.load()) {
        if (hPort_ == INVALID_HANDLE_VALUE || !hReadEvent_) break;
        ResetEvent(hReadEvent_);
        OVERLAPPED ov = {};
        ov.hEvent = hReadEvent_;
        DWORD bytesRead = 0;
        bool ok = ReadFile(hPort_, buf, sizeof(buf), &bytesRead, &ov) != FALSE;
        if (!ok) {
            const DWORD err = GetLastError();
            if (err == ERROR_IO_PENDING) {
                const DWORD waitRes = WaitForSingleObject(hReadEvent_, 100);
                if (!running_.load()) {
                    CancelIoEx(hPort_, &ov);
                    DWORD ignored = 0;
                    GetOverlappedResult(hPort_, &ov, &ignored, TRUE);
                    break;
                }
                if (waitRes == WAIT_TIMEOUT) {
                    CancelIoEx(hPort_, &ov);
                    DWORD got = 0;
                    if (GetOverlappedResult(hPort_, &ov, &got, TRUE) && got > 0) {
                        faults = 0;
                        const auto frames = parser_.feed(buf, static_cast<std::size_t>(got));
                        for (const auto &f : frames) onDviFrame(f);
                    }
                    continue;
                }
                ok = (waitRes == WAIT_OBJECT_0) &&
                     (GetOverlappedResult(hPort_, &ov, &bytesRead, FALSE) != FALSE);
            }
        }
        if (!ok) {
            if (!running_.load()) break;
            if (++faults >= kMaxConsecutiveReadFaults) {
                linkLost_.store(true);
                setError("OBDX Pro VX cable was unplugged or stopped responding.");
                rxCv_.notify_all();
                break;
            }
            sleepMsSimple(20);
            continue;
        }
        faults = 0;
        if (bytesRead == 0) continue;
        const auto frames = parser_.feed(buf, static_cast<std::size_t>(bytesRead));
        for (const auto &f : frames) onDviFrame(f);
    }
}

void ObdxDviJ2534::periodicLoop() {
    while (periodicRunning_.load()) {
        std::vector<std::pair<unsigned long, PASSTHRU_MSG>> due;
        auto nextWake = std::chrono::steady_clock::now() + std::chrono::milliseconds(50);
        {
            std::unique_lock<std::mutex> lock(periodicMutex_);
            const auto now = std::chrono::steady_clock::now();
            for (auto &entry : periodicMsgs_) {
                if (now >= entry.nextDue) {
                    due.emplace_back(entry.msgId, entry.msg);
                    entry.nextDue = now + std::chrono::milliseconds(entry.intervalMs);
                }
                if (entry.nextDue < nextWake) nextWake = entry.nextDue;
            }
            if (due.empty()) {
                periodicCv_.wait_until(lock, nextWake, [&]() { return !periodicRunning_.load(); });
                continue;
            }
        }
        for (const auto &item : due) {
            {
                std::lock_guard<std::mutex> lock(periodicMutex_);
                if (!periodicRunning_.load()) break;
                const bool stillActive = std::any_of(periodicMsgs_.begin(), periodicMsgs_.end(),
                                                     [&](const PeriodicEntry &e) { return e.msgId == item.first; });
                if (!stillActive) continue;
                inFlightPeriodicId_ = item.first;
            }
            unsigned long count = 1;
            PassThruWriteMsgs(kChannelId, &item.second, &count, 100);
            {
                std::lock_guard<std::mutex> lock(periodicMutex_);
                inFlightPeriodicId_ = 0;
            }
            periodicCv_.notify_all();
        }
    }
}

std::optional<CanFrame> ObdxDviJ2534::popMatchingFrame(
    unsigned long timeoutMs,
    const std::function<bool(const CanFrame &)> &accept,
    bool &transportError,
    j2534_bridge::IdleCallback idle,
    bool discardOlderSameId)
{
    transportError = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(rxMutex_);
            for (auto it = rxQueue_.begin(); it != rxQueue_.end(); ++it) {
                if (accept(*it)) {
                    CanFrame out = std::move(*it);
                    rxQueue_.erase(it);
                    if (discardOlderSameId && out.seq != 0u) {
                        rxQueue_.erase(
                            std::remove_if(rxQueue_.begin(), rxQueue_.end(),
                                           [&](const CanFrame &f) {
                                               return f.id == out.id && f.seq != 0u && f.seq < out.seq;
                                           }),
                            rxQueue_.end());
                    }
                    return out;
                }
            }
            if (linkLost_.load() || !deviceOpen_.load()) {
                transportError = true;
                return std::nullopt;
            }
            const auto now = std::chrono::steady_clock::now();
            if (now >= deadline) return std::nullopt;
            const auto stepEnd = idle
                ? std::min(deadline, now + std::chrono::milliseconds(10))
                : deadline;
            rxCv_.wait_until(lock, stepEnd);
        }
        if (idle) idle();
    }
}

long ObdxDviJ2534::PassThruOpen(const void * /*pName*/, unsigned long *pDeviceID) {
    if (!pDeviceID) return ERR_NULL_PARAMETER;
    if (deviceOpen_.load()) {
        setError("OBDX Pro VX port is already open.");
        return ERR_DEVICE_IN_USE;
    }

    const std::wstring path = toWidePortPath(portName_);
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        if (err == ERROR_ACCESS_DENIED) {
            setError(portName_ + " is already in use. Close OBDX Pro Manager, RayTuned, or any other OBD app and retry.");
            return ERR_DEVICE_IN_USE;
        }
        setError("Could not open " + portName_ + " (Windows error " + std::to_string(err) + ").");
        return ERR_DEVICE_NOT_CONNECTED;
    }

    HANDLE readEvt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE writeEvt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!readEvt || !writeEvt) {
        if (readEvt) CloseHandle(readEvt);
        if (writeEvt) CloseHandle(writeEvt);
        CloseHandle(h);
        setError("Failed to allocate Windows I/O events for " + portName_ + ".");
        return ERR_FAILED;
    }

    SetupComm(h, 16384, 16384);
    DCB dcb = {};
    dcb.DCBlength = sizeof(dcb);
    if (GetCommState(h, &dcb)) {
        dcb.BaudRate = CBR_115200;
        dcb.ByteSize = 8;
        dcb.Parity = NOPARITY;
        dcb.StopBits = ONESTOPBIT;
        dcb.fBinary = TRUE;
        dcb.fDtrControl = DTR_CONTROL_ENABLE;
        dcb.fRtsControl = RTS_CONTROL_ENABLE;
        dcb.fOutxCtsFlow = FALSE;
        dcb.fOutxDsrFlow = FALSE;
        dcb.fOutX = FALSE;
        dcb.fInX = FALSE;
        SetCommState(h, &dcb);
    }

    COMMTIMEOUTS to = {};
    to.ReadIntervalTimeout = MAXDWORD;
    to.ReadTotalTimeoutMultiplier = MAXDWORD;
    to.ReadTotalTimeoutConstant = 20;
    to.WriteTotalTimeoutMultiplier = 0;
    to.WriteTotalTimeoutConstant = 1000;
    SetCommTimeouts(h, &to);
    PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR);

    hPort_ = h;
    hReadEvent_ = readEvt;
    hWriteEvent_ = writeEvt;
    parser_.reset();
    sawInfoReply_.store(false);
    linkLost_.store(false);
    {
        std::lock_guard<std::mutex> dl(dviReplyMutex_);
        dviReplyQueue_.clear();
    }
    {
        std::lock_guard<std::mutex> nl(netMutex_);
        networkingEnabled_ = false;
    }
    {
        std::lock_guard<std::mutex> lock(errorMutex_);
        firmwareInfo_.clear();
        lastError_.clear();
    }
    running_.store(true);
    readerThread_ = std::thread(&ObdxDviJ2534::readerLoop, this);

    // ELM text mode -> native DVI binary mode (exact RayTuned handshake; no ATZ/ATWS reset).
    sleepMsSimple(150);
    bool ok = writeAscii("ATE0\r");
    sleepMsSimple(90);
    if (ok) ok = writeAscii("ATAR\r");
    sleepMsSimple(50);
    if (ok) ok = writeAscii("DXDP1\r");
    sleepMsSimple(160);
    sawInfoReply_.store(false);
    if (ok) ok = sendDvi(kCmdInfo, {0x01u, 0x01u}); // firmware
    if (ok) ok = sendDvi(kCmdInfo, {0x01u, 0x02u}); // model

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1200);
    while (ok && !sawInfoReply_.load() && std::chrono::steady_clock::now() < deadline) {
        sleepMsSimple(10);
    }

    if (!ok || !sawInfoReply_.load()) {
        stopReader();
        CloseHandle(hPort_);
        hPort_ = INVALID_HANDLE_VALUE;
        if (hReadEvent_) { CloseHandle(hReadEvent_); hReadEvent_ = nullptr; }
        if (hWriteEvent_) { CloseHandle(hWriteEvent_); hWriteEvent_ = nullptr; }
        setError("OBDX Pro VX on " + portName_ + " did not answer in native DVI mode. Unplug USB and OBD for 10 seconds, reconnect, and retry.");
        return ERR_DEVICE_NOT_CONNECTED;
    }

    deviceOpen_.store(true);
    *pDeviceID = kDeviceId;
    return STATUS_NOERROR;
}

long ObdxDviJ2534::PassThruClose(unsigned long /*DeviceID*/) {
    stopPeriodicThread();
    if (hPort_ != INVALID_HANDLE_VALUE) {
        if (deviceOpen_.load() && !linkLost_.load()) {
            // Disable networking and cleanly switch back to ELM (31 02 06 00).
            // Never send 0x25 reset, which re-enumerates the STM32 USB CDC port.
            setNetworking(false);
            sendDvi(kCmdProto, {0x06u, 0x00u});
            sleepMsSimple(20);
        }
        stopReader();
        CloseHandle(hPort_);
        hPort_ = INVALID_HANDLE_VALUE;
    } else {
        stopReader();
    }
    if (hReadEvent_) { CloseHandle(hReadEvent_); hReadEvent_ = nullptr; }
    if (hWriteEvent_) { CloseHandle(hWriteEvent_); hWriteEvent_ = nullptr; }
    deviceOpen_.store(false);
    channelOpen_.store(false);
    {
        std::lock_guard<std::mutex> nl(netMutex_);
        networkingEnabled_ = false;
    }
    {
        std::lock_guard<std::mutex> rl(rxMutex_);
        rxQueue_.clear();
    }
    {
        std::lock_guard<std::mutex> fl(filterMutex_);
        filters_.clear();
        rxToTx_.clear();
        txToRx_.clear();
    }
    return STATUS_NOERROR;
}

long ObdxDviJ2534::PassThruConnect(unsigned long /*DeviceID*/, unsigned long ProtocolID,
                                   unsigned long Flags, unsigned long Baudrate,
                                   unsigned long *pChannelID) {
    if (!pChannelID) return ERR_NULL_PARAMETER;
    if (!deviceOpen_.load() || linkLost_.load()) return ERR_DEVICE_NOT_CONNECTED;
    if (channelOpen_.load()) return ERR_CHANNEL_IN_USE;

    if (ProtocolID != CAN && ProtocolID != ISO15765) {
        setError("OBDX Pro VX Native DVI supports CAN / ISO15765 only (K-Line requires a K-Line/J2534 interface).");
        return ERR_NOT_SUPPORTED;
    }
    const auto speed = canSpeedCode(static_cast<std::uint32_t>(Baudrate));
    if (!speed.has_value()) {
        setError("Unsupported CAN bitrate for OBDX Pro VX DVI: " + std::to_string(Baudrate));
        return ERR_INVALID_BAUDRATE;
    }

    // Configure HS-CAN with adapter auto-formatting/ISO-TP disabled so we own ISO-TP.
    bool ok = sendDviChecked(kCmdProto, {0x01u, 0x02u}, 150, true);                        // HS-CAN
    if (ok) ok = sendDviChecked(kCmdConfig, {0x15u, *speed}, 150, false);                  // bus speed
    if (ok) ok = sendDviChecked(kCmdConfig, {0x0Fu, 0x00u}, 150, false);                   // no TX auto-format
    if (ok) ok = sendDviChecked(kCmdConfig, {0x0Bu, 0x00u}, 150, false);                   // no RX auto-process (raw)
    if (ok) ok = sendDviChecked(kCmdConfig, {0x0Eu, 0x00u}, 150, false);                   // no adapter padding
    if (ok) ok = sendDviChecked(kCmdOpt, {0x01u, 0x00u}, 150, false);                      // no network write-response status
    if (!ok) {
        setError("Failed to configure OBDX Pro VX HS-CAN parameters.");
        return ERR_FAILED;
    }

    {
        std::lock_guard<std::mutex> fl(filterMutex_);
        filters_.clear();
        rxToTx_.clear();
        txToRx_.clear();
    }
    {
        std::lock_guard<std::mutex> rl(rxMutex_);
        rxQueue_.clear();
    }

    protocol_ = ProtocolID;
    flags_ = Flags;
    baudrate_ = Baudrate;
    channelOpen_.store(true);
    *pChannelID = kChannelId;
    return STATUS_NOERROR;
}

long ObdxDviJ2534::PassThruDisconnect(unsigned long /*ChannelID*/) {
    stopPeriodicThread();
    if (deviceOpen_.load() && !linkLost_.load()) {
        std::lock_guard<std::mutex> fl(filterMutex_);
        clearAllFiltersLocked();
    }
    channelOpen_.store(false);
    {
        std::lock_guard<std::mutex> rl(rxMutex_);
        rxQueue_.clear();
    }
    return STATUS_NOERROR;
}

long ObdxDviJ2534::PassThruStartMsgFilter(unsigned long /*ChannelID*/, unsigned long FilterType,
                                          const PASSTHRU_MSG *pMaskMsg, const PASSTHRU_MSG *pPatternMsg,
                                          const PASSTHRU_MSG *pFlowControlMsg, unsigned long *pMsgID) {
    if (!channelOpen_.load() || linkLost_.load()) return ERR_INVALID_CHANNEL_ID;
    if (!pMaskMsg || !pPatternMsg || !pMsgID) return ERR_NULL_PARAMETER;
    if (pMaskMsg->DataSize < 4 || pPatternMsg->DataSize < 4) return ERR_INVALID_MSG;
    if (FilterType == FLOW_CONTROL_FILTER && (!pFlowControlMsg || pFlowControlMsg->DataSize < 4)) {
        return ERR_INVALID_MSG;
    }

    const std::uint32_t rawMask = readBe32(pMaskMsg->Data);
    const std::uint32_t rawPattern = readBe32(pPatternMsg->Data);
    const std::uint32_t rawFlowTx = (FilterType == FLOW_CONTROL_FILTER) ? readBe32(pFlowControlMsg->Data) : 0u;
    const bool extended = ((pPatternMsg->TxFlags & CAN_29BIT_ID) != 0) || (rawPattern > 0x7FFu);
    const std::uint32_t idWidthMask = extended ? 0x1FFFFFFFu : 0x7FFu;
    const std::uint32_t mask = rawMask & idWidthMask;
    const std::uint32_t pattern = rawPattern & idWidthMask;
    const std::uint32_t flowTx = rawFlowTx & idWidthMask;

    std::lock_guard<std::mutex> fl(filterMutex_);
    if (filters_.size() >= kMaxHardwareFilterSlots) {
        setError("OBDX Pro VX hardware CAN filter limit reached.");
        return ERR_EXCEEDED_LIMIT;
    }

    // Find lowest unused hardware filter slot.
    std::uint8_t slot = 0;
    while (slot < kMaxHardwareFilterSlots) {
        const bool used = std::any_of(filters_.begin(), filters_.end(),
                                      [slot](const FilterEntry &e) { return e.slot == slot; });
        if (!used) break;
        ++slot;
    }

    if (!setNetworking(false)) {
        setError("Failed to pause OBDX networking to install filter.");
        return ERR_FAILED;
    }
    const bool wrote = sendDviBytesChecked(filterFrame(slot, pattern, mask, extended, true), kCmdConfig, 150, false);
    const bool resumed = wrote && setNetworking(true);
    if (!resumed) {
        setError("Failed to install OBDX CAN acceptance filter.");
        return ERR_FAILED;
    }

    FilterEntry entry;
    entry.filterId = nextFilterId_++;
    entry.slot = slot;
    entry.type = FilterType;
    entry.mask = mask;
    entry.pattern = pattern;
    entry.flowTx = flowTx;
    entry.extended = extended;
    filters_.push_back(entry);
    if (FilterType == FLOW_CONTROL_FILTER) {
        rxToTx_[pattern] = flowTx;
        txToRx_[flowTx] = pattern;
    }
    *pMsgID = entry.filterId;
    return STATUS_NOERROR;
}

long ObdxDviJ2534::PassThruStopMsgFilter(unsigned long /*ChannelID*/, unsigned long MsgID) {
    if (!channelOpen_.load()) return ERR_INVALID_CHANNEL_ID;
    std::lock_guard<std::mutex> fl(filterMutex_);
    auto it = std::find_if(filters_.begin(), filters_.end(),
                           [MsgID](const FilterEntry &e) { return e.filterId == MsgID; });
    if (it == filters_.end()) return ERR_INVALID_FILTER_ID;
    const auto removed = *it;
    filters_.erase(it);
    rxToTx_.clear();
    txToRx_.clear();
    for (const auto &e : filters_) {
        if (e.type == FLOW_CONTROL_FILTER) {
            rxToTx_[e.pattern] = e.flowTx;
            txToRx_[e.flowTx] = e.pattern;
        }
    }
    if (!linkLost_.load()) {
        setNetworking(false);
        sendDviBytes(filterFrame(removed.slot, 0, 0x7FFu, removed.extended, false));
        sleepMsSimple(10);
        if (!filters_.empty()) setNetworking(true);
    }
    return STATUS_NOERROR;
}

long ObdxDviJ2534::PassThruWriteMsgs(unsigned long /*ChannelID*/, const PASSTHRU_MSG *pMsg,
                                     unsigned long *pNumMsgs, unsigned long Timeout) {
    if (!channelOpen_.load() || linkLost_.load()) return ERR_DEVICE_NOT_CONNECTED;
    if (!pMsg || !pNumMsgs) return ERR_NULL_PARAMETER;

    std::lock_guard<std::mutex> txLock(txIsoTpMutex_);
    if (!setNetworking(true)) {
        *pNumMsgs = 0;
        setError("Failed to enable OBDX CAN networking before transmit.");
        return ERR_FAILED;
    }

    const unsigned long requested = *pNumMsgs;
    unsigned long sent = 0;

    for (unsigned long i = 0; i < requested; ++i) {
        const PASSTHRU_MSG &m = pMsg[i];
        if (m.DataSize < 5) {
            *pNumMsgs = sent;
            setError("CAN/ISO15765 frame shorter than 5 bytes.");
            return ERR_INVALID_MSG;
        }
        const std::uint32_t txId = readBe32(m.Data);
        const std::uint8_t *payload = m.Data + 4;
        const std::size_t payloadLen = static_cast<std::size_t>(m.DataSize - 4);
        const bool extended = ((m.TxFlags & CAN_29BIT_ID) != 0) || (txId > 0x7FFu);

        if (protocol_ == CAN) {
            if (payloadLen > 8) {
                *pNumMsgs = sent;
                setError("Raw CAN payload exceeds 8 bytes.");
                return ERR_INVALID_MSG;
            }
            if (!sendDviBytes(sendCan(txId, payload, payloadLen))) {
                *pNumMsgs = sent;
                setError("Failed to send raw CAN frame via OBDX DVI.");
                return ERR_FAILED;
            }
            ++sent;
            continue;
        }

        // ISO15765: run our own ISO-TP sender directly over raw DVI CAN frames.
        std::uint32_t rxId = txId + 8u; // standard OBD fallback if no explicit flow filter matched
        {
            std::lock_guard<std::mutex> fl(filterMutex_);
            auto it = txToRx_.find(txId);
            if (it != txToRx_.end()) rxId = it->second;
        }
        // Always pad ISO15765 CAN frames to 8 bytes (matches RayTuned & covers periodic TesterPresent).
        const bool pad = true;
        const unsigned long fcTimeout = (Timeout > 0UL) ? Timeout : 1000UL;

        IsoTpLink link;
        link.sendFrame = [this](const CanFrame &f) {
            return sendDviBytes(sendCan(f));
        };
        link.recvFrame = [this](unsigned long t, const std::function<bool(const CanFrame &)> &acc, bool &err) {
            return popMatchingFrame(t, acc, err, nullptr);
        };
        link.sleepMs = &ObdxDviJ2534::sleepHighRes;

        std::string errText;
        const auto st = sendIsoTp(link, txId, rxId, payload, payloadLen, fcTimeout, pad, extended, errText);
        if (st != IsoTpStatus::Ok) {
            *pNumMsgs = sent;
            setError(errText);
            if (st == IsoTpStatus::Timeout) return ERR_NO_FLOW_CONTROL;
            if (st == IsoTpStatus::TransportError) return ERR_DEVICE_NOT_CONNECTED;
            return ERR_FAILED;
        }
        ++sent;
    }

    *pNumMsgs = sent;
    return STATUS_NOERROR;
}

long ObdxDviJ2534::PassThruReadMsgs(unsigned long /*ChannelID*/, PASSTHRU_MSG *pMsg,
                                    unsigned long *pNumMsgs, unsigned long Timeout,
                                    j2534_bridge::IdleCallback idle) {
    if (!channelOpen_.load() || linkLost_.load()) {
        if (pNumMsgs) *pNumMsgs = 0;
        return ERR_DEVICE_NOT_CONNECTED;
    }
    if (!pMsg || !pNumMsgs) return ERR_NULL_PARAMETER;
    if (*pNumMsgs == 0) return STATUS_NOERROR;

    const unsigned long maxMsgs = *pNumMsgs;
    unsigned long received = 0;

    if (protocol_ == CAN) {
        for (unsigned long i = 0; i < maxMsgs; ++i) {
            bool transportErr = false;
            const unsigned long waitMs = (i == 0) ? Timeout : 0UL;
            const auto frame = popMatchingFrame(
                waitMs,
                [](const CanFrame &) { return true; },
                transportErr,
                idle);
            if (transportErr) {
                *pNumMsgs = received;
                return ERR_DEVICE_NOT_CONNECTED;
            }
            if (!frame.has_value()) break;
            PASSTHRU_MSG &out = pMsg[received];
            std::memset(&out, 0, sizeof(out));
            out.ProtocolID = CAN;
            out.RxStatus = frame->extended ? CAN_29BIT_ID : 0;
            writeBe32(out.Data, frame->id);
            const std::size_t n = std::min<std::size_t>(frame->data.size(), 8u);
            if (n > 0) std::memcpy(out.Data + 4, frame->data.data(), n);
            out.DataSize = static_cast<unsigned long>(4u + n);
            ++received;
        }
        *pNumMsgs = received;
        return received > 0 ? STATUS_NOERROR : (Timeout == 0 ? ERR_BUFFER_EMPTY : ERR_TIMEOUT);
    }

    // ISO15765: reassemble complete ISO-TP message directly.
    IsoTpLink link;
    link.sendFrame = [this](const CanFrame &f) {
        return sendDviBytes(sendCan(f));
    };
    link.recvFrame = [this, idle](unsigned long t, const std::function<bool(const CanFrame &)> &acc, bool &err) {
        // When receiving a First/Single Frame, purge any stale earlier frames on the same CAN ID.
        const bool isInitial = (idle != nullptr) || (t == 0);
        return popMatchingFrame(t, acc, err, idle, isInitial);
    };
    link.sleepMs = &ObdxDviJ2534::sleepHighRes;

    auto lookupFlowTx = [this](std::uint32_t rxId) -> std::optional<std::uint32_t> {
        std::lock_guard<std::mutex> fl(filterMutex_);
        auto it = rxToTx_.find(rxId);
        if (it != rxToTx_.end()) return it->second;
        return std::nullopt;
    };

    const unsigned long cfTimeout = (Timeout > 0UL) ? std::max<unsigned long>(Timeout, 250UL) : 250UL;
    const unsigned long overallTimeout = (Timeout > 0UL) ? std::max<unsigned long>(Timeout, 1500UL) : 1500UL;
    std::uint32_t rxId = 0;
    std::vector<std::uint8_t> payload;
    std::string errText;
    const auto st = recvIsoTp(link, lookupFlowTx, Timeout, cfTimeout, true, rxId, payload, errText, overallTimeout);
    if (st == IsoTpStatus::Timeout) {
        *pNumMsgs = 0;
        if (!errText.empty()) setError(errText);
        return Timeout == 0 ? ERR_BUFFER_EMPTY : ERR_TIMEOUT;
    }
    if (st != IsoTpStatus::Ok) {
        *pNumMsgs = 0;
        setError(errText);
        return (st == IsoTpStatus::TransportError) ? ERR_DEVICE_NOT_CONNECTED : ERR_FAILED;
    }

    if (4u + payload.size() > sizeof(pMsg[0].Data)) {
        *pNumMsgs = 0;
        setError("ISO-TP response exceeds PASSTHRU_MSG buffer.");
        return ERR_FAILED;
    }

    PASSTHRU_MSG &out = pMsg[0];
    std::memset(&out, 0, sizeof(out));
    out.ProtocolID = ISO15765;
    out.RxStatus = (rxId > 0x7FFu) ? CAN_29BIT_ID : 0;
    writeBe32(out.Data, rxId);
    std::memcpy(out.Data + 4, payload.data(), payload.size());
    out.DataSize = static_cast<unsigned long>(4u + payload.size());
    *pNumMsgs = 1;
    return STATUS_NOERROR;
}

long ObdxDviJ2534::PassThruStartPeriodicMsg(unsigned long /*ChannelID*/, const PASSTHRU_MSG *pMsg,
                                            unsigned long *pMsgID, unsigned long TimeInterval) {
    if (!channelOpen_.load()) return ERR_INVALID_CHANNEL_ID;
    if (!pMsg || !pMsgID) return ERR_NULL_PARAMETER;
    if (TimeInterval < 5) TimeInterval = 5;

    PeriodicEntry entry;
    entry.msgId = nextPeriodicId_++;
    entry.msg = *pMsg;
    entry.intervalMs = TimeInterval;
    entry.nextDue = std::chrono::steady_clock::now();

    {
        std::lock_guard<std::mutex> lock(periodicMutex_);
        periodicMsgs_.push_back(entry);
        if (!periodicRunning_.load()) {
            periodicRunning_.store(true);
            periodicThread_ = std::thread(&ObdxDviJ2534::periodicLoop, this);
        }
    }
    periodicCv_.notify_all();
    *pMsgID = entry.msgId;
    return STATUS_NOERROR;
}

long ObdxDviJ2534::PassThruStopPeriodicMsg(unsigned long /*ChannelID*/, unsigned long MsgID) {
    std::unique_lock<std::mutex> lock(periodicMutex_);
    auto it = std::find_if(periodicMsgs_.begin(), periodicMsgs_.end(),
                           [MsgID](const PeriodicEntry &e) { return e.msgId == MsgID; });
    if (it == periodicMsgs_.end()) return ERR_INVALID_MSG_ID;
    periodicMsgs_.erase(it);
    periodicCv_.wait(lock, [&]() { return inFlightPeriodicId_ != MsgID; });
    return STATUS_NOERROR;
}

long ObdxDviJ2534::PassThruSetProgrammingVoltage(unsigned long /*DeviceID*/, unsigned long /*Pin*/, unsigned long /*Voltage*/) {
    setError("OBDX Pro VX does not support J1962 programming voltage.");
    return ERR_NOT_SUPPORTED;
}

long ObdxDviJ2534::PassThruReadVersion(char *pApiVersion, char *pDllVersion,
                                       char *pFirmwareVersion, unsigned long /*DeviceID*/) {
    if (pApiVersion) { std::strncpy(pApiVersion, "04.04", 79); pApiVersion[79] = '\0'; }
    if (pDllVersion) { std::strncpy(pDllVersion, "FastECU Native OBDX DVI", 79); pDllVersion[79] = '\0'; }
    if (pFirmwareVersion) {
        std::lock_guard<std::mutex> lock(errorMutex_);
        const std::string fw = firmwareInfo_.empty() ? std::string("OBDX Pro VX DVI") : firmwareInfo_;
        std::strncpy(pFirmwareVersion, fw.c_str(), 79);
        pFirmwareVersion[79] = '\0';
    }
    return STATUS_NOERROR;
}

long ObdxDviJ2534::PassThruGetLastError(char *pErrorDescription) {
    if (!pErrorDescription) return ERR_NULL_PARAMETER;
    const std::string err = lastError();
    std::strncpy(pErrorDescription, err.c_str(), 79);
    pErrorDescription[79] = '\0';
    return STATUS_NOERROR;
}

long ObdxDviJ2534::PassThruIoctl(unsigned long /*ChannelID*/, unsigned long IoctlID,
                                 const void *pInput, void *pOutput) {
    if (!deviceOpen_.load() || linkLost_.load()) return ERR_DEVICE_NOT_CONNECTED;
    switch (IoctlID) {
        case CLEAR_RX_BUFFER: {
            std::lock_guard<std::mutex> lock(rxMutex_);
            rxQueue_.clear();
            return STATUS_NOERROR;
        }
        case CLEAR_TX_BUFFER:
            return STATUS_NOERROR;
        case CLEAR_MSG_FILTERS: {
            std::lock_guard<std::mutex> fl(filterMutex_);
            return clearAllFiltersLocked() ? STATUS_NOERROR : ERR_FAILED;
        }
        case CLEAR_PERIODIC_MSGS: {
            std::lock_guard<std::mutex> lock(periodicMutex_);
            periodicMsgs_.clear();
            return STATUS_NOERROR;
        }
        case SET_CONFIG: {
            if (!pInput) return ERR_NULL_PARAMETER;
            const auto *list = static_cast<const SCONFIG_LIST *>(pInput);
            for (unsigned long i = 0; i < list->NumOfParams; ++i) {
                if (list->ConfigPtr[i].Parameter == DATA_RATE) {
                    const auto code = canSpeedCode(static_cast<std::uint32_t>(list->ConfigPtr[i].Value));
                    if (!code.has_value()) return ERR_INVALID_BAUDRATE;
                    bool wasNet = false;
                    {
                        std::lock_guard<std::mutex> nl(netMutex_);
                        wasNet = networkingEnabled_;
                    }
                    setNetworking(false);
                    const bool ok = sendDviChecked(kCmdConfig, {0x15u, *code}, 150, false);
                    if (wasNet) setNetworking(true);
                    if (!ok) return ERR_FAILED;
                }
            }
            return STATUS_NOERROR;
        }
        case GET_CONFIG: {
            if (!pInput) return ERR_NULL_PARAMETER;
            auto *list = const_cast<SCONFIG_LIST *>(static_cast<const SCONFIG_LIST *>(pInput));
            if (!list->ConfigPtr && list->NumOfParams > 0) return ERR_NULL_PARAMETER;
            for (unsigned long i = 0; i < list->NumOfParams; ++i) {
                if (list->ConfigPtr[i].Parameter == DATA_RATE) {
                    list->ConfigPtr[i].Value = baudrate_;
                } else if (list->ConfigPtr[i].Parameter == LOOPBACK) {
                    list->ConfigPtr[i].Value = 0;
                } else {
                    setError("Unsupported GET_CONFIG parameter for OBDX Pro VX Native DVI.");
                    return ERR_NOT_SUPPORTED;
                }
            }
            return STATUS_NOERROR;
        }
        case READ_VBATT:
            if (pOutput) *static_cast<unsigned long *>(pOutput) = 0;
            return ERR_NOT_SUPPORTED;
        default:
            setError("Unsupported IOCTL ID for OBDX Pro VX Native DVI.");
            return ERR_INVALID_IOCTL_ID;
    }
}

} // namespace obdx_dvi

#endif // _WIN32
