#ifndef SERIAL_PORT_ACTIONS_H
#define SERIAL_PORT_ACTIONS_H

#include <QObject>
#include <QLabel>
#include "serial_port_actions_direct.h"
#include <QtRemoteObjects/qremoteobjectnode.h>

#include "websocketiodevice.h"

//Forward declaration
class SerialPortActionsRemoteReplica;

class SerialPortActions : public QObject
{
    Q_OBJECT

signals:
    void stateChanged(QRemoteObjectReplica::State state, QRemoteObjectReplica::State oldState);
    void LOG_E(QString message, bool timestamp, bool linefeed);
    void LOG_W(QString message, bool timestamp, bool linefeed);
    void LOG_I(QString message, bool timestamp, bool linefeed);
    void LOG_D(QString message, bool timestamp, bool linefeed);

public:
    // LEC line state for set_lec_lines(): the pin left open (J2534 VOLTAGE_OFF), as in a car. Plain serial cables have no open state and
    // drive the line to its disabled level instead; so does an older remote client. The enabled / disabled states stay the per-cable values.
    static constexpr int lecLineOpen = SerialPortActionsDirect::lecLineOpen;

    explicit SerialPortActions(QString peerAddress="",
                               QString password="",
                               QWebSocket *web_socket=nullptr,
                               QObject *parent=nullptr);
    ~SerialPortActions();

    bool isDirectConnection(void);
    bool stopSsmStream(bool &lost)
    {
        return isDirectConnection() && serial_direct && serial_direct->stopSsmStream(lost);
    }
    bool hasJ2534Route(const QString &port)
    {
        return isDirectConnection() && serial_direct && serial_direct->hasJ2534Route(port);
    }
    bool responsive_j2534_wait_enabled();

    // Only the owning diagnostic dialog opts in; restore the previous policy
    // even on early return. Remote and Linux transports retain their behavior.
    class ResponsiveJ2534Wait
    {
    public:
        explicit ResponsiveJ2534Wait(SerialPortActions &owner)
            : owner(owner), previous(owner.set_responsive_j2534_reads(true)) {}
        ~ResponsiveJ2534Wait() { owner.set_responsive_j2534_reads(previous); }
        ResponsiveJ2534Wait(const ResponsiveJ2534Wait &) = delete;
        ResponsiveJ2534Wait &operator=(const ResponsiveJ2534Wait &) = delete;
    private:
        SerialPortActions &owner;
        const bool previous;
    };

    // A protocol with a request-scoped reply state machine must see NRC 78.
    // Leave the default upstream ISO15765 policy untouched for other owners.
    class RawIso15765Replies
    {
    public:
        explicit RawIso15765Replies(SerialPortActions &owner)
            : owner(owner), previous(owner.set_raw_iso15765_replies(true)) {}
        ~RawIso15765Replies() { owner.set_raw_iso15765_replies(previous); }
        RawIso15765Replies(const RawIso15765Replies &) = delete;
        RawIso15765Replies &operator=(const RawIso15765Replies &) = delete;
    private:
        SerialPortActions &owner;
        const bool previous;
    };

    bool get_serialPortAvailable();
    bool set_serialPortAvailable(bool value);
    bool get_setRequestToSend();
    bool set_setRequestToSend(bool value);
    bool get_setDataTerminalReady();
    bool set_setDataTerminalReady(bool value);

    bool get_add_ssm_header();
    bool set_add_ssm_header(bool value);
    bool get_add_iso9141_header();
    bool set_add_iso9141_header(bool value);
    bool get_add_iso14230_header();
    bool set_add_iso14230_header(bool value);
    bool get_is_iso14230_connection();
    bool set_is_iso14230_connection(bool value);
    bool get_is_can_connection();
    bool set_is_can_connection(bool value);
    bool get_is_iso15765_connection();
    bool set_is_iso15765_connection(bool value);
    bool get_is_29_bit_id();
    bool set_is_29_bit_id(bool value);

    bool get_use_openport2_adapter();
    bool set_use_openport2_adapter(bool value);

    int  get_requestToSendEnabled();
    bool set_requestToSendEnabled(int value);
    int  get_requestToSendDisabled();
    bool set_requestToSendDisabled(int value);
    int  get_dataTerminalEnabled();
    bool set_dataTerminalEnabled(int value);
    int  get_dataTerminalDisabled();
    bool set_dataTerminalDisabled(int value);

    bool get_is_comm_busy();
    void set_comm_busy(bool value);
    bool get_read_vbatt();
    void set_read_vbatt(bool value);

    uint8_t get_kline_startbyte();
    bool    set_kline_startbyte(uint8_t value);
    uint8_t get_kline_tester_id();
    bool    set_kline_tester_id(uint8_t value);
    uint8_t get_kline_target_id();
    bool    set_kline_target_id(uint8_t value);

    QByteArray get_ssm_receive_header_start();
    bool       set_ssm_receive_header_start(QByteArray value);

    QStringList get_serial_port_list();
    bool        set_serial_port_list(QStringList value);
    QString get_openedSerialPort();
    bool    set_openedSerialPort(QString value);
    QString get_subaru_02_16bit_bootloader_baudrate();
    bool    set_subaru_02_16bit_bootloader_baudrate(QString value);
    QString get_subaru_04_16bit_bootloader_baudrate();
    bool    set_subaru_04_16bit_bootloader_baudrate(QString value);
    QString get_subaru_02_32bit_bootloader_baudrate();
    bool    set_subaru_02_32bit_bootloader_baudrate(QString value);
    QString get_subaru_04_32bit_bootloader_baudrate();
    bool    set_subaru_04_32bit_bootloader_baudrate(QString value);
    QString get_subaru_05_32bit_bootloader_baudrate();
    bool    set_subaru_05_32bit_bootloader_baudrate(QString value);

    QString get_subaru_02_16bit_kernel_baudrate();
    bool    set_subaru_02_16bit_kernel_baudrate(QString value);
    QString get_subaru_04_16bit_kernel_baudrate();
    bool    set_subaru_04_16bit_kernel_baudrate(QString value);
    QString get_subaru_02_32bit_kernel_baudrate();
    bool    set_subaru_02_32bit_kernel_baudrate(QString value);
    QString get_subaru_04_32bit_kernel_baudrate();
    bool    set_subaru_04_32bit_kernel_baudrate(QString value);
    QString get_subaru_05_32bit_kernel_baudrate();
    bool    set_subaru_05_32bit_kernel_baudrate(QString value);

    QString get_can_speed();
    bool    set_can_speed(QString value);

    uint8_t get_serial_port_parity();
    bool    set_serial_port_parity(uint8_t parity);
    QString get_serial_port_baudrate();
    bool    set_serial_port_baudrate(QString value);
    QString get_serial_port_linux();
    bool    set_serial_port_linux(QString value);
    QString get_serial_port_windows();
    bool    set_serial_port_windows(QString value);
    QString get_serial_port();
    bool    set_serial_port(QString value);
    QString get_serial_port_prefix();
    bool    set_serial_port_prefix(QString value);
    QString get_serial_port_prefix_linux();
    bool    set_serial_port_prefix_linux(QString value);
    QString get_serial_port_prefix_win();
    bool    set_serial_port_prefix_win(QString value);

    uint32_t get_can_source_address();
    bool     set_can_source_address(uint32_t value);
    uint32_t get_can_destination_address();
    bool     set_can_destination_address(uint32_t value);
    uint32_t get_iso15765_source_address();
    bool     set_iso15765_source_address(uint32_t value);
    uint32_t get_iso15765_destination_address();
    bool     set_iso15765_destination_address(uint32_t value);
    // false when the adapter refused the last J2534 send (direct connection only; a remote connection cannot tell and says true)
    bool     last_write_ok();
    QString  last_write_error();

    bool     set_kline_timings(uint32_t parameter, int value);

    int set_j2534_ioctl(uint32_t parameter, int value);

    bool is_serial_port_open(void);
    int change_port_speed(QString portSpeed);
    QByteArray five_baud_init(QByteArray output);
    int fast_init(QByteArray output);
    int set_lec_lines(int lec1, int lec2);
    int pulse_lec_1_line(int timeout);
    int pulse_lec_2_line(int timeout);
    bool get_is_tx_done();

    bool reset_connection(void);

    QByteArray read_serial_obd_data(uint16_t timeout);
    QByteArray read_serial_data(uint16_t timeout);
    bool last_receive_failed();
    QByteArray write_serial_data(QByteArray output);
    QByteArray write_serial_data_echo_check(QByteArray output);

    // Checked local acquisition/release. QtRO lacks an ownership contract.
    bool open_serial_port_checked(QString &error);
    bool release_serial_port_checked();
    // Checked direct-transport I/O of already framed bytes; no implicit logging or battery poll.
    bool add_iso15765_filter_checked(uint32_t tx, uint32_t rx);
    bool write_serial_frame_checked(const QByteArray &frame);
    bool read_serial_frame_checked(uint16_t timeout, QByteArray &frame);

    // Terminal compatibility scope: local checked operations are unchanged.
    // Remote mode requires an operator-reserved adapter; it is NOT a server lease.
    class TerminalTransportScope
    {
    public:
        explicit TerminalTransportScope(SerialPortActions &owner)
            : owner(owner), started(owner.begin_terminal_transport()) {}
        ~TerminalTransportScope() { if (started) owner.end_terminal_transport(); }
        TerminalTransportScope(const TerminalTransportScope &) = delete;
        TerminalTransportScope &operator=(const TerminalTransportScope &) = delete;
        bool available() const { return started; }
    private:
        SerialPortActions &owner;
        const bool started;
    };
    bool terminal_transport_valid();
    void invalidate_terminal_transport();
    bool terminal_can_configure();
    bool release_terminal_handover();
    bool open_terminal_port(QString &error);
    bool release_terminal_port();
    bool terminal_port_open();
    bool write_terminal_frame(const QByteArray &frame);
    bool read_terminal_frame(uint16_t timeout, QByteArray &frame);

    int clear_rx_buffer(void);
    int clear_tx_buffer(void);

    int send_periodic_j2534_data(QByteArray output, int timeout);
    int stop_periodic_j2534_data(void);

    QStringList check_serial_ports(void);
    QString open_serial_port(void);

    QString parse_message_to_hex(QByteArray received);

    unsigned long read_vbatt();

public slots:
    void websocket_connected(void);
    void waitForSource(void);

private:
    SerialPortActionsDirect        *serial_direct;
    SerialPortActionsRemoteReplica *serial_remote;
    QString peerAddress;
    QString password;

    const QString autodiscoveryMessage = "FastECU_PTP_Autodiscovery";
    const QString remoteObjectName = "FastECU";
    const QString wssPath = "/" + remoteObjectName;
    const QString webSocketPasswordHeader = "fastecu-basic-password";
    const int heartbeatInterval; //Inited in constructor initializer list
    QWebSocket *webSocket;
    WebSocketIoDevice *socket;
    QRemoteObjectNode node;
    void startRemote(void);
    void startOverNetwok(void);
    void startLocal(void);
    void sendAutoDiscoveryMessage();
    void delay(int timeout);

    bool set_responsive_j2534_reads(bool enabled);
    bool set_raw_iso15765_replies(bool enabled);
    QAtomicInteger<bool> is_read_vbatt = false;
    QAtomicInteger<bool> is_comm_busy = false;
    // Same-thread reentrancy guard for checked operations, not a global session lease.
    bool checked_operation_active = false;
    bool begin_terminal_transport();
    void end_terminal_transport();
    bool terminal_remote_active = false;
    bool terminal_remote_fault = false;
    bool terminal_remote_rpc_busy = false;
    bool terminal_remote_opened = false;
    template<typename Call>
    auto remote_rpc(Call call) -> decltype(call().returnValue());
    unsigned long vBatt = 0;

private slots:
    void serialRemoteStateChanged(QRemoteObjectReplica::State state, QRemoteObjectReplica::State oldState);

};

#endif // SERIAL_PORT_ACTIONS_H
