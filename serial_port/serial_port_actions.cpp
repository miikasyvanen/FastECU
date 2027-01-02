#include "serial_port_actions.h"
#include <QScopedValueRollback>
#include "qdialog.h"
#include "qtrohelper.hpp"
#include "rep_serial_port_actions_replica.h"

// Preserve the legacy RPC behavior outside an explicitly authorized Terminal
// scope. Within it, do not send new requests after a failed/ambiguous call or
// after the replica has lost its source. A reply is not a driver status.
template<typename Call>
auto SerialPortActions::remote_rpc(Call call) -> decltype(call().returnValue())
{
    using Result = decltype(call().returnValue());
    if (!terminal_remote_active)
        return qtrohelper::slot_sync(call());
    if (!terminal_transport_valid() || terminal_remote_rpc_busy)
    {
        terminal_remote_fault = true;
        return Result{};
    }
    QScopedValueRollback<bool> operating(terminal_remote_rpc_busy, true);
    auto reply = call();
    if (!reply.waitForFinished(10000) || reply.error() != QRemoteObjectPendingCall::NoError ||
        !terminal_transport_valid())
    {
        terminal_remote_fault = true;
        return Result{};
    }
    return reply.returnValue();
}

bool SerialPortActions::begin_terminal_transport()
{
    if (isDirectConnection()) return true;
    if (terminal_remote_active || terminal_remote_fault || !serial_remote ||
        serial_remote->state() != QRemoteObjectReplica::Valid)
        return false;
    terminal_remote_active = true;
    terminal_remote_opened = false;
    return true;
}

void SerialPortActions::end_terminal_transport()
{
    if (isDirectConnection()) return;
    if (terminal_remote_opened || terminal_remote_fault)
    {
        terminal_remote_fault = true;
        emit LOG_W(tr("Remote Terminal state is uncertain. Check the adapter at the remote endpoint before restarting FastECU. No automatic reset or retry was sent."), true, true);
    }
    terminal_remote_active = false;
}

bool SerialPortActions::terminal_transport_valid()
{
    return isDirectConnection() || (terminal_remote_active && !terminal_remote_fault &&
        serial_remote && serial_remote->state() == QRemoteObjectReplica::Valid);
}

void SerialPortActions::invalidate_terminal_transport()
{
    if (terminal_remote_active) terminal_remote_fault = true;
}

bool SerialPortActions::terminal_can_configure()
{
    if (isDirectConnection()) return true;
    return terminal_transport_valid() && !terminal_remote_opened &&
        !is_serial_port_open() && terminal_transport_valid();
}

// Called only after the user explicitly confirms that the remote adapter and
// its current connection are reserved for this FastECU instance.
bool SerialPortActions::release_terminal_handover()
{
    if (isDirectConnection()) return release_serial_port_checked();
    if (!terminal_transport_valid() || terminal_remote_opened) return false;
    const bool opened = is_serial_port_open();
    if (!terminal_transport_valid()) return false;
    if (!opened) return true;
    if (!reset_connection() || !terminal_transport_valid() ||
        is_serial_port_open() || !terminal_transport_valid())
    {
        terminal_remote_fault = true;
        return false;
    }
    return true;
}

bool SerialPortActions::open_terminal_port(QString &error)
{
    if (isDirectConnection()) return open_serial_port_checked(error);
    error.clear();
    if (!terminal_can_configure())
    {
        error = tr("Remote interface is active or unavailable. No acquisition was attempted.");
        return false;
    }
    const QString port = open_serial_port();
    const bool opened = terminal_transport_valid() && is_serial_port_open();
    if (!terminal_transport_valid() || port.isEmpty() || !opened)
    {
        if (!terminal_transport_valid() || !port.isEmpty() || opened)
            terminal_remote_fault = true;
        error = tr("Remote open failed or could not be verified. No automatic reset or retry.");
        return false;
    }
    terminal_remote_opened = true;
    return true;
}

bool SerialPortActions::terminal_port_open()
{
    if (isDirectConnection()) return is_serial_port_open();
    return terminal_remote_opened && terminal_transport_valid() &&
        is_serial_port_open() && terminal_transport_valid();
}

bool SerialPortActions::release_terminal_port()
{
    if (isDirectConnection()) return release_serial_port_checked();
    if (!terminal_transport_valid()) return false;
    if (!terminal_remote_opened) return true;
    const bool opened = is_serial_port_open();
    if (!terminal_transport_valid()) return false;
    if (opened && (!reset_connection() || !terminal_transport_valid() ||
                   is_serial_port_open() || !terminal_transport_valid()))
    {
        terminal_remote_fault = true;
        return false;
    }
    terminal_remote_opened = false;
    return true;
}

bool SerialPortActions::write_terminal_frame(const QByteArray &frame)
{
    if (isDirectConnection()) return write_serial_frame_checked(frame);
    if (frame.isEmpty() || !terminal_port_open()) return false;
    // Legacy remote API has no reliable per-frame driver result. A successful
    // RPC and open port only permit waiting for a diagnostic reply.
    write_serial_data_echo_check(frame);
    set_comm_busy(false);
    return terminal_port_open();
}

bool SerialPortActions::read_terminal_frame(uint16_t timeout, QByteArray &frame)
{
    if (isDirectConnection()) return read_serial_frame_checked(timeout, frame);
    frame.clear();
    if (!terminal_port_open()) return false;
    const QByteArray received = read_serial_data(timeout);
    if (!terminal_port_open()) return false;
    frame = received;
    return true;
}

SerialPortActions::SerialPortActions(QString peerAddress,
                                     QString password,
                                     QWebSocket *web_socket,
                                     QObject *parent)
    : QObject{parent}
    , serial_direct(nullptr)
    , serial_remote(nullptr)
    , peerAddress(peerAddress)
    , password(password)
    , heartbeatInterval(0)
    , webSocket(web_socket == nullptr ?
                    new QWebSocket("",QWebSocketProtocol::VersionLatest,this)
                    :
                    web_socket)
    , socket(new WebSocketIoDevice(webSocket, webSocket))
{

    if (isDirectConnection())
    {
        serial_direct = new SerialPortActionsDirect(this);
        connect(serial_direct, SIGNAL(LOG_E(QString,bool,bool)), this, SIGNAL(LOG_E(QString,bool,bool)));
        connect(serial_direct, SIGNAL(LOG_W(QString,bool,bool)), this, SIGNAL(LOG_W(QString,bool,bool)));
        connect(serial_direct, SIGNAL(LOG_I(QString,bool,bool)), this, SIGNAL(LOG_I(QString,bool,bool)));
        connect(serial_direct, SIGNAL(LOG_D(QString,bool,bool)), this, SIGNAL(LOG_D(QString,bool,bool)));
    }
    else
        startRemote();

}

SerialPortActions::~SerialPortActions()
{
    delete serial_direct;
    delete serial_remote;
}

void SerialPortActions::startRemote(void)
{
    if (peerAddress.startsWith("local:"))
    {
        startLocal();
    }
    else
    {
        startOverNetwok();
    }
    QObject::connect(serial_remote, &SerialPortActionsRemoteReplica::stateChanged,
                     this, &SerialPortActions::serialRemoteStateChanged);
}

void SerialPortActions::startOverNetwok(void)
{
    QSslConfiguration sslConfiguration;
    sslConfiguration.setPeerVerifyMode(QSslSocket::VerifyNone);
    webSocket->setSslConfiguration(sslConfiguration);
    //Start node when Web Socket will be up
    QObject::connect(webSocket, &QWebSocket::connected, this, &SerialPortActions::websocket_connected);
    node.setHeartbeatInterval(heartbeatInterval);
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)   // QWebSocket::errorOccurred is new in Qt 6.5
    QObject::connect(webSocket, &QWebSocket::errorOccurred,
#else
    QObject::connect(webSocket, QOverload<QAbstractSocket::SocketError>::of(&QWebSocket::error),
#endif
                     this, [this](QAbstractSocket::SocketError error)
                     { emit LOG_D(QString(this->metaObject()->className()) + " startOverNetwok QWebSocket error: " + QMetaEnum::fromType<QAbstractSocket::SocketError>().valueToKey(error), true, true); });
    //WebSocket over SSL
    QUrl url("wss://"+peerAddress);
    url.setPath(wssPath);
    QNetworkRequest req;
    req.setRawHeader(webSocketPasswordHeader.toUtf8(), password.toUtf8());
    req.setUrl(url);
    webSocket->open(req);

    //Connect to source published with name
    //Class SerialPortActionsRemoteReplica is autogenerated from serial_port_actions.rep
    serial_remote = node.acquire<SerialPortActionsRemoteReplica>(remoteObjectName);
    //Don't wait for replication here, it should be done from outside
}

void SerialPortActions::startLocal(void)
{
    node.connectToNode(QUrl(peerAddress));
    serial_remote = node.acquire<SerialPortActionsRemoteReplica>(remoteObjectName);
}

void SerialPortActions::sendAutoDiscoveryMessage()
{
    if (webSocket->isValid())
    {
        webSocket->sendTextMessage(autodiscoveryMessage);
    }
}

bool SerialPortActions::isDirectConnection(void)
{
    return (peerAddress == "");
}

bool SerialPortActions::set_responsive_j2534_reads(bool enabled)
{
#if defined(_WIN32)
    return isDirectConnection() && serial_direct ? serial_direct->set_responsive_j2534_reads(enabled) : false;
#else
    Q_UNUSED(enabled);
    return false;
#endif
}

bool SerialPortActions::set_raw_iso15765_replies(bool enabled)
{
    return isDirectConnection() && serial_direct ? serial_direct->set_raw_iso15765_replies(enabled) : false;
}

bool SerialPortActions::responsive_j2534_wait_enabled()
{
    return isDirectConnection() && serial_direct && serial_direct->responsive_j2534_wait_enabled();
}

bool SerialPortActions::supports_low_latency_polling()
{
    return isDirectConnection() && serial_direct && serial_direct->supports_low_latency_polling();
}

void SerialPortActions::websocket_connected(void)
{
    //Run client node after socket is up
    node.addClientSideConnection(socket);
    sendAutoDiscoveryMessage();
}

void SerialPortActions::waitForSource(void)
{
    //Wait for replication
    while (!serial_remote->waitForSource(10000))
    {
        sendAutoDiscoveryMessage();
        delay(50);
        emit LOG_D("SerialPortActions: Waiting for remote peer...", true, true);
    }
}

void SerialPortActions::delay(int timeout)
{
    QTime dieTime = QTime::currentTime().addMSecs(timeout);
    while (QTime::currentTime() < dieTime)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
}

void SerialPortActions::serialRemoteStateChanged(QRemoteObjectReplica::State state, QRemoteObjectReplica::State oldState)
{
    if (terminal_remote_active && state != QRemoteObjectReplica::Valid)
        terminal_remote_fault = true;
    emit stateChanged(state, oldState);
    if (state == QRemoteObjectReplica::Valid)
        emit LOG_D("SerialPortActions remote connection established", true, true);
    else if (oldState == QRemoteObjectReplica::Valid)
        emit LOG_D("SerialPortActions remote connection lost", true, true);
}

bool SerialPortActions::get_serialPortAvailable(void)
{
    if (isDirectConnection())
        return serial_direct->serialPortAvailable;
    else
        return remote_rpc([&] { return serial_remote->get_serialPortAvailable(); });
}
bool SerialPortActions::set_serialPortAvailable(bool value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->serialPortAvailable = value;
    else
        r = remote_rpc([&] { return serial_remote->set_serialPortAvailable(value); });
    return r;
}
bool SerialPortActions::get_setRequestToSend(void)
{
    if (isDirectConnection())
        return serial_direct->setRequestToSend;
    else
        return remote_rpc([&] { return serial_remote->get_setRequestToSend(); });
}
bool SerialPortActions::set_setRequestToSend(bool value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->setRequestToSend = value;
    else
        r = remote_rpc([&] { return serial_remote->set_setRequestToSend(value); });
    return r;
}
bool SerialPortActions::get_setDataTerminalReady(void)
{
    if (isDirectConnection())
        return serial_direct->setDataTerminalReady;
    else
        return remote_rpc([&] { return serial_remote->get_setDataTerminalReady(); });
}
bool SerialPortActions::set_setDataTerminalReady(bool value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->setDataTerminalReady = value;
    else
        r = remote_rpc([&] { return serial_remote->set_setDataTerminalReady(value); });
    return r;
}

bool SerialPortActions::get_add_ssm_header(void)
{
    if (isDirectConnection())
        return serial_direct->add_ssm_header;
    else
        return remote_rpc([&] { return serial_remote->get_add_ssm_header(); });
}
bool SerialPortActions::set_add_ssm_header(bool value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->add_ssm_header = value;
    else
        r = remote_rpc([&] { return serial_remote->set_add_ssm_header(value); });
    return r;
}

bool SerialPortActions::get_add_iso9141_header(void)
{
    if (isDirectConnection())
        return serial_direct->add_iso9141_header;
    else
        return remote_rpc([&] { return serial_remote->get_add_iso9141_header(); });
}
bool SerialPortActions::set_add_iso9141_header(bool value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->add_iso9141_header = value;
    else
        r = remote_rpc([&] { return serial_remote->set_add_iso9141_header(value); });
    return r;
}

bool SerialPortActions::get_add_iso14230_header(void)
{
    if (isDirectConnection())
        return serial_direct->add_iso14230_header;
    else
        return remote_rpc([&] { return serial_remote->get_add_iso14230_header(); });
}
bool SerialPortActions::set_add_iso14230_header(bool value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->add_iso14230_header = value;
    else
        r = remote_rpc([&] { return serial_remote->set_add_iso14230_header(value); });
    return r;
}
bool SerialPortActions::get_is_iso14230_connection(void)
{
    if (isDirectConnection())
        return serial_direct->is_iso14230_connection;
    else
        return remote_rpc([&] { return serial_remote->get_is_iso14230_connection(); });
}
bool SerialPortActions::set_is_iso14230_connection(bool value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->is_iso14230_connection = value;
    else
        r = remote_rpc([&] { return serial_remote->set_is_iso14230_connection(value); });
    return r;
}
bool SerialPortActions::get_is_can_connection(void)
{
    if (isDirectConnection())
        return serial_direct->is_can_connection;
    else
        return remote_rpc([&] { return serial_remote->get_is_can_connection(); });
}
bool SerialPortActions::set_is_can_connection(bool value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->is_can_connection = value;
    else
        r = remote_rpc([&] { return serial_remote->set_is_can_connection(value); });
    return r;
}
bool SerialPortActions::get_is_iso15765_connection(void)
{
    if (isDirectConnection())
        return serial_direct->is_iso15765_connection;
    else
        return remote_rpc([&] { return serial_remote->get_is_iso15765_connection(); });
}
bool SerialPortActions::set_is_iso15765_connection(bool value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->is_iso15765_connection = value;
    else
        r = remote_rpc([&] { return serial_remote->set_is_iso15765_connection(value); });
    return r;
}
bool SerialPortActions::get_is_29_bit_id(void)
{
    if (isDirectConnection())
        return serial_direct->is_29_bit_id;
    else
        return remote_rpc([&] { return serial_remote->get_is_29_bit_id(); });
}
bool SerialPortActions::set_is_29_bit_id(bool value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->is_29_bit_id = value;
    else
        r = remote_rpc([&] { return serial_remote->set_is_29_bit_id(value); });
    return r;
}

bool SerialPortActions::get_use_openport2_adapter(void)
{
    if (isDirectConnection())
        return serial_direct->use_openport2_adapter;
    else
        return remote_rpc([&] { return serial_remote->get_use_openport2_adapter(); });
}
bool SerialPortActions::set_use_openport2_adapter(bool value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->use_openport2_adapter = value;
    else
        r = remote_rpc([&] { return serial_remote->set_use_openport2_adapter(value); });
    return r;
}

int SerialPortActions::get_requestToSendEnabled(void)
{
    if (isDirectConnection())
        return serial_direct->requestToSendEnabled;
    else
        return remote_rpc([&] { return serial_remote->get_requestToSendEnabled(); });
}
bool SerialPortActions::set_requestToSendEnabled(int value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->requestToSendEnabled = value;
    else
        r = remote_rpc([&] { return serial_remote->set_requestToSendEnabled(value); });
    return r;
}
int SerialPortActions::get_requestToSendDisabled(void)
{
    if (isDirectConnection())
        return serial_direct->requestToSendDisabled;
    else
        return remote_rpc([&] { return serial_remote->get_requestToSendDisabled(); });
}
bool SerialPortActions::set_requestToSendDisabled(int value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->requestToSendDisabled = value;
    else
        r = remote_rpc([&] { return serial_remote->set_requestToSendDisabled(value); });
    return r;
}
int SerialPortActions::get_dataTerminalEnabled(void)
{
    if (isDirectConnection())
        return serial_direct->dataTerminalEnabled;
    else
        return remote_rpc([&] { return serial_remote->get_dataTerminalEnabled(); });
}
bool SerialPortActions::set_dataTerminalEnabled(int value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->dataTerminalEnabled = value;
    else
        r = remote_rpc([&] { return serial_remote->set_dataTerminalEnabled(value); });
    return r;
}
int SerialPortActions::get_dataTerminalDisabled(void)
{
    if (isDirectConnection())
        return serial_direct->dataTerminalDisabled;
    else
        return remote_rpc([&] { return serial_remote->get_dataTerminalDisabled(); });
}
bool SerialPortActions::set_dataTerminalDisabled(int value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->dataTerminalDisabled = value;
    else
        r = remote_rpc([&] { return serial_remote->set_dataTerminalDisabled(value); });
    return r;
}

uint8_t SerialPortActions::get_kline_startbyte(void)
{
    if (isDirectConnection())
        return serial_direct->kline_startbyte;
    else
        return remote_rpc([&] { return serial_remote->get_kline_startbyte(); });
}
bool SerialPortActions::set_kline_startbyte(uint8_t value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->kline_startbyte = value;
    else
        r = remote_rpc([&] { return serial_remote->set_kline_startbyte(value); });
    return r;
}
uint8_t SerialPortActions::get_kline_tester_id(void)
{
    if (isDirectConnection())
        return serial_direct->kline_tester_id;
    else
        return remote_rpc([&] { return serial_remote->get_kline_tester_id(); });
}
bool SerialPortActions::set_kline_tester_id(uint8_t value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->kline_tester_id = value;
    else
        r = remote_rpc([&] { return serial_remote->set_kline_tester_id(value); });
    return r;
}
uint8_t SerialPortActions::get_kline_target_id(void)
{
    if (isDirectConnection())
        return serial_direct->kline_target_id;
    else
        return remote_rpc([&] { return serial_remote->get_kline_target_id(); });
}
bool SerialPortActions::set_kline_target_id(uint8_t value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->kline_target_id = value;
    else
        r = remote_rpc([&] { return serial_remote->set_kline_target_id(value); });
    return r;
}

QByteArray SerialPortActions::get_ssm_receive_header_start(void)
{
    if (isDirectConnection())
        return serial_direct->ssm_receive_header_start;
    else
        return remote_rpc([&] { return serial_remote->get_ssm_receive_header_start(); });
}
bool SerialPortActions::set_ssm_receive_header_start(QByteArray value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->ssm_receive_header_start = value;
    else
        r = remote_rpc([&] { return serial_remote->set_ssm_receive_header_start(value); });
    return r;
}

QStringList SerialPortActions::get_serial_port_list(void)
{
    if (isDirectConnection())
        return serial_direct->serial_port_list;
    else
        return remote_rpc([&] { return serial_remote->get_serial_port_list(); });
}
bool SerialPortActions::set_serial_port_list(QStringList value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->serial_port_list = value;
    else
        r = remote_rpc([&] { return serial_remote->set_serial_port_list(value); });
    return r;
}
QString SerialPortActions::get_openedSerialPort(void)
{
    if (isDirectConnection())
        return serial_direct->openedSerialPort;
    else
        return remote_rpc([&] { return serial_remote->get_openedSerialPort(); });
}
bool SerialPortActions::set_openedSerialPort(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->openedSerialPort = value;
    else
        r = remote_rpc([&] { return serial_remote->set_openedSerialPort(value); });
    return r;
}
QString SerialPortActions::get_subaru_02_16bit_bootloader_baudrate(void)
{
    if (isDirectConnection())
        return serial_direct->subaru_02_16bit_bootloader_baudrate;
    else
        return remote_rpc([&] { return serial_remote->get_subaru_02_16bit_bootloader_baudrate(); });
}
bool SerialPortActions::set_subaru_02_16bit_bootloader_baudrate(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->subaru_02_16bit_bootloader_baudrate = value;
    else
        r = remote_rpc([&] { return serial_remote->set_subaru_02_16bit_bootloader_baudrate(value); });
    return r;
}
QString SerialPortActions::get_subaru_04_16bit_bootloader_baudrate(void)
{
    if (isDirectConnection())
        return serial_direct->subaru_04_16bit_bootloader_baudrate;
    else
        return remote_rpc([&] { return serial_remote->get_subaru_04_16bit_bootloader_baudrate(); });
}
bool SerialPortActions::set_subaru_04_16bit_bootloader_baudrate(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->subaru_04_16bit_bootloader_baudrate = value;
    else
        r = remote_rpc([&] { return serial_remote->set_subaru_04_16bit_bootloader_baudrate(value); });
    return r;
}
QString SerialPortActions::get_subaru_02_32bit_bootloader_baudrate(void)
{
    if (isDirectConnection())
        return serial_direct->subaru_02_32bit_bootloader_baudrate;
    else
        return remote_rpc([&] { return serial_remote->get_subaru_02_32bit_bootloader_baudrate(); });
}
bool SerialPortActions::set_subaru_02_32bit_bootloader_baudrate(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->subaru_02_32bit_bootloader_baudrate = value;
    else
        r = remote_rpc([&] { return serial_remote->set_subaru_02_32bit_bootloader_baudrate(value); });
    return r;
}
QString SerialPortActions::get_subaru_04_32bit_bootloader_baudrate(void)
{
    if (isDirectConnection())
        return serial_direct->subaru_04_32bit_bootloader_baudrate;
    else
        return remote_rpc([&] { return serial_remote->get_subaru_04_32bit_bootloader_baudrate(); });
}
bool SerialPortActions::set_subaru_04_32bit_bootloader_baudrate(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->subaru_04_32bit_bootloader_baudrate = value;
    else
        r = remote_rpc([&] { return serial_remote->set_subaru_04_32bit_bootloader_baudrate(value); });
    return r;
}
QString SerialPortActions::get_subaru_05_32bit_bootloader_baudrate(void)
{
    if (isDirectConnection())
        return serial_direct->subaru_05_32bit_bootloader_baudrate;
    else
        return remote_rpc([&] { return serial_remote->get_subaru_05_32bit_bootloader_baudrate(); });
}
bool SerialPortActions::set_subaru_05_32bit_bootloader_baudrate(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->subaru_05_32bit_bootloader_baudrate = value;
    else
        r = remote_rpc([&] { return serial_remote->set_subaru_05_32bit_bootloader_baudrate(value); });
    return r;
}

QString SerialPortActions::get_subaru_02_16bit_kernel_baudrate(void)
{
    if (isDirectConnection())
        return serial_direct->subaru_02_16bit_kernel_baudrate;
    else
        return remote_rpc([&] { return serial_remote->get_subaru_02_16bit_kernel_baudrate(); });
}
bool SerialPortActions::set_subaru_02_16bit_kernel_baudrate(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->subaru_02_16bit_kernel_baudrate = value;
    else
        r = remote_rpc([&] { return serial_remote->set_subaru_02_16bit_kernel_baudrate(value); });
    return r;
}
QString SerialPortActions::get_subaru_04_16bit_kernel_baudrate(void)
{
    if (isDirectConnection())
        return serial_direct->subaru_04_16bit_kernel_baudrate;
    else
        return remote_rpc([&] { return serial_remote->get_subaru_04_16bit_kernel_baudrate(); });
}
bool SerialPortActions::set_subaru_04_16bit_kernel_baudrate(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->subaru_04_16bit_kernel_baudrate = value;
    else
        r = remote_rpc([&] { return serial_remote->set_subaru_04_16bit_kernel_baudrate(value); });
    return r;
}
QString SerialPortActions::get_subaru_02_32bit_kernel_baudrate(void)
{
    if (isDirectConnection())
        return serial_direct->subaru_02_32bit_kernel_baudrate;
    else
        return remote_rpc([&] { return serial_remote->get_subaru_02_32bit_kernel_baudrate(); });
}
bool SerialPortActions::set_subaru_02_32bit_kernel_baudrate(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->subaru_02_32bit_kernel_baudrate = value;
    else
        r = remote_rpc([&] { return serial_remote->set_subaru_02_32bit_kernel_baudrate(value); });
    return r;
}
QString SerialPortActions::get_subaru_04_32bit_kernel_baudrate(void)
{
    if (isDirectConnection())
        return serial_direct->subaru_04_32bit_kernel_baudrate;
    else
        return remote_rpc([&] { return serial_remote->get_subaru_04_32bit_kernel_baudrate(); });
}
bool SerialPortActions::set_subaru_04_32bit_kernel_baudrate(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->subaru_04_32bit_kernel_baudrate = value;
    else
        r = remote_rpc([&] { return serial_remote->set_subaru_04_32bit_kernel_baudrate(value); });
    return r;
}
QString SerialPortActions::get_subaru_05_32bit_kernel_baudrate(void)
{
    if (isDirectConnection())
        return serial_direct->subaru_05_32bit_kernel_baudrate;
    else
        return remote_rpc([&] { return serial_remote->get_subaru_05_32bit_kernel_baudrate(); });
}
bool SerialPortActions::set_subaru_05_32bit_kernel_baudrate(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->subaru_05_32bit_kernel_baudrate = value;
    else
        r = remote_rpc([&] { return serial_remote->set_subaru_05_32bit_kernel_baudrate(value); });
    return r;
}

QString SerialPortActions::get_can_speed(void)
{
    if (isDirectConnection())
        return serial_direct->can_speed;
    else
        return remote_rpc([&] { return serial_remote->get_can_speed(); });
}
bool SerialPortActions::set_can_speed(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->can_speed = value;
    else
        r = remote_rpc([&] { return serial_remote->set_can_speed(value); });
    return r;
}
uint8_t SerialPortActions::get_serial_port_parity(void)
{
    if (isDirectConnection())
        return serial_direct->serial_port_parity;
    else
        return remote_rpc([&] { return serial_remote->get_serial_port_parity(); });
}
bool SerialPortActions::set_serial_port_parity(uint8_t parity)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->serial_port_parity = parity;
    else
        r = remote_rpc([&] { return serial_remote->set_serial_port_parity(parity); });
    return r;
}
QString SerialPortActions::get_serial_port_baudrate(void)
{
    if (isDirectConnection())
        return serial_direct->serial_port_baudrate;
    else
        return remote_rpc([&] { return serial_remote->get_serial_port_baudrate(); });
}
bool SerialPortActions::set_serial_port_baudrate(QString value)
{
    emit LOG_D("Setting serialport baudrate in SerialPortActions", true, true);
    bool r = true;
    if (isDirectConnection())
        serial_direct->serial_port_baudrate = value;
    else
        r = remote_rpc([&] { return serial_remote->set_serial_port_baudrate(value); });
    return r;
}
QString SerialPortActions::get_serial_port_linux(void)
{
    if (isDirectConnection())
        return serial_direct->serial_port_linux;
    else
        return remote_rpc([&] { return serial_remote->get_serial_port_linux(); });
}
bool SerialPortActions::set_serial_port_linux(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->serial_port_linux = value;
    else
        r = remote_rpc([&] { return serial_remote->set_serial_port_linux(value); });
    return r;
}
QString SerialPortActions::get_serial_port_windows(void)
{
    if (isDirectConnection())
        return serial_direct->serial_port_windows;
    else
        return remote_rpc([&] { return serial_remote->get_serial_port_windows(); });
}
bool SerialPortActions::set_serial_port_windows(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->serial_port_windows = value;
    else
        r = remote_rpc([&] { return serial_remote->set_serial_port_windows(value); });
    return r;
}
QString SerialPortActions::get_serial_port(void)
{
    if (isDirectConnection())
        return serial_direct->serial_port;
    else
        return remote_rpc([&] { return serial_remote->get_serial_port(); });
}
bool SerialPortActions::set_serial_port(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->serial_port = value;
    else
        r = remote_rpc([&] { return serial_remote->set_serial_port(value); });
    return r;
}
QString SerialPortActions::get_serial_port_prefix(void)
{
    if (isDirectConnection())
        return serial_direct->serial_port_prefix;
    else
        return remote_rpc([&] { return serial_remote->get_serial_port_prefix(); });
}
bool SerialPortActions::set_serial_port_prefix(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->serial_port_prefix = value;
    else
        r = remote_rpc([&] { return serial_remote->set_serial_port_prefix(value); });
    return r;
}
QString SerialPortActions::get_serial_port_prefix_linux(void)
{
    if (isDirectConnection())
        return serial_direct->serial_port_prefix_linux;
    else
        return remote_rpc([&] { return serial_remote->get_serial_port_prefix_linux(); });
}
bool SerialPortActions::set_serial_port_prefix_linux(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->serial_port_prefix_linux = value;
    else
        r = remote_rpc([&] { return serial_remote->set_serial_port_prefix_linux(value); });
    return r;
}
QString SerialPortActions::get_serial_port_prefix_win(void)
{
    if (isDirectConnection())
        return serial_direct->serial_port_prefix_win;
    else
        return remote_rpc([&] { return serial_remote->get_serial_port_prefix_win(); });
}
bool SerialPortActions::set_serial_port_prefix_win(QString value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->serial_port_prefix_win = value;
    else
        r = remote_rpc([&] { return serial_remote->set_serial_port_prefix_win(value); });
    return r;
}

uint32_t SerialPortActions::get_can_source_address(void)
{
    if (isDirectConnection())
        return serial_direct->can_source_address;
    else
        return remote_rpc([&] { return serial_remote->get_can_source_address(); });
}
bool SerialPortActions::set_can_source_address(uint32_t value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->can_source_address = value;
    else
        r = remote_rpc([&] { return serial_remote->set_can_source_address(value); });
    return r;
}
uint32_t SerialPortActions::get_can_destination_address(void)
{
    if (isDirectConnection())
        return serial_direct->can_destination_address;
    else
        return remote_rpc([&] { return serial_remote->get_can_destination_address(); });
}
bool SerialPortActions::set_can_destination_address(uint32_t value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->can_destination_address = value;
    else
        r = remote_rpc([&] { return serial_remote->set_can_destination_address(value); });
    return r;
}
uint32_t SerialPortActions::get_iso15765_source_address(void)
{
    if (isDirectConnection())
        return serial_direct->iso15765_source_address;
    else
        return remote_rpc([&] { return serial_remote->get_iso15765_source_address(); });
}
bool SerialPortActions::set_iso15765_source_address(uint32_t value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->iso15765_source_address = value;
    else
        r = remote_rpc([&] { return serial_remote->set_iso15765_source_address(value); });
    return r;
}
uint32_t SerialPortActions::get_iso15765_destination_address(void)
{
    if (isDirectConnection())
        return serial_direct->iso15765_destination_address;
    else
        return remote_rpc([&] { return serial_remote->get_iso15765_destination_address(); });
}
bool SerialPortActions::set_iso15765_destination_address(uint32_t value)
{
    bool r = true;
    if (isDirectConnection())
        serial_direct->iso15765_destination_address = value;
    else
        r = remote_rpc([&] { return serial_remote->set_iso15765_destination_address(value); });
    return r;
}

bool SerialPortActions::last_write_ok()
{
    if (isDirectConnection())
        return serial_direct->last_write_status == 0;
    return true;
}
QString SerialPortActions::last_write_error()
{
    if (isDirectConnection())
        return serial_direct->last_write_error;
    return QString();
}

bool SerialPortActions::is_serial_port_open()
{
    if (isDirectConnection())
        return serial_direct->is_serial_port_open();
    else
        return remote_rpc([&] { return serial_remote->is_serial_port_open(); });
}

int SerialPortActions::change_port_speed(QString portSpeed)
{
    bool result = STATUS_SUCCESS;
    set_comm_busy(true);

    if (isDirectConnection())
        result = serial_direct->change_port_speed(portSpeed);
    else
        result = remote_rpc([&] { return serial_remote->change_port_speed(portSpeed); });

    set_comm_busy(false);
    return result;
}
/*
struct SerialPortActions::kline_timings SerialPortActions::get_kline_timings()
{
    kline_timings timings;

    if (isDirectConnection())
        return serial_direct->get_kline_timings();
    //else
    //    timings = remote_rpc([&] { return serial_remote->get_kline_timings(); });

    return timings;
}
*/
bool SerialPortActions::set_kline_timings(uint32_t parameter, int value)
{
    if (isDirectConnection())
        serial_direct->set_kline_timings(parameter, value);

    return STATUS_SUCCESS;
}

int SerialPortActions::set_j2534_ioctl(uint32_t parameter, int value)
{
    bool result = STATUS_SUCCESS;
    this->set_comm_busy(true);

    if (isDirectConnection())
        result = serial_direct->set_j2534_ioctl(parameter, value);
    else
        result = remote_rpc([&] { return serial_remote->set_j2534_ioctl(parameter, value); });

    return result;
}

QByteArray SerialPortActions::five_baud_init(QByteArray output)
{
    QByteArray response;
    this->set_comm_busy(true);

    if (isDirectConnection())
        response = serial_direct->five_baud_init(output);
    else
        response = remote_rpc([&] { return serial_remote->five_baud_init(output); });

    return response;
}

int SerialPortActions::fast_init(QByteArray output)
{
    bool result = STATUS_SUCCESS;
    set_comm_busy(true);

    if (isDirectConnection())
        result = serial_direct->fast_init(output);
    else
        result = remote_rpc([&] { return serial_remote->fast_init(output); });

    return result;
}

int SerialPortActions::set_lec_lines(int lec1, int lec2)
{
    bool result = STATUS_SUCCESS;
    set_comm_busy(true);

    if (isDirectConnection())
        result = serial_direct->set_lec_lines(lec1, lec2);
    else
        result = remote_rpc([&] { return serial_remote->set_lec_lines(lec1, lec2); });

    set_comm_busy(false);
    return result;
}

int SerialPortActions::pulse_lec_1_line(int timeout)
{
    bool result = STATUS_SUCCESS;
    set_comm_busy(true);

    if (isDirectConnection())
        result = serial_direct->pulse_lec_1_line(timeout);
    else
        result = remote_rpc([&] { return serial_remote->pulse_lec_1_line(timeout); });

    set_comm_busy(false);
    return result;
}

int SerialPortActions::pulse_lec_2_line(int timeout)
{
    bool result = STATUS_SUCCESS;
    set_comm_busy(true);

    if (isDirectConnection())
        result = serial_direct->pulse_lec_2_line(timeout);
    else
        result = remote_rpc([&] { return serial_remote->pulse_lec_2_line(timeout); });

    set_comm_busy(false);
    return result;
}

bool SerialPortActions::get_is_comm_busy()
{
    return is_comm_busy;
}

void SerialPortActions::set_comm_busy(bool value)
{
    is_comm_busy = value;
}

bool SerialPortActions::get_read_vbatt()
{
    return is_read_vbatt;
}

void SerialPortActions::set_read_vbatt(bool value)
{
    is_read_vbatt = value;
}

bool SerialPortActions::reset_connection()
{
    if (isDirectConnection())
        return release_serial_port_checked();
    return remote_rpc([&] { return serial_remote->reset_connection(); });
}

QByteArray SerialPortActions::read_serial_obd_data(uint16_t timeout)
{
    QByteArray response;
    if (responsive_j2534_wait_enabled())
        set_comm_busy(true);
    if (isDirectConnection())
    {
        response = serial_direct->read_serial_obd_data(timeout);
        emit LOG_D("Response: " + parse_message_to_hex(response.mid(0,20)), true, true);
    }

    set_comm_busy(false);
    return response;
}

bool SerialPortActions::last_receive_failed()
{
    return isDirectConnection() && serial_direct && serial_direct->last_receive_failed();
}

QByteArray SerialPortActions::read_serial_data(uint16_t timeout)
{
    QByteArray response;
    if (responsive_j2534_wait_enabled())
        set_comm_busy(true);
    if (isDirectConnection())
    {
        response = serial_direct->read_serial_data(timeout);
        emit LOG_D("Response: " + parse_message_to_hex(response.mid(0,20)), true, true);
        if (get_read_vbatt())
        {
            vBatt = serial_direct->read_vbatt();
            set_read_vbatt(false);
        }
        set_comm_busy(false);
        return response;
    }
    else
    {
        response = remote_rpc([&] { return serial_remote->read_serial_data(timeout); });
        emit LOG_D("Response: " + parse_message_to_hex(response.mid(0,20)), true, true);
        if (get_read_vbatt())
        {
            vBatt = remote_rpc([&] { return serial_remote->read_vbatt(); });
            set_read_vbatt(false);
        }
        set_comm_busy(false);
        return response;
    }
}

QByteArray SerialPortActions::write_serial_data(QByteArray output)
{
    set_comm_busy(true);
    emit LOG_D("Sent: " + parse_message_to_hex(output.mid(0,20)), true, true);

    if (isDirectConnection())
        return serial_direct->write_serial_data(output);
    else
        return remote_rpc([&] { return serial_remote->write_serial_data(output); });
}

QByteArray SerialPortActions::write_serial_data_echo_check(QByteArray output)
{
    set_comm_busy(true);
    emit LOG_D("Sent: " + parse_message_to_hex(output.mid(0,20)), true, true);

    if (isDirectConnection())
        return serial_direct->write_serial_data_echo_check(output);
    else
        return remote_rpc([&] { return serial_remote->write_serial_data_echo_check(output); });
}

bool SerialPortActions::open_serial_port_checked(QString &error)
{
    error.clear();
    if (checked_operation_active)
    {
        error = tr("An interface operation is already in progress.");
        return false;
    }
    if (!isDirectConnection())
    {
        error = tr("Remote checked acquisition requires server-side session ownership.");
        return false;
    }
    if (is_serial_port_open())
    {
        error = tr("An interface connection is already active. Release it first.");
        return false;
    }
    QScopedValueRollback<bool> operating(checked_operation_active, true);
    set_comm_busy(true);
    const bool ok = serial_direct->open_serial_port_checked(error);
    set_comm_busy(false);
    return ok;
}

bool SerialPortActions::release_serial_port_checked()
{
    if (checked_operation_active || !isDirectConnection()) return false;
    QScopedValueRollback<bool> operating(checked_operation_active, true);
    set_comm_busy(true);
    const bool ok = serial_direct->release_serial_port_checked();
    set_comm_busy(false);
    return ok;
}

// Add a reply route without releasing the local channel or changing its main pair.
bool SerialPortActions::add_iso15765_filter_checked(uint32_t tx, uint32_t rx)
{
    if (checked_operation_active || !isDirectConnection() || !is_serial_port_open()) return false;
    QScopedValueRollback<bool> operating(checked_operation_active, true);
    set_comm_busy(true);
    const bool ok = serial_direct->add_iso15765_filter_checked(tx, rx);
    set_comm_busy(false);
    return ok && is_serial_port_open();
}

// Terminal uses its own full-frame log and no implicit battery poll.
bool SerialPortActions::write_serial_frame_checked(const QByteArray &frame)
{
    if (checked_operation_active || !isDirectConnection() || frame.isEmpty() || !is_serial_port_open()) return false;
    QScopedValueRollback<bool> operating(checked_operation_active, true);
    set_comm_busy(true);
    const bool ok = serial_direct->write_serial_frame_checked(frame);
    set_comm_busy(false);
    return ok && is_serial_port_open();
}

bool SerialPortActions::read_serial_frame_checked(uint16_t timeout, QByteArray &frame)
{
    frame.clear();
    if (checked_operation_active || !isDirectConnection() || !is_serial_port_open()) return false;
    QScopedValueRollback<bool> operating(checked_operation_active, true);
    set_comm_busy(true);
    const bool ok = serial_direct->read_serial_frame_checked(timeout, frame);
    set_comm_busy(false);
    return ok && is_serial_port_open();
}

bool SerialPortActions::get_is_tx_done()
{
    if (isDirectConnection())
        return serial_direct->get_is_tx_done();
    else
        return remote_rpc([&] { return serial_remote->get_is_tx_done(); });
}

int SerialPortActions::clear_rx_buffer()
{
    bool result = STATUS_SUCCESS;
    set_comm_busy(true);

    if (isDirectConnection())
        result = serial_direct->clear_rx_buffer();
    else
        result = remote_rpc([&] { return serial_remote->clear_rx_buffer(); });

    set_comm_busy(false);
    return result;
}

int SerialPortActions::clear_tx_buffer()
{
    bool result = STATUS_SUCCESS;
    set_comm_busy(true);

    if (isDirectConnection())
        result = serial_direct->clear_tx_buffer();
    else
        result = remote_rpc([&] { return serial_remote->clear_tx_buffer(); });

    set_comm_busy(false);
    return result;
}

int SerialPortActions::send_periodic_j2534_data(QByteArray output, int timeout)
{
    bool result = STATUS_SUCCESS;
    set_comm_busy(true);

    if (isDirectConnection())
        result = serial_direct->send_periodic_j2534_data(output, timeout);
    else
        result = remote_rpc([&] { return serial_remote->send_periodic_j2534_data(output, timeout); });

    set_comm_busy(false);
    return result;
}

int SerialPortActions::stop_periodic_j2534_data()
{
    bool result = STATUS_SUCCESS;
    set_comm_busy(true);

    if (isDirectConnection())
        result = serial_direct->stop_periodic_j2534_data();
    else
        result = remote_rpc([&] { return serial_remote->stop_periodic_j2534_data(); });

    set_comm_busy(false);
    return result;
}

QStringList SerialPortActions::check_serial_ports()
{
    if (isDirectConnection())
        return serial_direct->check_serial_ports();
    else
        return remote_rpc([&] { return serial_remote->check_serial_ports(); });
}

QString SerialPortActions::open_serial_port()
{
    if (isDirectConnection())
        return serial_direct->open_serial_port();
    else
        return remote_rpc([&] { return serial_remote->open_serial_port(); });
}

unsigned long SerialPortActions::read_vbatt()
{
    if (isDirectConnection())
    {
        if (!get_is_comm_busy() && !get_read_vbatt())
            vBatt = serial_direct->read_vbatt();
        else
            set_read_vbatt(true);
    }
    else
    {
        if (!get_is_comm_busy() && !get_read_vbatt())
            vBatt = remote_rpc([&] { return serial_remote->read_vbatt(); });
        else
            set_read_vbatt(true);
        //emit LOG_D("Remote vBatt: " + QString::number(vBatt), true, true);
    }

    return vBatt;
}

QString SerialPortActions::parse_message_to_hex(QByteArray received)
{
    QString msg;

    for (int i = 0; i < received.length(); i++)
    {
        msg.append(QString("%1 ").arg((uint8_t)received.at(i),2,16,QLatin1Char('0')).toUtf8());
    }

    return msg;
}
