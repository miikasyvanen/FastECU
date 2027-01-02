#ifndef FASTECU_OBDX_DVI_J2534_WIN_H
#define FASTECU_OBDX_DVI_J2534_WIN_H

#if defined(_WIN32) || defined(WIN32) || defined(_WIN64) || defined(WIN64)

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "J2534_tactrix_win.h"
#include "j2534_bridge/j2534_bridge_client.h"
#include "obdx_dvi_core.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace obdx_dvi {

// Native Win32 USB CDC serial backend driving an OBDX Pro VX in DVI binary mode,
// exposing FastECU's J2534 PassThru methods directly with no vendor DLL or 32-bit bridge.
class ObdxDviJ2534 {
public:
    explicit ObdxDviJ2534(const std::string &portName);
    ~ObdxDviJ2534();

    ObdxDviJ2534(const ObdxDviJ2534 &) = delete;
    ObdxDviJ2534 &operator=(const ObdxDviJ2534 &) = delete;

    bool isOpen() const { return deviceOpen_.load() && !linkLost_.load(); }
    bool supportsLowLatencyPolling() const { return true; }
    std::string lastError() const;

    long PassThruOpen(const void *pName, unsigned long *pDeviceID);
    long PassThruClose(unsigned long DeviceID);
    long PassThruConnect(unsigned long DeviceID, unsigned long ProtocolID,
                         unsigned long Flags, unsigned long Baudrate, unsigned long *pChannelID);
    long PassThruDisconnect(unsigned long ChannelID);
    long PassThruReadMsgs(unsigned long ChannelID, PASSTHRU_MSG *pMsg, unsigned long *pNumMsgs,
                          unsigned long Timeout, j2534_bridge::IdleCallback idle = nullptr);
    long PassThruWriteMsgs(unsigned long ChannelID, const PASSTHRU_MSG *pMsg,
                           unsigned long *pNumMsgs, unsigned long Timeout);
    long PassThruStartPeriodicMsg(unsigned long ChannelID, const PASSTHRU_MSG *pMsg,
                                  unsigned long *pMsgID, unsigned long TimeInterval);
    long PassThruStopPeriodicMsg(unsigned long ChannelID, unsigned long MsgID);
    long PassThruStartMsgFilter(unsigned long ChannelID, unsigned long FilterType,
                                const PASSTHRU_MSG *pMaskMsg, const PASSTHRU_MSG *pPatternMsg,
                                const PASSTHRU_MSG *pFlowControlMsg, unsigned long *pMsgID);
    long PassThruStopMsgFilter(unsigned long ChannelID, unsigned long MsgID);
    long PassThruSetProgrammingVoltage(unsigned long DeviceID, unsigned long Pin, unsigned long Voltage);
    long PassThruReadVersion(char *pApiVersion, char *pDllVersion,
                             char *pFirmwareVersion, unsigned long DeviceID);
    long PassThruGetLastError(char *pErrorDescription);
    long PassThruIoctl(unsigned long ChannelID, unsigned long IoctlID,
                       const void *pInput, void *pOutput);

private:
    struct FilterEntry {
        unsigned long filterId = 0;
        std::uint8_t slot = 0;
        unsigned long type = 0;
        std::uint32_t mask = 0;
        std::uint32_t pattern = 0;
        std::uint32_t flowTx = 0;
        bool extended = false;
    };

    struct PeriodicEntry {
        unsigned long msgId = 0;
        PASSTHRU_MSG msg = {};
        unsigned long intervalMs = 0;
        std::chrono::steady_clock::time_point nextDue;
    };

    void setError(const std::string &msg);
    bool writeRaw(const std::uint8_t *data, std::size_t len);
    bool writeAscii(const char *text);
    bool sendDvi(std::uint8_t cmd, std::initializer_list<std::uint8_t> data);
    bool sendDviBytes(const std::vector<std::uint8_t> &frame);
    bool sendDviChecked(std::uint8_t cmd, std::initializer_list<std::uint8_t> data,
                        unsigned long timeoutMs = 150, bool requireAck = false);
    bool sendDviBytesChecked(const std::vector<std::uint8_t> &frame, std::uint8_t cmd,
                             unsigned long timeoutMs = 150, bool requireAck = false);
    bool setNetworking(bool enabled);
    bool clearAllFiltersLocked();
    void stopReader();
    void stopPeriodicThread();
    void readerLoop();
    void periodicLoop();
    void onDviFrame(const DviFrame &frame);
    bool frameMatchesFiltersLocked(const CanFrame &frame) const;

    std::optional<CanFrame> popMatchingFrame(unsigned long timeoutMs,
                                             const std::function<bool(const CanFrame &)> &accept,
                                             bool &transportError,
                                             j2534_bridge::IdleCallback idle,
                                             bool discardOlderSameId = false);
    static void sleepHighRes(unsigned ms);
    static std::uint32_t readBe32(const unsigned char *p);
    static void writeBe32(unsigned char *p, std::uint32_t v);

    std::string portName_;
    HANDLE hPort_ = INVALID_HANDLE_VALUE;
    HANDLE hReadEvent_ = nullptr;
    HANDLE hWriteEvent_ = nullptr;

    std::atomic<bool> deviceOpen_{false};
    std::atomic<bool> channelOpen_{false};
    std::atomic<bool> running_{false};
    std::atomic<bool> sawInfoReply_{false};
    std::atomic<bool> linkLost_{false};
    std::mutex netMutex_;
    bool networkingEnabled_ = false;
    unsigned long protocol_ = 0;
    unsigned long flags_ = 0;
    unsigned long baudrate_ = 500000;
    unsigned long nextFilterId_ = 1;
    unsigned long nextPeriodicId_ = 1;

    std::thread readerThread_;
    std::mutex writeMutex_;
    std::mutex txIsoTpMutex_;

    mutable std::mutex errorMutex_;
    std::string lastError_;
    std::string firmwareInfo_;

    std::mutex rxMutex_;
    std::condition_variable rxCv_;
    std::deque<CanFrame> rxQueue_;
    std::uint64_t nextRxSeq_ = 1;
    Parser parser_;

    std::mutex dviReplyMutex_;
    std::condition_variable dviReplyCv_;
    std::deque<DviFrame> dviReplyQueue_;

    mutable std::mutex filterMutex_;
    std::vector<FilterEntry> filters_;
    std::map<std::uint32_t, std::uint32_t> rxToTx_;
    std::map<std::uint32_t, std::uint32_t> txToRx_;

    std::mutex periodicMutex_;
    std::condition_variable periodicCv_;
    std::atomic<bool> periodicRunning_{false};
    std::thread periodicThread_;
    std::vector<PeriodicEntry> periodicMsgs_;
    unsigned long inFlightPeriodicId_ = 0;
};

} // namespace obdx_dvi

#endif // _WIN32
#endif // FASTECU_OBDX_DVI_J2534_WIN_H
