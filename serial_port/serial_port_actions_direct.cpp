// This is an open source non-commercial project. Dear PVS-Studio, please check it.

// PVS-Studio Static Code Analyzer for C, C++, C#, and Java: https://pvs-studio.com

#include "serial_port_actions_direct.h"
#include "obdx_dvi_core.h"
#include <QDir>
#include <QSet>
#include <QThread>
#include <QEventLoop>
#include <QEvent>
#include <QScopedValueRollback>
#include <QSignalBlocker>

SerialPortActionsDirect::SerialPortActionsDirect(QObject *parent)
    : QObject(parent)
    , serial(new QSerialPort(this))
{
    j2534 = new J2534();
#if defined Q_OS_UNIX
    QObject::connect(j2534, &J2534::LOG_E, this, &SerialPortActionsDirect::LOG_E);
    QObject::connect(j2534, &J2534::LOG_W, this, &SerialPortActionsDirect::LOG_W);
    QObject::connect(j2534, &J2534::LOG_I, this, &SerialPortActionsDirect::LOG_I);
    QObject::connect(j2534, &J2534::LOG_D, this, &SerialPortActionsDirect::LOG_D);
#endif
}

SerialPortActionsDirect::~SerialPortActionsDirect()
{
    delete j2534;
    delete serial;
}

bool SerialPortActionsDirect::is_serial_port_open()
{
    if (!serial->isOpen()){
        if (!J2534_init_ok)
            return false;
        else
            return j2534->is_serial_port_open();
    }

    return serial->isOpen();
}

bool SerialPortActionsDirect::supports_low_latency_polling() const
{
    return use_openport2_adapter && j2534 && j2534->supportsLowLatencyPolling();
}

bool SerialPortActionsDirect::set_kline_timings(uint32_t parameter, int value)
{
    // Only P1_MAX is adjustable on the direct (non-J2534) serial path
    if (parameter == SERIAL_P1_MAX)
        _P1_MAX = value;
    return STATUS_SUCCESS;
}

int SerialPortActionsDirect::change_port_speed(QString portSpeed)
{
    serial_port_baudrate = portSpeed;
    baudrate = portSpeed.toInt();

    emit LOG_D("Changing baudrate, checking if port is open...", true, true);
    if (is_serial_port_open())
    {
        emit LOG_D("Port is open, checking adapter type...", true, true);
        if (!use_openport2_adapter)
        {
            emit LOG_D("Adapter type is generic OBD2...", true, true);

            if (serial->setBaudRate(serial_port_baudrate.toDouble()))
            {
                delay(50);
                emit LOG_D("Baudrate set to " + portSpeed + " OK", true, true);
                return STATUS_SUCCESS;
            }
            else
            {
                emit LOG_E("ERROR setting baudrate!", true, true);
                return STATUS_ERROR;
            }
        }
        else
        {
            emit LOG_D("Adapter type is J2534...", true, true);

            SCONFIG_LIST scl;
            SCONFIG scp[1] = {{DATA_RATE,0}};
            scl.NumOfParams = 1;
            scp[0].Value = baudrate;
            scl.ConfigPtr = scp;
            if (!j2534->PassThruIoctl(chanID,SET_CONFIG,&scl,NULL))
            {
                emit LOG_D("Baudrate set to " + portSpeed + " OK", true, true);
                delay(50);
                return STATUS_SUCCESS;
            }
            else
            {
                reportJ2534Error();
                return STATUS_ERROR;
            }
        }
    }

    return STATUS_ERROR;
}

QByteArray SerialPortActionsDirect::five_baud_init(QByteArray output)
{
    QByteArray response;

    if (use_openport2_adapter)
    {
        unsigned long result;
        SBYTE_ARRAY InputMsg;
        SBYTE_ARRAY OutputMsg;

        unsigned char BytePtr[20];
#if defined(_WIN32)
        memset(BytePtr, 0, sizeof(BytePtr));
        if (output.isEmpty() || output.size() > int(sizeof(BytePtr)))
            return response;
#endif

        memset(&InputMsg, 0, sizeof(InputMsg));
        memset(&OutputMsg, 0, sizeof(OutputMsg));

        InputMsg.NumOfBytes = 1;
        InputMsg.BytePtr = BytePtr;
#if defined(_WIN32)
        OutputMsg.NumOfBytes = j2534->usesBridge() ? sizeof(BytePtr) : 0;
#else
        OutputMsg.NumOfBytes = 0;
#endif
        OutputMsg.BytePtr = BytePtr;

        for (int i = 0; i < output.length(); i++)
            BytePtr[i] = (uint8_t)output.at(i);

        result = j2534->PassThruIoctl(chanID, FIVE_BAUD_INIT, &InputMsg, &OutputMsg);
        if (result)
        {
            reportJ2534Error();
            return response;
        }
#if defined(_WIN32)
        if (OutputMsg.NumOfBytes > sizeof(BytePtr))
            return response;
#endif
        for (unsigned long i = 0; i < OutputMsg.NumOfBytes; i++)
            response.append(OutputMsg.BytePtr[i]);
    }
    else
    {
        // Set timeout to 350ms before init
        accurate_delay(350);
        // Set break to set seril line low
        serial->setBreakEnabled(true);
        // Set timeout to 200ms to generate 200ms low pulse
        accurate_delay(200);
        // Unset break to set seril line high
        serial->setBreakEnabled(false);
        // Set timeout to 400ms to generate 400ms high pulse
        accurate_delay(400);
        serial->setBreakEnabled(true);
        accurate_delay(400);
        serial->setBreakEnabled(false);
        accurate_delay(400);
        serial->setBreakEnabled(true);
        accurate_delay(400);
        serial->setBreakEnabled(false);
        accurate_delay(400);
        // Set timeout to 400ms to generate 400ms high pulse before init data is sent

        // Send init data
        write_serial_data_echo_check(output);
        response = read_serial_obd_data(40);
        //emit LOG_D("Read response", true, true);
        response = read_serial_obd_data(200);
        //emit LOG_D("Five baud init response: " + parse_message_to_hex(response), true, true);
        if (response.length() >= 3 && (uint8_t)response.at(1) == 0x08 && (uint8_t)response.at(2) == 0x08)
        {
            //delay(30);
            output.clear();
            output.append(~((uint8_t)response.at(2)));
            write_serial_data_echo_check(output);
            response.append(read_serial_obd_data(200));
        }
    }

    return response;
}

int SerialPortActionsDirect::fast_init(QByteArray output)
{
    QByteArray received;

    if (use_openport2_adapter)
    {
        unsigned long result;
        PASSTHRU_MSG InputMsg;
        PASSTHRU_MSG OutputMsg;

        memset(&InputMsg, 0, sizeof(InputMsg));
        memset(&OutputMsg, 0, sizeof(OutputMsg));

        InputMsg.ProtocolID = ISO14230;
        InputMsg.TxFlags = 0;

        if (add_ssm_header)
            output = append_ssm_header(output);
        else if (add_iso9141_header)
            output = append_iso9141_header(output);
        else if (add_iso14230_header)
            output = append_iso14230_header(output);

        if (output.length() > PASSTHRU_MSG_DATA_SIZE)
        {
            emit LOG_E("Fast init message exceeds J2534 buffer size", true, true);
            return STATUS_ERROR;
        }

        for (int i = 0; i < output.length(); i++)
        {
            InputMsg.Data[i] = (uint8_t)output.at(i);
        }
        InputMsg.DataSize = output.length();

        /* Set timeout to 350ms before init */
        accurate_delay(350);

        result = j2534->PassThruIoctl(chanID, FAST_INIT, &InputMsg, &OutputMsg);
        if (result)
        {
            reportJ2534Error();
            return STATUS_ERROR;
        }
    }
    else
    {
        // Set timeout to 350ms before init
        accurate_delay(350);
        // Set break to set seril line low
        serial->setBreakEnabled(true);
        // Set timeout to 25ms to generate 25ms low pulse
        accurate_delay(23.7);
        // Unset break to set seril line high
        serial->setBreakEnabled(false);
        // Set timeout to 25ms to generate 25ms high pulse before init data is sent
        accurate_delay(23.8);
        // Send init data
        write_serial_data_echo_check(output);
        received = read_serial_data(10);
        //emit LOG_D("Fast init response: " + parse_message_to_hex(received), true, true);
        delay(100);
    }

    return STATUS_SUCCESS;
}

int SerialPortActionsDirect::clear_rx_buffer()
{
    if (use_openport2_adapter)
    {
        unsigned long status;

        status = j2534->PassThruIoctl(chanID, CLEAR_RX_BUFFER, NULL, NULL);
        if (status)
        {
            reportJ2534Error();
            return STATUS_ERROR;
        }
        else
        {
            emit LOG_D("RX BUFFER EMPTY", true, true);
        }
    }

    return STATUS_SUCCESS;
}

int SerialPortActionsDirect::clear_tx_buffer()
{
    if (use_openport2_adapter)
    {
        unsigned long status;

        status = j2534->PassThruIoctl(chanID, CLEAR_TX_BUFFER, NULL, NULL);
        if (status)
        {
            reportJ2534Error();
            return STATUS_ERROR;
        }
        else
        {
            emit LOG_D("TX BUFFER EMPTY", true, true);
        }
    }

    return STATUS_SUCCESS;
}

int SerialPortActionsDirect::set_lec_lines(int lec1_state, int lec2_state)
{
    line_end_check_1_toggled(lec1_state);
    line_end_check_2_toggled(lec2_state);

    return STATUS_SUCCESS;
}

int SerialPortActionsDirect::pulse_lec_1_line(int timeout)
{
    line_end_check_1_toggled(requestToSendEnabled);
    accurate_delay(timeout);
    line_end_check_1_toggled(requestToSendDisabled);
    //delay(timeout);

    //read_serial_data(100, 50);

    return STATUS_SUCCESS;
}

int SerialPortActionsDirect::pulse_lec_2_line(int timeout)
{
    line_end_check_2_toggled(dataTerminalEnabled);
    accurate_delay(timeout);
    line_end_check_2_toggled(dataTerminalDisabled);
    //delay(timeout);

    //read_serial_data(100, 50);

    return STATUS_SUCCESS;
}

int SerialPortActionsDirect::line_end_check_1_toggled(int state)
{
    if (state == lecLineOpen)
    {
        // Open (floating) pin, as in a car: lets a unit start its own program at power-up (RE_FINDINGS_HC16Y5_TPU.md /
        // RE_FINDINGS_9060013300.md: the 02 boot blocks wait in their Line End Check loop when the line is held). A plain serial
        // cable cannot float RTS / DTR: it gets the disabled level.
        if (use_openport2_adapter)
            j2534->PassThruSetProgrammingVoltage(devID, J1962_PIN_11, VOLTAGE_OFF);
        else
        {
            serial->setRequestToSend(requestToSendDisabled);
            setRequestToSend = true;
        }
        return STATUS_SUCCESS;
    }
    if (state == requestToSendEnabled)
    {
        if (use_openport2_adapter)
        {
            j2534->PassThruSetProgrammingVoltage(devID, J1962_PIN_11, 12000);
#if defined Q_OS_UNIX
            delay(1);
#endif
        }
        else
        {
            serial->setRequestToSend(requestToSendEnabled);
            setRequestToSend = false;
        }
    }
    else
    {
        if (use_openport2_adapter)
        {
            j2534->PassThruSetProgrammingVoltage(devID, J1962_PIN_11, -2);
        }
        else
        {
            serial->setRequestToSend(requestToSendDisabled);
            setRequestToSend = true;
        }
    }

    return STATUS_SUCCESS;
}

int SerialPortActionsDirect::line_end_check_2_toggled(int state)
{
    if (state == lecLineOpen)
    {
        // Open (floating) pin, as in a car: lets a unit start its own program at power-up (RE_FINDINGS_HC16Y5_TPU.md /
        // RE_FINDINGS_9060013300.md: the 02 boot blocks wait in their Line End Check loop when the line is held). A plain serial
        // cable cannot float RTS / DTR: it gets the disabled level.
        if (use_openport2_adapter)
            j2534->PassThruSetProgrammingVoltage(devID, J1962_PIN_9, VOLTAGE_OFF);
        else
        {
            serial->setDataTerminalReady(dataTerminalDisabled);
            setDataTerminalReady = true;
        }
        return STATUS_SUCCESS;
    }
    if (state == dataTerminalEnabled)
    {
        if (use_openport2_adapter)
        {
            j2534->PassThruSetProgrammingVoltage(devID, J1962_PIN_9, 12000);
#if defined Q_OS_UNIX
            delay(1);
#endif
        }
        else
        {
            serial->setDataTerminalReady(dataTerminalEnabled);
            setDataTerminalReady = false;
        }
    }
    else
    {
        if (use_openport2_adapter)
        {
            j2534->PassThruSetProgrammingVoltage(devID, J1962_PIN_9, -2);
        }
        else
        {
            serial->setDataTerminalReady(dataTerminalDisabled);
            setDataTerminalReady = true;
        }
    }

    return STATUS_SUCCESS;
}

QStringList SerialPortActionsDirect::check_serial_ports()
{
    const auto serialPortsInfo = QSerialPortInfo::availablePorts();
    QStringList serial_ports;
    //QString j2534DllName = "j2534.dll";

    serialPortAvailable = false;

    for (const QSerialPortInfo &serialPortInfo : serialPortsInfo){
        serial_ports.append(serialPortInfo.portName() + " - " + serialPortInfo.description());
        emit LOG_D("Serial port name: " + serialPortInfo.portName() + " " + serialPortInfo.description(), true, true);
    }
    std::sort(serial_ports.begin(), serial_ports.end(), std::less<QString>());

#if defined(_WIN32) || defined(WIN32) || defined (_WIN64) || defined (WIN64)
    QStringList j2534_interfaces;
    installed_drivers = getAllJ2534DriversNames();
    // Auto-detect OBDX Pro VX USB CDC ports (STM32 VID 0x0483 / PID 0x5740)
    // and expose them directly in native DVI binary mode (no vendor DLL or bridge).
    QSet<QString> availablePortNames;
    QStringList obdxPorts;
    for (const QSerialPortInfo &serialPortInfo : serialPortsInfo)
    {
        availablePortNames.insert(serialPortInfo.portName().toUpper());
        if (serialPortInfo.hasVendorIdentifier() &&
            serialPortInfo.hasProductIdentifier() &&
            serialPortInfo.vendorIdentifier() == obdx_dvi::kUsbVendorId &&
            serialPortInfo.productIdentifier() == obdx_dvi::kUsbProductId &&
            !obdxPorts.contains(serialPortInfo.portName(), Qt::CaseInsensitive))
        {
            obdxPorts.append(serialPortInfo.portName());
        }
    }
    {
        QSettings usbReg("HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Enum\\USB", QSettings::NativeFormat);
        for (const QString &devKey : usbReg.childGroups())
        {
            if (!devKey.contains(QStringLiteral("VID_0483"), Qt::CaseInsensitive) ||
                !devKey.contains(QStringLiteral("PID_5740"), Qt::CaseInsensitive))
                continue;
            usbReg.beginGroup(devKey);
            for (const QString &instKey : usbReg.childGroups())
            {
                const QString port = usbReg.value(instKey + QStringLiteral("/Device Parameters/PortName")).toString().trimmed();
                if (!port.isEmpty() && availablePortNames.contains(port.toUpper()) &&
                    !obdxPorts.contains(port, Qt::CaseInsensitive))
                {
                    obdxPorts.append(port);
                }
            }
            usbReg.endGroup();
        }
    }
    for (const QString &port : obdxPorts)
    {
        const QString obdxName = QStringLiteral("OBDX Pro VX (%1) [Native DVI]").arg(port);
        if (!installed_drivers.contains(obdxName))
        {
            installed_drivers.insert(obdxName, QStringLiteral("obdx-dvi://") + port);
            emit LOG_D("Native OBDX DVI: " + obdxName + " -> obdx-dvi://" + port, true, true);
        }
    }
    for (const QString &installed_vendor : installed_drivers.keys())
    {
        j2534_interfaces.append(installed_vendor);
    }
    std::sort(j2534_interfaces.begin(), j2534_interfaces.end(), std::less<QString>());
    serial_ports.append(j2534_interfaces);
#endif

    return serial_ports;
}

#if defined(_WIN32) || defined(WIN32) || defined(_WIN64) || defined(WIN64)
QMap<QString, QString> SerialPortActionsDirect::getAllJ2534DriversNames()
{
    QMap<QString, QString> drivers_map;
    const auto addDrivers = [&](QSettings::Format format, const QString &arch) {
        QSettings registry("HKEY_LOCAL_MACHINE\\SOFTWARE\\PassThruSupport.04.04", format);
        for (const QString &key : registry.childGroups()) {
            QString name = key;
            name.replace("\\", "/");
            QString dll = registry.value(key + "/FunctionLibrary").toString().trimmed();
            if (dll.startsWith('"') && dll.endsWith('"')) dll = dll.mid(1, dll.size() - 2);
            if (!dll.isEmpty() && !QDir::isAbsolutePath(QDir::fromNativeSeparators(dll))) continue;
            if (dll.isEmpty())
                continue;
            // Resolve a 32-bit registration's System32 alias to the real x86 directory.
#if defined(_WIN64)
            if (format == QSettings::Registry32Format) {
                wchar_t systemDir[MAX_PATH], wowDir[MAX_PATH];
                const UINT systemLength = GetSystemDirectoryW(systemDir, MAX_PATH);
                const UINT wowLength = GetSystemWow64DirectoryW(wowDir, MAX_PATH);
                if (systemLength && systemLength < MAX_PATH && wowLength && wowLength < MAX_PATH) {
                    const QString prefix = QDir::fromNativeSeparators(QString::fromWCharArray(systemDir)) + "/";
                    const QString normal = QDir::fromNativeSeparators(dll);
                    if (normal.startsWith(prefix, Qt::CaseInsensitive))
                        dll = QDir::toNativeSeparators(QString::fromWCharArray(wowDir) + "/" + normal.mid(prefix.size()));
                }
            }
#endif
            // Same name in both views: retain each distinct path, not just the last one.
            if (drivers_map.contains(name)) {
                if (drivers_map.value(name).compare(dll, Qt::CaseInsensitive) == 0)
                    continue;
                name += " [" + arch + "]";
                while (drivers_map.contains(name))
                    name += "_";
            }
            drivers_map.insert(name, dll);
            emit LOG_D("J2534 " + arch + ": " + name + " -> " + dll, true, true);
        }
    };
#if defined(_WIN64)
    addDrivers(QSettings::Registry64Format, "x64");
#endif
    addDrivers(QSettings::Registry32Format, "x86");
    return drivers_map;
}
#endif

QString SerialPortActionsDirect::open_serial_port()
{
    if (j2534_read_active || serial_port_list.isEmpty())
        return {};
    emit LOG_D("Serial port = " + serial_port_list.join(", "), true, true);
    if (checked_release_failed)
    {
        emit LOG_E(tr("Previous adapter release failed; resolve the driver error and restart FastECU."), true, true);
        return {};
    }
    //QString serial_port_text = serial_port_list.at(1);
#if defined Q_OS_UNIX
    serial_port = serial_port_prefix_linux + serial_port_list.at(0);
    QString is_j2534 = serial_port.split(" - ").at(1);
    serial_port = serial_port.split(" - ").at(0);
#endif
#if defined(_WIN32) || defined(WIN32) || defined (_WIN64) || defined (WIN64)
    serial_port = serial_port_prefix_win + serial_port_list.at(0);
#endif
    emit LOG_D("Interface: " + serial_port, true, true);

#if defined Q_OS_UNIX
    if (!serial_port.isEmpty() && is_j2534 == "OpenPort 2.0")
#else
    if (!serial_port.isEmpty())
#endif
    {
        reset_connection();
        if (checked_release_failed) return {};
        //use_openport2_adapter = true;

        J2534_is_denso_dsti = serial_port.contains("DST-i");

#if defined(_WIN32) || defined(WIN32) || defined (_WIN64) || defined (WIN64)
        // Use the selected registered path, never a same-named DLL from the CWD.
        const QString installedDllName = installed_drivers.value(serial_port);
        long result = STATUS_ERROR;
        if (!installedDllName.isEmpty()) {
            emit LOG_D("Opening J2534: " + installedDllName, true, true);
            j2534->setDllName(installedDllName.toLocal8Bit().constData());
            result = init_j2534_connection();
        }
#else
        long result = init_j2534_connection();
#endif

        if (result == STATUS_SUCCESS)
        {
            emit LOG_D("J2534: Interface opened succesfully!", true, true);
            use_openport2_adapter = true;
            J2534_init_ok = true;
            j2534->J2534_init_ok = true;
            openedSerialPort = serial_port;
        }
        else
        {
            emit LOG_D("J2534: Failed to open interface!", true, true);
            use_openport2_adapter = false;
            reset_connection();
            if (checked_release_failed) return {};
#if defined(_WIN32)
            if (installed_drivers.contains(serial_port))
                return {};
#endif
        }
    }
    if (!use_openport2_adapter && openedSerialPort != serial_port)
    {
        emit LOG_D("Testing serial interface, please wait...", true, true);
        //close_serial_port();

        serial_port = serial_port.split(" - ").at(0);
#if defined Q_OS_UNIX
            //serial_port = serial_port_prefix_linux + serial_port;
#elif defined Q_OS_WIN32
            //serial_port = serial_port_prefix_win + serial_port;
#endif

        if (!(serial->isOpen() && serial->isWritable())){
            serial->setPortName(serial_port);
            serial->setBaudRate(serial_port_baudrate.toDouble());
            serial->setDataBits(QSerialPort::Data8);
            serial->setStopBits(QSerialPort::OneStop);
            //serial->setParity(QSerialPort::EvenParity);
            serial->setParity((QSerialPort::Parity)serial_port_parity);
            serial->setFlowControl(QSerialPort::NoFlowControl);

            if (serial->open(QIODevice::ReadWrite)){
                //serial->setDataTerminalReady(setDataTerminalReady);
                //serial->setRequestToSend(setRequestToSend);
                serial->clearError();
                serial->clear();
                serial->flush();
                openedSerialPort = serial_port;
                //connect(serial, SIGNAL(readyRead()), this, SLOT(ReadSerialDataSlot()), Qt::DirectConnection);
                qRegisterMetaType<QSerialPort::SerialPortError>();
                connect(serial, SIGNAL(errorOccurred(QSerialPort::SerialPortError)), this, SLOT(handle_error(QSerialPort::SerialPortError)), Qt::UniqueConnection);

                emit LOG_D("Serial port '" + serial_port + "' is open at baudrate " + serial_port_baudrate, true, true);
                return openedSerialPort;
            }
            else
            {
                emit LOG_E("Couldn't open serial port '" + serial_port + "'", true, true);
                return NULL;
            }

        }
        else{
            emit LOG_D("Serial port '" + serial_port + "' is already opened", true, true);
            return openedSerialPort;
        }
    }

    return openedSerialPort;
}

QString SerialPortActionsDirect::checked_open_error(const QString &stage, long status)
{
    QString message = stage + tr(" failed (J2534 status 0x%1).").arg(static_cast<unsigned long>(status), 0, 16);
    if (status == ERR_DEVICE_IN_USE || status == ERR_CHANNEL_IN_USE)
        message += tr(" Adapter is in use. Close the application using it and retry.");
    else if (status == ERR_DEVICE_NOT_CONNECTED)
        message += tr(" Adapter is not connected.");
    else
        message += tr(" Adapter unavailable; check the driver, cable and other applications.");
    char detail[512] = {};
    if (j2534->PassThruGetLastError(detail) == STATUS_NOERROR && detail[0])
    {
        detail[sizeof(detail) - 1] = 0;
        message += " " + QString::fromLocal8Bit(detail);
    }
    return message;
}

bool SerialPortActionsDirect::open_serial_port_checked(QString &error)
{
    error.clear();
    if (serial_port_list.size() != 1 || serial_port_list.first().isEmpty())
    {
        error = tr("Select one interface.");
        return false;
    }
    if (checked_release_failed)
    {
        error = tr("Previous adapter release failed. Resolve the driver error and restart FastECU before retrying.");
        return false;
    }
    if (is_serial_port_open() || J2534_open_ok)
    {
        error = tr("An interface connection is already active.");
        return false;
    }
    const QString selected = serial_port_list.first();
#if defined Q_OS_WIN32
    serial_port = serial_port_prefix_win + selected;
    const bool j2534Selected = installed_drivers.contains(serial_port);
#else
    serial_port = serial_port_prefix_linux + selected.section(" - ", 0, 0);
    const bool j2534Selected = selected.section(" - ", 1, 1) == "OpenPort 2.0";
#endif
    if (j2534Selected)
    {
        J2534_is_denso_dsti = serial_port.contains("DST-i");
#if defined Q_OS_WIN32
        const QByteArray dll = installed_drivers.value(serial_port).toLocal8Bit();
        // The current native J2534 wrapper has a fixed 256-byte path buffer.
        if (dll.isEmpty() || dll.size() >= 256 || dll.contains('\0'))
        {
            error = tr("Invalid registered J2534 library path.");
            return false;
        }
        j2534->disable();
        j2534->setDllName(dll.constData());
#else
        // The OS serial open acquires the OpenPort on Linux. No plain serial fallback.
        if (j2534->open_serial_port(serial_port) != serial_port)
        {
            error = tr("OpenPort could not be opened (possibly in use or permission denied).");
            return false;
        }
#endif
        if (!j2534->init())
        {
            error = tr("Unable to load the selected J2534 driver.");
#if defined Q_OS_UNIX
            j2534->close_serial_port();
#else
            j2534->disable();
#endif
            return false;
        }
        // This is the actual acquisition, not an open/close availability probe.
        unsigned long acquiredID = 0;
        long status = j2534->PassThruOpen(nullptr, &acquiredID);
        if (status != STATUS_NOERROR)
        {
            error = checked_open_error("PassThruOpen", status);
#if defined Q_OS_UNIX
            j2534->close_serial_port();
#else
            j2534->disable();
#endif
            // No device ID was acquired, so do not call PassThruClose/Disconnect.
            return false;
        }
        devID = acquiredID;
        J2534_open_ok = true;
        const bool can = is_can_connection || is_iso15765_connection;
        const int connectResult = can ? set_j2534_can(&status) : set_j2534_iso9141(&status);
        if (connectResult == STATUS_SUCCESS)
        {
            J2534_connect_ok = true;
            const int timingResult = can ? set_j2534_can_timings() : set_j2534_iso9141_timings();
            if (timingResult == STATUS_SUCCESS)
            {
                const int filterResult = can ? set_j2534_can_filters() : set_j2534_iso9141_filters();
                if (filterResult == STATUS_SUCCESS)
                {
                    use_openport2_adapter = true;
                    J2534_init_ok = true;
                    j2534->J2534_init_ok = true;
                    openedSerialPort = serial_port;
                    return true;
                }
                error = tr("J2534 filter configuration failed; no diagnostic exchange started.");
            }
            else error = tr("J2534 timing configuration failed; no diagnostic exchange started.");
        }
        else error = checked_open_error("PassThruConnect", status);
        // Only release the handles actually acquired above.
        if (!release_serial_port_checked()) error += tr(" Adapter release failed; resolve the driver error before retrying.");
        return false;
    }
    if (is_can_connection || is_iso15765_connection)
    {
        error = tr("CAN requires a compatible J2534 interface.");
        return false;
    }
    // A generic serial port is acquired once. QSerialPort reports open/permission errors.
#if defined Q_OS_WIN32
    serial_port = serial_port_prefix_win + selected.section(" - ", 0, 0);
#endif
    const QSignalBlocker block(serial); // do not run the legacy reset slot during open
    serial->setPortName(serial_port);
    serial->setBaudRate(serial_port_baudrate.toInt());
    serial->setDataBits(QSerialPort::Data8);
    serial->setStopBits(QSerialPort::OneStop);
    serial->setParity(static_cast<QSerialPort::Parity>(serial_port_parity));
    serial->setFlowControl(QSerialPort::NoFlowControl);
    if (!serial->open(QIODevice::ReadWrite))
    {
        error = tr("Serial interface unavailable (possibly in use): ") + serial->errorString();
        return false;
    }
    use_openport2_adapter = false;
    openedSerialPort = serial_port;
    return true;
}

bool SerialPortActionsDirect::release_serial_port_checked()
{
    // A guarded/no-op reset must not be mistaken for successful release.
    if (j2534_read_active || (checked_release_failed && !J2534_open_ok)) return false;
    last_release_ok = false;
    reset_connection();
    const bool released = last_release_ok && !is_serial_port_open();
    checked_release_failed = !released;
    return released;
}

void SerialPortActionsDirect::reset_connection()
{
    if (j2534_read_active)
        return;
    // An idle reset cannot prove that a previously lost handle was released.
    if (checked_release_failed && !J2534_open_ok) {
        last_release_ok = false;
        return;
    }
    close_j2534_serial_port();
    close_serial_port();
    checked_release_failed = !last_release_ok || is_serial_port_open();
    delay(250);
}

void SerialPortActionsDirect::close_serial_port()
{
    if (j2534_read_active)
        return;
    if (serial->isOpen())
    {
        serial->close();
        openedSerialPort.clear();
    }
}

void SerialPortActionsDirect::close_j2534_serial_port()
{
    if (j2534_read_active)
        return;
    // A legacy session can outlive a failed bridge. A dead IPC channel
    // alone does not confirm that the helper has released the device.
    if (J2534_open_ok || J2534_init_ok || j2534->is_serial_port_open())
    {
        // The terminal records partial acquisition. Never disconnect a channel
        // that failed to open. Preserve the legacy close path for other callers.
        bool j2534_disconnect_ok = J2534_open_ok && !J2534_connect_ok;
        bool j2534_close_ok = false;
        for (int i = 0; !j2534_disconnect_ok && i < (J2534_open_ok ? 1 : 5); i++)
        {
            if (!j2534->PassThruDisconnect(chanID))
            {
                j2534_disconnect_ok = true;
                break;
            }
            delay(100);
        }
        if (!j2534_disconnect_ok)
            emit LOG_D("J2534 interface disconnect failed!", true, true);
        else
            emit LOG_D("J2534 interface disconnected succesfully!", true, true);
        for (int i = 0; i < (J2534_open_ok ? 1 : 5); i++)
        {
            const long status = j2534->PassThruClose(devID);
            if (status == STATUS_NOERROR
#if defined Q_OS_WIN32
                || (J2534_open_ok && status == ERR_INVALID_DEVICE_ID)
#endif
            )
            {
                j2534_close_ok = true;
                break;
            }
            delay(100);
        }
        if (!j2534_close_ok)
            emit LOG_D("J2534 interface close failed!", true, true);
        else
            emit LOG_D("J2534 interface closed succesfully!", true, true);
        // A successful device close also retires a stale channel after sleep.
        // For a failed bridge call require proof that our own DLL host exited.
#if defined Q_OS_WIN32
        if (!j2534_close_ok && j2534->usesBridge())
            j2534_close_ok = j2534->stopBridgeAndConfirm();
        if (!j2534_close_ok)
        {
            // Legacy ROM sessions also own devID. Retain only unclosed handles
            // for a later explicit release, including a partial checked open.
            J2534_open_ok = true;
            J2534_connect_ok = !j2534_disconnect_ok;
            checked_release_failed = true;
            J2534_init_ok = j2534->J2534_init_ok = false;
            last_release_ok = false;
            return;
        }
#endif
        last_release_ok = j2534_close_ok;
    }
    else last_release_ok = true;
#if defined Q_OS_UNIX
    // Close only our OS serial handle, including incomplete initialization.
    if (j2534->is_serial_port_open()) j2534->close_serial_port();
#else
    if (J2534_open_ok) j2534->disable();
#endif
    use_openport2_adapter = false;
    J2534_open_ok = false;
    J2534_get_version_ok = false;
    J2534_connect_ok = false;
    J2534_timing_ok = false;
    J2534_filters_ok = false;
    J2534_init_ok = false;
    j2534->J2534_init_ok = false;
    openedSerialPort.clear();
    char dllName[256] = {};
    j2534->getDllName(dllName);
    delete j2534;
    // Install the replacement before pumping events: no dangling driver pointer.
    j2534 = new J2534();
    j2534->setDllName(dllName);
#if defined Q_OS_UNIX
    QObject::connect(j2534, &J2534::LOG_E, this, &SerialPortActionsDirect::LOG_E);
    QObject::connect(j2534, &J2534::LOG_W, this, &SerialPortActionsDirect::LOG_W);
    QObject::connect(j2534, &J2534::LOG_I, this, &SerialPortActionsDirect::LOG_I);
    QObject::connect(j2534, &J2534::LOG_D, this, &SerialPortActionsDirect::LOG_D);
#endif
    delay(100);
}

QByteArray SerialPortActionsDirect::set_error()
{
    QByteArray received;

    received.append((uint8_t)0x80);
    received.append((uint8_t)0xf0);
    received.append((uint8_t)0x10);
    received.append((uint8_t)0x03);
    received.append((uint8_t)0x7f);
    received.append((uint8_t)0x00);
    received.append((uint8_t)0x13);

    return received;
}

QByteArray SerialPortActionsDirect::read_serial_obd_data(uint16_t timeout)
{
    last_receive_error = false;
    QByteArray received;

    if (is_serial_port_open())
    {
        if (use_openport2_adapter)
        {
            received = read_past_response_pending(read_j2534_data(timeout), timeout);
            return received;
        }

        //emit LOG_D("Check bytes available", true, true);
        QTime dieTime = QTime::currentTime().addMSecs(timeout);
        while (!serial->bytesAvailable() && QTime::currentTime() < dieTime)
        {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
        }
        //emit LOG_D("Byte(s) available or timeout", true, true);
        if (serial->bytesAvailable())
        {
            //emit LOG_D("Byte(s) available", true, true);
            QTime intervalTime = QTime::currentTime().addMSecs(_P1_MAX);
            while (QTime::currentTime() < dieTime)
            {
                if (serial->bytesAvailable())
                {
                    //emit LOG_D("Byte available", true, true);
                    received.append(serial->read(1));
                    intervalTime = QTime::currentTime().addMSecs(_P1_MAX);
                }
                if (intervalTime < QTime::currentTime())
                {
                    //emit LOG_D("Byte timeout", true, true);
                    break;
                }
                QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
            }
            //if (QTime::currentTime() > dieTime)
            //    emit LOG_D("Message timeout", true, true);
        }
    }
    return received;
}

QByteArray SerialPortActionsDirect::read_past_response_pending(QByteArray received, unsigned long timeout)
{
    if (raw_iso15765_replies || last_receive_error || !is_iso15765_connection || is_can_connection)
        return received;
    QElapsedTimer timer;
    timer.start();
    while (received.length() > 6 && (uint8_t)received.at(4) == 0x7F && (uint8_t)received.at(6) == 0x78)
    {
        const qint64 left = 10000 - timer.elapsed();
        if (left <= 0)
            break;
        received = read_j2534_data((unsigned long)qMin<qint64>(left, qMax<qint64>((qint64)timeout, 5000)));
    }
    return received;
}

QByteArray SerialPortActionsDirect::read_serial_data(uint16_t timeout)
{
    last_receive_error = false;
    QByteArray received;
    QByteArray req_bytes;
    uint32_t msglen = 0;

    if (is_serial_port_open())
    {
        if (use_openport2_adapter)
        {
            received = read_past_response_pending(read_j2534_data(timeout), timeout);
            return received;
        }

        //emit LOG_D("Check if bytes available", true, true);
        received.clear();
        QTime dieTime = QTime::currentTime().addMSecs(timeout);
        while (!serial->bytesAvailable() && QTime::currentTime() < dieTime)
        {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
        }
        if (serial->bytesAvailable())
        {
            QByteArray error_bytes;
            while (received.length() < 4 && QTime::currentTime() < dieTime)
            {
                while (serial->bytesAvailable() && received.length() < 4)
                    received.append(serial->read(1));
                if (!is_iso14230_connection)
                {
                    //emit LOG_D("Check for valid header", true, true);
                    error_bytes.clear();
                    while (received.length() > 2 && !received.startsWith("\xbe\xef") && !received.startsWith("\x80\xf0\x10") && !received.startsWith("\x80\xf0\x01"))
                    {
                        error_bytes.append(received.mid(0, 1));
                        received.remove(0, 1);
                    }
                    //emit LOG_D("Error bytes length: " + QString::number(error_bytes.length()) + " : " + parse_message_to_hex(error_bytes), true, true);
                }
                QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
            }
            //emit LOG_D("1. Response (header): " + parse_message_to_hex(received), true, true);
            if (received.length() >= 4)
            {
                if (is_iso14230_connection)
                {
                    //emit LOG_D("Read with ISO14230", true, true);

                    if (received.at(0) & 0x3f)
                    {
                        msglen = (received.at(0) & 0x3f); // Byte in index 3 is payload, no +1 for checksum
                    }
                    else
                        msglen = (uint8_t)received.at(3) + 1; // +1 for checksum
                }
                else if (!is_iso14230_connection)
                {
                    if (received.startsWith("\xbe\xef"))
                        msglen = ((uint8_t)received.at(2) << 8) + (uint8_t)received.at(3) + 1; // +1 for checksum
                    if (received.startsWith("\x80\xf0"))
                        msglen = (uint8_t)received.at(3) + 1; // +1 for checksum
                }
                while ((uint32_t)req_bytes.length() < msglen && QTime::currentTime() < dieTime)
                {
                    while (serial->bytesAvailable() && (uint32_t)req_bytes.length() < msglen)
                        req_bytes.append(serial->read(1));
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
                }
            }
            //emit LOG_D("2. Response (payload): " + parse_message_to_hex(req_bytes), true, true);
        }
        if (!received.length())
        {
            //emit LOG_D("No message received!", true, true);
        }
        else if (received.length() < 4 || (received.length() && (uint32_t)req_bytes.length() < msglen))
        {
            received.insert(0, set_error());
            received.append(req_bytes);
            //emit LOG_D("Message too short: " + parse_message_to_hex(received), true, true);
            return received;
        }
        received.append(req_bytes);
        //emit LOG_D("3. Response (full): " + parse_message_to_hex(received), true, true);

        return received;
    }
    return received;
}

QByteArray SerialPortActionsDirect::write_serial_data(QByteArray output)
{
    QByteArray received;
    QByteArray msg;

    msg.append((uint8_t)0x00);

    if (is_serial_port_open())
    {
        if (add_ssm_header)
            output = append_ssm_header(output);
        else if (add_iso9141_header)
            output = append_iso9141_header(output);
        else if (add_iso14230_header)
            output = append_iso14230_header(output);

        if (use_openport2_adapter)
        {
            write_j2534_data(output);
            return STATUS_SUCCESS;
        }

        while (serial->bytesAvailable())
            received.append(serial->readAll());

        for (int i = 0; i < output.length(); i++)
        {
            msg[0] = output.at(i);
            serial->write(msg, 1);
        }
        received.clear();
        return STATUS_SUCCESS;
    }
    return STATUS_SUCCESS;
}

QByteArray SerialPortActionsDirect::write_serial_data_echo_check(QByteArray output)
{
    QByteArray received;
    QByteArray msg;

    msg.append((uint8_t)0x00);

    if (is_serial_port_open())
    {
        if (add_ssm_header)
            output = append_ssm_header(output);
        else if (add_iso9141_header)
            output = append_iso9141_header(output);
        else if (add_iso14230_header)
            output = append_iso14230_header(output);

        if (use_openport2_adapter)
        {
            write_j2534_data(output);
            return STATUS_SUCCESS;
        }

        while (serial->bytesAvailable())
            received.append(serial->readAll());

        received.clear();
        for (int i = 0; i < output.length(); i++)
        {
            msg[0] = output.at(i);
            serial->write(msg, 1);
            // Add serial echo read during transmit to speed up a little
            if (serial->bytesAvailable())
                received.append(serial->read(1));
        }
        QTime dieTime = QTime::currentTime().addMSecs(echo_check_timout);
        while (received.length() < output.length() && (QTime::currentTime() < dieTime))
        {
            while (serial->bytesAvailable() && received.length() < output.length())
            {
                dieTime = QTime::currentTime().addMSecs(echo_check_timout);
                received.append(serial->read(1));
            }
            QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
        }
        if (received.length() < output.length())
            emit LOG_D("Write serial data echo read failed!", true, true);

        received.clear();
        return STATUS_SUCCESS;
    }
    return STATUS_SUCCESS;
}

// Optional 11-bit ISO15765 route. Never clear or replace the active logger filter.
bool SerialPortActionsDirect::add_iso15765_filter_checked(uint32_t tx, uint32_t rx)
{
    if (!is_serial_port_open() || !use_openport2_adapter || !J2534_open_ok || !J2534_connect_ok ||
        j2534_read_active || !is_iso15765_connection || protocol != ISO15765 || is_29_bit_id ||
        tx > 0x7ff || rx > 0x7ff || tx == rx)
        return false;
    if (iso15765_flow_filters.contains(rx))
        return iso15765_flow_filters.value(rx) == tx;
    return iso15765_flow_filters.size() < 10 && start_iso15765_flow_filter(tx, rx) == STATUS_SUCCESS;
}

// One prepared frame per checked send. No implicit transport header or retry.
bool SerialPortActionsDirect::write_serial_frame_checked(const QByteArray &frame)
{
    if (!is_serial_port_open() || frame.isEmpty() || frame.size() > PASSTHRU_MSG_DATA_SIZE)
        return false;
    if (use_openport2_adapter && (!J2534_open_ok || !J2534_connect_ok)) return false;
    if (is_can_connection && (frame.size() < 5 || frame.size() > 12)) return false;
    if (is_iso15765_connection && (frame.size() < 5 || frame.size() > 4099)) return false;
#if defined(_WIN32)
    if (use_openport2_adapter)
    {
        PASSTHRU_MSG msg = {};
        msg.ProtocolID = protocol;
        msg.DataSize = static_cast<unsigned long>(frame.size());
        if (is_can_connection || is_iso15765_connection) msg.TxFlags = can_id_flag();
        if (is_iso15765_connection) msg.TxFlags |= ISO15765_FRAME_PAD;
        for (int i = 0; i < frame.size(); ++i)
            msg.Data[i] = static_cast<unsigned char>(frame.at(i));
        unsigned long count = 1;
        const unsigned long timeout = is_iso15765_connection && frame.size() > 11 ? 1000UL : 100UL;
        return j2534->PassThruWriteMsgs(chanID, &msg, &count, timeout) == STATUS_NOERROR && count == 1;
    }
#endif
    if (!use_openport2_adapter)
    {
        // The legacy error slot resets the entire connection synchronously.
        // Terminal owns error handling until the current I/O returns.
        const QSignalBlocker block(serial);
        const auto written = serial->write(frame);
        return written == frame.size() && is_serial_port_open();
    }
    // The legacy Linux OpenPort API does not expose confirmed delivery.
    write_serial_data_echo_check(frame);
    return is_serial_port_open();
}

bool SerialPortActionsDirect::read_serial_frame_checked(uint16_t timeout, QByteArray &frame)
{
    frame.clear();
    if (!is_serial_port_open()) return false;
    if (use_openport2_adapter && (!J2534_open_ok || !J2534_connect_ok)) return false;
#if defined(_WIN32)
    if (use_openport2_adapter)
    {
        PASSTHRU_MSG msg = {};
        unsigned long count = 1;
        const long status = j2534->PassThruReadMsgs(chanID, &msg, &count, timeout);
        if (status == ERR_TIMEOUT || status == ERR_BUFFER_EMPTY) return true;
        if (status != STATUS_NOERROR || count > 1 || msg.DataSize > sizeof(msg.Data)) return false;
        if (!count) return true;
        if (msg.RxStatus & (TX_MSG_TYPE | TX_DONE | START_OF_MESSAGE)) return true;
        if (msg.ProtocolID != protocol || (msg.RxStatus & (ISO15765_PADDING_ERROR | RX_BREAK))) return false;
        if (is_can_connection && (msg.DataSize < 5 || msg.DataSize > 12)) return false;
        if (is_iso15765_connection && (msg.DataSize < 5 || msg.DataSize > 4099)) return false;
        frame = QByteArray(reinterpret_cast<const char *>(msg.Data), static_cast<int>(msg.DataSize));
        return is_serial_port_open();
    }
#endif
    if (use_openport2_adapter)
        frame = read_serial_data(timeout);
    else
    {
        // A short, bounded serial read. The terminal assembles addressed frames
        // across polls instead of using the legacy parser's fixed SSM addresses.
        // In particular, TimeoutError is normal here, not a legacy reset trigger.
        const QSignalBlocker block(serial);
        if (!serial->bytesAvailable() && timeout) serial->waitForReadyRead(timeout);
        if (serial->error() != QSerialPort::NoError && serial->error() != QSerialPort::TimeoutError)
            return false;
        frame = serial->read(PASSTHRU_MSG_DATA_SIZE);
    }
    return is_serial_port_open();
}

QByteArray SerialPortActionsDirect::append_ssm_header(QByteArray output)
{
    uint8_t chk_sum = 0;
    uint8_t msglength = output.length();

    output.insert(0, kline_startbyte);
    output.insert(1, kline_target_id);
    output.insert(2, kline_tester_id);
    output.insert(3, msglength);

    for (int i = 0; i < output.length(); i++)
        chk_sum = chk_sum + output.at(i);

    output.append(chk_sum);

    //LOG_D("Generated iso9141 message: " + parse_message_to_hex(output), true, true);

    return output;
}

QByteArray SerialPortActionsDirect::append_iso9141_header(QByteArray output)
{
    uint8_t chk_sum = 0;

    output.insert(0, kline_startbyte);
    output.insert(1, kline_target_id);
    output.insert(2, kline_tester_id);

    for (int i = 0; i < output.length(); i++)
        chk_sum = chk_sum + output.at(i);

    output.append(chk_sum);

    //LOG_D("Generated iso9141 message: " + parse_message_to_hex(output), true, true);

    return output;
}

QByteArray SerialPortActionsDirect::append_iso14230_header(QByteArray output)
{
    uint8_t chk_sum = 0;
    uint8_t msglength = output.length();

    //emit LOG_D("Adding iso14230 header to message", true, true);

    output.insert(0, kline_startbyte);
    output.insert(1, kline_target_id);
    output.insert(2, kline_tester_id);
    if (msglength < 0x40)
        output[0] = output[0] | msglength;
    else
        output.insert(3, msglength);

    for (int i = 0; i < output.length(); i++)
        chk_sum = chk_sum + output.at(i);

    output.append(chk_sum);

    //LOG_D("Generated iso14230 message: " + parse_message_to_hex(output), true, true);

    return output;
}

int SerialPortActionsDirect::write_j2534_data(QByteArray output)
{
    PASSTHRU_MSG txmsg;
    unsigned long NumMsgs;
    long txMsgLen;

    last_write_status = STATUS_SUCCESS;
    last_write_error.clear();
    if (ensure_iso15765_flow_filter() != STATUS_SUCCESS)
    {
        last_write_status = STATUS_ERROR;
        last_write_error = "the adapter refused the ISO15765 flow control filter for this address";
        return STATUS_ERROR;
    }

    txMsgLen = output.length();
    if (txMsgLen > PASSTHRU_MSG_DATA_SIZE)
        txMsgLen = PASSTHRU_MSG_DATA_SIZE;

    while (txMsgLen > 0)
    {
        txmsg.ProtocolID = protocol;
        txmsg.RxStatus = 0;
        txmsg.TxFlags = 0;
        if (protocol == CAN || protocol == ISO15765)
            txmsg.TxFlags = can_id_flag();
        if (protocol == ISO15765)
            txmsg.TxFlags |= ISO15765_FRAME_PAD;
        txmsg.Timestamp = 0;
        txmsg.DataSize = txMsgLen;
        txmsg.ExtraDataIndex = 0;

        for (long i = 0; i < txMsgLen; i++)
        {
            txmsg.Data[i] = (uint8_t)output.at(i);
        }
        // Indicate that the PASSTHRU_MSG array contains just a single message.
        NumMsgs = 1;

#if defined(_WIN32)
        // A refused send is an error. ERR_TIMEOUT is not: with a 100 ms timeout a long multi-frame message is still being sent when the
        // call returns, and J2534 keeps it queued.
        long write_result = j2534->PassThruWriteMsgs(chanID, &txmsg, &NumMsgs, 100);
        if (write_result != STATUS_NOERROR && write_result != ERR_TIMEOUT)
        {
            char err[512] = {0};
            j2534->PassThruGetLastError(err);
            last_write_status = STATUS_ERROR;
            last_write_error = "J2534 error " + QString::number(write_result) + ": " + QString(err);
            emit LOG_D("Write refused, " + last_write_error, true, true);
            return STATUS_ERROR;
        }
#else
        j2534->PassThruWriteMsgs(chanID, &txmsg, &NumMsgs, 100);
#endif
        //emit LOG_D("Data sent: " + parse_message_to_hex(output);

        output.remove(0, txMsgLen);
        txMsgLen = output.length();
        if (txMsgLen > PASSTHRU_MSG_DATA_SIZE)
            txMsgLen = PASSTHRU_MSG_DATA_SIZE;
    }

    return STATUS_SUCCESS;
}

int SerialPortActionsDirect::send_periodic_j2534_data(QByteArray output, int timeout)
{
    PASSTHRU_MSG txmsg;
    long txMsgLen;

    txMsgLen = output.length();
    if (txMsgLen > PASSTHRU_MSG_DATA_SIZE)
        txMsgLen = PASSTHRU_MSG_DATA_SIZE;

    while (txMsgLen > 0)
    {
        emit LOG_D("Start periodic messages with protocol: " + QString::number(protocol), true, true);
        txmsg.ProtocolID = protocol;
        txmsg.RxStatus = 0;
        txmsg.TxFlags = 0;
        txmsg.Timestamp = 0;
        txmsg.DataSize = txMsgLen;
        txmsg.ExtraDataIndex = 0;

        for (long i = 0; i < txMsgLen; i++)
        {
            txmsg.Data[i] = (uint8_t)output.at(i);
        }
        j2534->PassThruStartPeriodicMsg(chanID, &txmsg, &msgID, timeout);
        output.remove(0, txMsgLen);
        txMsgLen = output.length();
        if (txMsgLen > PASSTHRU_MSG_DATA_SIZE)
            txMsgLen = PASSTHRU_MSG_DATA_SIZE;
    }

    delay(10);

    emit LOG_D("Start periodic message chanID: " + QString::number(chanID) + " and msgID: " + QString::number(msgID), true, true);

    return STATUS_SUCCESS;
}

int SerialPortActionsDirect::stop_periodic_j2534_data()
{
    emit LOG_D("Stop periodic message chanID: " + QString::number(chanID) + " and msgID: " + QString::number(msgID), true, true);
    j2534->PassThruStopPeriodicMsg(chanID, msgID);
    delay(10);
    //j2534->PassThruReadMsgs(chanID, &rxmsg, &numRxMsg, timeout);

    return STATUS_SUCCESS;
}

bool SerialPortActionsDirect::get_is_tx_done()
{
#if defined Q_OS_UNIX
    return j2534->get_is_tx_done();
#else
    // The Windows J2534 DLL has no TX-done flag; report done so callers never wait on it
    return true;
#endif
}

QByteArray SerialPortActionsDirect::read_j2534_data(unsigned long timeout)
{
#if defined(_WIN32)
    if (j2534_read_active)
    {
        last_receive_error = true;
        return {};
    }
    if (responsive_j2534_reads && is_iso15765_connection && !is_can_connection)
    {
        QScopedValueRollback<bool> readGuard(j2534_read_active, true);
        // Keep the synchronous transport contract (one read at a time), but
        // dispatch paint/timer events during short waits. Do not dispatch user
        // commands while an IPC transaction is still in flight.
        const auto idle = []() {
            if (QCoreApplication::instance() &&
                QThread::currentThread() == QCoreApplication::instance()->thread())
            {
                // Do not run timers or queued transport slots with an IPC
                // request in flight. Handle only widget updates and paint.
                QCoreApplication::sendPostedEvents(nullptr, QEvent::UpdateRequest);
                MSG msg;
                if (PeekMessageW(&msg, nullptr, WM_PAINT, WM_PAINT, PM_REMOVE))
                    DispatchMessageW(&msg);
            }
        };
        const auto betweenReads = []() {
            if (QCoreApplication::instance() &&
                QThread::currentThread() == QCoreApplication::instance()->thread())
                QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents |
                                                QEventLoop::ExcludeSocketNotifiers, 1);
        };
        QElapsedTimer timer;
        timer.start();
        const unsigned long sliceMs = 50;
        bool first = true;
        for (;;)
        {
            const auto remaining = static_cast<qint64>(timeout) - timer.elapsed();
            if (!first && remaining <= 0)
                return {};
            first = false;
            const auto slice = remaining <= 0 ? 0UL :
                qMin(sliceMs, static_cast<unsigned long>(remaining));
            PASSTHRU_MSG message = {};
            unsigned long count = 1;
            const auto before = timer.elapsed();
            const long status = j2534->PassThruReadMsgs(chanID, &message, &count, slice, idle);
            betweenReads();
            if (status == STATUS_NOERROR && count > 1)
            {
                last_receive_error = true;
                emit LOG_E("J2534 read: invalid message count", true, true);
                return {};
            }
            if (status == STATUS_NOERROR && count == 1)
            {
                if (message.DataSize > sizeof(message.Data))
                {
                    last_receive_error = true;
                    emit LOG_E("J2534 read: invalid message size", true, true);
                    return {};
                }
                // Notification/echo frames are not diagnostic responses. A
                // fresh driver call uses only the remaining overall budget.
                if (!(message.RxStatus & (TX_DONE | START_OF_MESSAGE | TX_MSG_TYPE)) && message.DataSize)
                {
                    // Do not drop an already received frame because IPC or OS
                    // scheduling consumed a few milliseconds beyond the slice.
                    return QByteArray(reinterpret_cast<const char *>(message.Data),
                                      static_cast<int>(message.DataSize));
                }
            }
            else if (status != STATUS_NOERROR && status != ERR_TIMEOUT && status != ERR_BUFFER_EMPTY)
            {
                last_receive_error = true;
                emit LOG_E("J2534 read error: " + QString::number(status), true, true);
                return {};
            }
            if (!timeout || timer.elapsed() >= static_cast<qint64>(timeout))
                return {};
            // Some drivers return BUFFER_EMPTY immediately. Avoid spinning.
            if (timer.elapsed() == before)
                QThread::msleep(1);
        }
    }
#endif
    PASSTHRU_MSG rxmsg = {};
    unsigned long numRxMsg;
    QByteArray received;

    received.clear();

    rxmsg.DataSize = 0;
    numRxMsg = 1;

    if(j2534->PassThruReadMsgs(chanID, &rxmsg, &numRxMsg, timeout))
        goto exit;

#if defined(_WIN32)
    if (numRxMsg == 1 && rxmsg.DataSize <= sizeof(rxmsg.Data))
#else
    if (numRxMsg)
#endif
    {
        //dump_msg(&rxmsg);

        if (is_can_connection)
        {
            for (unsigned long i = 0; i < rxmsg.DataSize; i++)
                received.append((uint8_t)rxmsg.Data[i]);
        }
        else
        {
            if (rxmsg.RxStatus & TX_DONE){
                rxmsg.DataSize = 0;
                rxmsg.Data[0] = 0x00;
#if defined(_WIN32)
                numRxMsg = 1;
                if (j2534->PassThruReadMsgs(chanID, &rxmsg, &numRxMsg, timeout) || numRxMsg != 1 || rxmsg.DataSize > sizeof(rxmsg.Data))
                    goto exit;
#else
                j2534->PassThruReadMsgs(chanID, &rxmsg, &numRxMsg, timeout);
#endif
            }
            if (rxmsg.RxStatus & START_OF_MESSAGE){
#if defined(_WIN32)
                numRxMsg = 1;
                if (j2534->PassThruReadMsgs(chanID, &rxmsg, &numRxMsg, timeout) || numRxMsg != 1 || rxmsg.DataSize > sizeof(rxmsg.Data))
                    goto exit;
#else
                j2534->PassThruReadMsgs(chanID, &rxmsg, &numRxMsg, timeout);
#endif
            }
            if (rxmsg.RxStatus & RX_MSG_END_IND){
            }
            for (unsigned long i = 0; i < rxmsg.DataSize; i++)
                received.append((uint8_t)rxmsg.Data[i]);
        }
    }
exit:
    return received;
}

int SerialPortActionsDirect::set_j2534_ioctl(unsigned long parameter, int value)
{
    // Set timeouts etc.
    SCONFIG_LIST scl;
    SCONFIG scp[1] = {{parameter,0}};
    scl.NumOfParams = 1;
    scp[0].Value = value;
    scl.ConfigPtr = scp;
    if (j2534->PassThruIoctl(chanID,SET_CONFIG,&scl,NULL))
    {
        reportJ2534Error();
        return STATUS_ERROR;
    }
    else
    {
        //emit LOG_D("Set timings OK";
    }

    return STATUS_SUCCESS;
}

unsigned long SerialPortActionsDirect::read_vbatt()
{
    if (use_openport2_adapter)
    {
        if (j2534->PassThruIoctl(chanID,READ_VBATT,NULL,&vBatt))
        {
            reportJ2534Error();
            return STATUS_ERROR;
        }
        //emit LOG_D("Batt: " + QString::number(vBatt / 1000.0) + " V", true, true);

        return vBatt;

    }
    else
    {
        //emit LOG_D("Adapter does not support reading voltage", true, true);
        return STATUS_SUCCESS;
    }

    return STATUS_SUCCESS;
}

void SerialPortActionsDirect::dump_msg(PASSTHRU_MSG* msg)
{
    QByteArray datamsg;

    if (msg->RxStatus & START_OF_MESSAGE)
        return; // skip

    datamsg.clear();
    for (unsigned int i = 0; i < msg->DataSize; i++)
    {
        datamsg.append(QString("%1 ").arg(msg->Data[i],2,16,QLatin1Char('0')).toUtf8());
    }
    //emit LOG_D("Timestamp: " + msg->Timestamp << "msg length: " + msg->DataSize << "msg: " + datamsg;
}

bool SerialPortActionsDirect::get_serial_num(char* serial)
{
    struct
    {
        unsigned int length;
        unsigned int svcid;
        unsigned short infosvcid;

    } inbuf;

    struct
    {
        unsigned int length;
        unsigned char data[256];
    } outbuf = {};

    inbuf.length = 2;
    inbuf.svcid = 5; // info
    inbuf.infosvcid = 1; // serial

    Q_UNUSED(inbuf) // kept for the disabled vendor serial-number IOCTL below
    outbuf.length = sizeof(outbuf.data) - 1;
/*
    if (j2534->PassThruIoctl(devID,TX_IOCTL_APP_SERVICE,&inbuf,&outbuf))
    {
        serial[0] = 0;
        return false;
    }
*/
    memcpy(serial,outbuf.data,outbuf.length);
    serial[outbuf.length] = 0;
    return true;
}

int SerialPortActionsDirect::init_j2534_connection()
{
// If Linux, open serial port
#if defined Q_OS_UNIX
    if (j2534->open_serial_port(serial_port) != serial_port)
        return STATUS_ERROR;
#endif

    // Init J2534 connection (in windows, load DLL etc.)
    if (!j2534->init())
    {
        emit LOG_E("INIT: Can't load J2534 DLL.", true, true);
#if defined(_WIN32)
        emit LOG_E(QString::fromLocal8Bit(j2534->getLastError()), true, true);
#endif
        return STATUS_ERROR;
    }
    else
    {
#if defined(_WIN32)
        emit LOG_D(j2534->usesBridge() ? "INIT: J2534 x86 helper ready." : "INIT: Native J2534 DLL loaded.", true, true);
#else
        emit LOG_D("INIT: J2534 DLL loaded.", true, true);
#endif
    }

    devID++;
    // Open J2534 connection
    if (j2534->PassThruOpen(NULL, &devID))
    {
#if defined Q_OS_UNIX
        j2534->close_serial_port();
#endif
        reportJ2534Error();
        return STATUS_ERROR;
    }
    else
    {
#if defined Q_OS_UNIX
        emit LOG_D("INIT: J2534 opened with devID: " + QString::number(devID), true, true);
#endif
    }

    // Get J2534 adapter and driver version numbers
    char strApiVersion[256] = {};
    char strDllVersion[256] = {};
    char strFirmwareVersion[256] = {};
    char strSerial[256] = {};

    if (j2534->PassThruReadVersion(strApiVersion, strDllVersion, strFirmwareVersion, devID))
    {
        reportJ2534Error();
#if defined(_WIN32)
        j2534->PassThruClose(devID);
#endif
        return STATUS_ERROR;
    }

    if (!get_serial_num(strSerial))
    {
        reportJ2534Error();
#if defined(_WIN32)
        j2534->PassThruClose(devID);
#endif
        return STATUS_ERROR;
    }

    emit LOG_D("J2534 API Version: " + QString(strApiVersion), true, true);
    emit LOG_D("J2534 DLL Version: " + QString(strDllVersion), true, true);
    emit LOG_D("Device Firmware Version: " + QString(strFirmwareVersion), true, true);
    emit LOG_D("Device Serial Number: " + parse_message_to_hex(strSerial), true, true);

#if defined(_WIN32)
    // A helper failure must not be reported as a ready channel.
    const bool can = is_iso15765_connection || is_can_connection;
    const int connected = can ? set_j2534_can() : set_j2534_iso9141();
    if (connected != STATUS_SUCCESS) {
        j2534->PassThruClose(devID);
        return STATUS_ERROR;
    }
    if ((can ? set_j2534_can_timings() : set_j2534_iso9141_timings()) != STATUS_SUCCESS ||
        (can ? set_j2534_can_filters() : set_j2534_iso9141_filters()) != STATUS_SUCCESS) {
        j2534->PassThruDisconnect(chanID);
        j2534->PassThruClose(devID);
        return STATUS_ERROR;
    }
    emit LOG_D(is_iso15765_connection ? "ISO15765 init ready" : (can ? "CAN init ready" : "K-Line init ready"), true, true);
#else
    // Create J2534 to device connections
    if (is_iso15765_connection)
    {
        set_j2534_can();
        set_j2534_can_timings();
        set_j2534_can_filters();
        emit LOG_D("ISO15765 init ready", true, true);
    }
    else if (is_can_connection)
    {
        set_j2534_can();
        set_j2534_can_timings();
        set_j2534_can_filters();
        emit LOG_D("CAN init ready", true, true);
    }
    else
    {
        set_j2534_iso9141();
        set_j2534_iso9141_timings();
        set_j2534_iso9141_filters();
        emit LOG_D("K-Line init ready", true, true);
    }

#endif

    return STATUS_SUCCESS;
}

unsigned long SerialPortActionsDirect::can_id_flag()
{
    /* Returns CAN_29BIT_ID when extended (29-bit) identifiers must be used.
     * Explicit flag wins; otherwise auto-detect: any ID above the 11-bit
     * range (0x7FF) can only be carried by an extended identifier.
     * This keeps 11-bit targets (e.g. FBL 0x7E0/0x7E8) on standard IDs. */
    if (is_29_bit_id)
        return CAN_29BIT_ID;

    if (is_iso15765_connection)
    {
        if (iso15765_source_address > 0x7FF || iso15765_destination_address > 0x7FF)
            return CAN_29BIT_ID;
    }
    else if (is_can_connection)
    {
        if (can_source_address > 0x7FF || can_destination_address > 0x7FF)
            return CAN_29BIT_ID;
    }

    return 0;
}

int SerialPortActionsDirect::set_j2534_can(long *connectionStatus)
{
    if (is_can_connection)
    {
        emit LOG_D("Set CAN flags", true, true);
        protocol = CAN;
        flags = can_id_flag();
    }
    else if (is_iso15765_connection)
    {
        emit LOG_D("Set iso15765 flags", true, true);
        protocol = ISO15765;
        flags = can_id_flag();
    }
    //Denso DST-i hack (must not clear the extended-ID flag: an
    //11-bit connect would make 29-bit targets unreachable)
    if (J2534_is_denso_dsti && protocol == ISO15765 && !(flags & CAN_29BIT_ID))
    {
        flags = 0;
    }

    if (flags & CAN_29BIT_ID)
        emit LOG_D("Using extended 29-bit CAN identifiers", true, true);
    else
        emit LOG_D("Using standard 11-bit CAN identifiers", true, true);
    baudrate = can_speed.toUInt();
    // use ISO9141_NO_CHECKSUM to disable checksumming on both tx and rx messages
    const long status = j2534->PassThruConnect(devID, protocol, flags, baudrate, &chanID);
    if (connectionStatus) *connectionStatus = status;
    if (status != STATUS_NOERROR)
    {
        if (!connectionStatus) reportJ2534Error();
        return STATUS_ERROR;
    }
    else
    {
#if defined Q_OS_UNIX
        chanID = protocol;
#endif
        //emit LOG_D("Connected: " + devID << protocol << baudrate << chanID;
    }

    return STATUS_SUCCESS;
}

int SerialPortActionsDirect::unset_j2534_can()
{
    if (j2534->PassThruDisconnect(chanID))
    {
        reportJ2534Error();
        return STATUS_ERROR;
    }

    return STATUS_SUCCESS;
}

int SerialPortActionsDirect::set_j2534_can_timings()
{
    // Set timeouts etc.
    if (is_can_connection)
        emit LOG_D("Set CAN timings", true, true);
    else if (is_iso15765_connection)
        emit LOG_D("Set iso15765 timings", true, true);
    SCONFIG_LIST scl;
    SCONFIG scp[] = {{LOOPBACK, 0}};
    scl.NumOfParams = ARRAYSIZE(scp);
    scl.ConfigPtr = scp;
    if (j2534->PassThruIoctl(chanID,SET_CONFIG,&scl,NULL))
    {
        reportJ2534Error();
        return STATUS_ERROR;
    }
    else
    {
        //emit LOG_D("Set timings OK";
    }

    return STATUS_SUCCESS;
}

int SerialPortActionsDirect::set_j2534_can_filters()
{
    // now setup the filter(s)
    PASSTHRU_MSG txmsg;
    PASSTHRU_MSG msgMask, msgPattern;
    unsigned long msgId;

    if (!J2534_open_ok)
        j2534->PassThruIoctl(chanID, CLEAR_MSG_FILTERS, NULL, NULL);

    if (is_can_connection)
    {
        emit LOG_D("Set CAN filters", true, true);
        txmsg.ProtocolID = protocol;
        txmsg.RxStatus = 0;
        txmsg.TxFlags = can_id_flag();
        txmsg.Timestamp = 0;
        txmsg.DataSize = 4;
        txmsg.ExtraDataIndex = 0;

        msgMask = msgPattern = txmsg;
        memset(msgMask.Data, 0xFF, txmsg.DataSize);
        memset(msgPattern.Data, 0xFF, txmsg.DataSize);

        msgPattern.Data[0] = (can_destination_address >> 24) & 0xFF;
        msgPattern.Data[1] = (can_destination_address >> 16) & 0xFF;
        msgPattern.Data[2] = (can_destination_address >> 8) & 0xFF;
        msgPattern.Data[3] = (can_destination_address & 0xFF);

        if (j2534->PassThruStartMsgFilter(chanID, PASS_FILTER, &msgMask, &msgPattern, NULL, &msgId))
        {
            reportJ2534Error();
            return STATUS_ERROR;
        }
    }
    else if (is_iso15765_connection)
    {
        emit LOG_D("Set iso15765 filters", true, true);
        iso15765_flow_filters.clear();
        if (start_iso15765_flow_filter(iso15765_source_address, iso15765_destination_address) != STATUS_SUCCESS)
            return STATUS_ERROR;
    }
    else
        return STATUS_ERROR;

    if (is_can_connection)
        emit LOG_D("CAN filters OK", true, true);
    else if (is_iso15765_connection)
        emit LOG_D("ISO15765 filters OK", true, true);

    return STATUS_SUCCESS;
}

/*
 * One ISO15765 flow control filter: answers from destination_address pass, and the adapter sends their flow control (and our multi-frame
 * requests) on source_address. Remembered in iso15765_flow_filters.
 */
int SerialPortActionsDirect::start_iso15765_flow_filter(uint32_t source_address, uint32_t destination_address)
{
    PASSTHRU_MSG txmsg;
    PASSTHRU_MSG msgMask, msgPattern, msgFlow;
    unsigned long msgId;

    txmsg.ProtocolID = protocol;
    txmsg.RxStatus = 0;
    txmsg.TxFlags = ISO15765_FRAME_PAD | can_id_flag();
    txmsg.Timestamp = 0;
    txmsg.DataSize = 4;
    txmsg.ExtraDataIndex = 0;
    msgMask = msgPattern = msgFlow = txmsg;
    memset(msgMask.Data, 0xFF, txmsg.DataSize);

    msgPattern.Data[0] = (destination_address >> 24) & 0xFF;
    msgPattern.Data[1] = (destination_address >> 16) & 0xFF;
    msgPattern.Data[2] = (destination_address >> 8) & 0xFF;
    msgPattern.Data[3] = destination_address & 0xFF;
    msgFlow.Data[0] = (source_address >> 24) & 0xFF;
    msgFlow.Data[1] = (source_address >> 16) & 0xFF;
    msgFlow.Data[2] = (source_address >> 8) & 0xFF;
    msgFlow.Data[3] = (source_address & 0xFF);

    if (j2534->PassThruStartMsgFilter(chanID, FLOW_CONTROL_FILTER, &msgMask, &msgPattern, &msgFlow, &msgId))
    {
        reportJ2534Error();
        return STATUS_ERROR;
    }
    iso15765_flow_filters.insert(destination_address, source_address);
    return STATUS_SUCCESS;
}

/*
 * A module that talks to several control units on one ISO15765 channel (the Hitachi RH850: OBD 0x7E0/0x7E8, the central gateway
 * 0x763/0x76B, the engine 0x7A2/0x7AA) changes iso15765_source_address / iso15765_destination_address between requests. The channel's
 * filter was set for the pair of the open, so answers from another id never came through. Before each send the current pair gets its
 * own flow control filter if it has none (J2534 allows 10); a pair whose answer id already has a filter with another request id has the
 * filters set again.
 */
int SerialPortActionsDirect::ensure_iso15765_flow_filter()
{
    if (!is_iso15765_connection || protocol != ISO15765)
        return STATUS_SUCCESS;
    if (iso15765_flow_filters.contains(iso15765_destination_address) && iso15765_flow_filters.value(iso15765_destination_address) == iso15765_source_address)
        return STATUS_SUCCESS;

    emit LOG_D(QString("ISO15765 flow control filter for 0x%1 -> 0x%2").arg(iso15765_source_address, 0, 16).arg(iso15765_destination_address, 0, 16), true, true);
    if (!iso15765_flow_filters.contains(iso15765_destination_address) && iso15765_flow_filters.size() < 10)
        return start_iso15765_flow_filter(iso15765_source_address, iso15765_destination_address);

    // Set again: the new pair replaces the old one with the same answer id; past 10 the oldest by id go
    QMap<uint32_t, uint32_t> pairs = iso15765_flow_filters;
    pairs.insert(iso15765_destination_address, iso15765_source_address);
    while (pairs.size() > 10)
    {
        auto drop = pairs.begin();
        if (drop.key() == iso15765_destination_address)
            ++drop;
        pairs.erase(drop);
    }
    j2534->PassThruIoctl(chanID, CLEAR_MSG_FILTERS, NULL, NULL);
    iso15765_flow_filters.clear();
    for (auto it = pairs.constBegin(); it != pairs.constEnd(); ++it)
        if (start_iso15765_flow_filter(it.value(), it.key()) != STATUS_SUCCESS)
            return STATUS_ERROR;
    return STATUS_SUCCESS;
}

int SerialPortActionsDirect::set_j2534_iso9141(long *connectionStatus)
{
    baudrate = serial_port_baudrate.toUInt();

    if (is_iso14230_connection)
    {
        protocol = ISO14230;
        flags = ISO9141_NO_CHECKSUM | CAN_ID_BOTH;
    }
    else
    {
        protocol = ISO9141;
        flags = ISO9141_NO_CHECKSUM;
    }

    emit LOG_D("Protocol: " + QString::number(protocol), true, true);

    if (J2534_is_denso_dsti)
    {
        switch (protocol)
        {
        case ISO9141:
            //DST-i does not work well with ISO9141
            //sometimes it reads by 1 byte
            //Denso DST-i specific protocol, in fact ISO9141
            protocol = DSTI_ISO9141;
            flags = ISO9141_NO_CHECKSUM;
            baudrate = 10400;
            break;
        case ISO14230:
            flags = ISO9141_K_LINE_ONLY;
            break;
        }
    }

    // use ISO9141_NO_CHECKSUM to disable checksumming on both tx and rx messages
    const long status = j2534->PassThruConnect(devID, protocol, flags, baudrate, &chanID);
    if (connectionStatus) *connectionStatus = status;
    if (status != STATUS_NOERROR)
    {
        if (!connectionStatus) reportJ2534Error();
        return STATUS_ERROR;
    }
    else
    {
#if defined Q_OS_WIN32
        emit LOG_D("Connected: DevID " + QString::number(devID) + ", protocol " + QString::number(protocol) + ", baudrate " + QString::number(baudrate) + ", chanID " + QString::number(chanID), true, true);
#elif defined Q_OS_UNIX
        chanID = protocol;
        emit LOG_D("Connected: DevID " + QString::number(devID) + ", protocol " + QString::number(protocol) + ", baudrate " + QString::number(baudrate) + ", chanID " + QString::number(chanID), true, true);
#endif
    }

    return STATUS_SUCCESS;
}

int SerialPortActionsDirect::set_j2534_iso9141_timings()
{
    if (J2534_is_denso_dsti)
    {
        SCONFIG_LIST scl;
        SCONFIG scp_dsti_ISO14230[] = {{LOOPBACK,0},{P1_MAX,0xa},{P3_MIN,0x14},{P4_MIN,0},{DATA_RATE,4800}};
        SCONFIG scp_dsti_DSTI_ISO9141[] = {{DATA_RATE, 4800},  {LOOPBACK, 0},  {P1_MIN, 0},
                                           {P1_MAX, 4},        {P2_MIN, 4},    {P2_MAX, 0x14},
                                           {P3_MIN, 0x14},     {P3_MAX, 10000},{P4_MIN, 0},
                                           {P4_MAX, 0x14}};

        clear_tx_buffer();
        clear_rx_buffer();

        switch (protocol)
        {
        case ISO14230:
            scl.ConfigPtr = scp_dsti_ISO14230;
            scl.NumOfParams = ARRAYSIZE(scp_dsti_ISO14230);
            break;
        case DSTI_ISO9141:
            scl.ConfigPtr = scp_dsti_DSTI_ISO9141;
            scl.NumOfParams = ARRAYSIZE(scp_dsti_DSTI_ISO9141);
            break;
        }

        if (j2534->PassThruIoctl(chanID, SET_CONFIG, &scl, NULL))
        {
            reportJ2534Error();
            return STATUS_ERROR;
        }

    }
    else
    {
        // Set timeouts etc.
        SCONFIG_LIST scl;
        SCONFIG scp[6] = {{LOOPBACK,0},{P1_MAX,0},{P3_MIN,0},{P4_MIN,0},{PARITY,0},{TINIL,0}};
        scl.NumOfParams = 6;
        scp[0].Value = 0;
        scp[1].Value = 1;
        scp[2].Value = 0;
        scp[3].Value = 0;
        scp[4].Value = NO_PARITY;
        if (serial_port_parity == QSerialPort::OddParity)
            scp[4].Value = ODD_PARITY;
        else if (serial_port_parity == QSerialPort::EvenParity)
            scp[4].Value = EVEN_PARITY;
        scp[5].Value = 25;
        scl.ConfigPtr = scp;
        if (j2534->PassThruIoctl(chanID,SET_CONFIG,&scl,NULL))
        {
            reportJ2534Error();
            return STATUS_ERROR;
        }
        else
        {
            //emit LOG_D("Set timings OK";
        }
    }

    return STATUS_SUCCESS;
}

int SerialPortActionsDirect::set_j2534_iso9141_filters()
{
    // now setup the filter(s)
    PASSTHRU_MSG txmsg;
    PASSTHRU_MSG msgMask,msgPattern;
    unsigned long msgId;

    // simply create a "pass all" filter so that we can see
    // everything unfiltered in the raw stream

    txmsg.ProtocolID = protocol;
    txmsg.RxStatus = 0;
    txmsg.TxFlags = 0;
    txmsg.Timestamp = 0;
    txmsg.DataSize = 4;
    txmsg.ExtraDataIndex = 0;
    msgMask = msgPattern = txmsg;
    memset(msgMask.Data, 0, txmsg.DataSize); // mask the first 4 byte to 0
    memset(msgPattern.Data, 0, txmsg.DataSize);// match it with 0 (i.e. pass everything)
    if (j2534->PassThruStartMsgFilter(chanID, PASS_FILTER, &msgMask, &msgPattern, NULL, &msgId))
    {
        reportJ2534Error();
        return STATUS_ERROR;
    }
    else
    {
        //emit LOG_D("Set filters OK";
    }
    //j2534->PassThruSetProgrammingVoltage(devID, J1962_PIN_9, 5000);

    return STATUS_SUCCESS;
}

void SerialPortActionsDirect::reportJ2534Error()
{
    char err[512] = {};
    j2534->PassThruGetLastError(err);
    emit LOG_D("J2534 error: " + (QString)err, true, true);
}

void SerialPortActionsDirect::handle_error(QSerialPort::SerialPortError error)
{
    if (error != QSerialPort::NoError)
        emit LOG_D("Error: " + QString::number(error), true, true);

    if (error == QSerialPort::NoError)
    {
    }
    else if (error == QSerialPort::DeviceNotFoundError)
    {
        reset_connection();
    }
    else if (error == QSerialPort::PermissionError)
    {
    }
    else if (error == QSerialPort::OpenError)
    {
        reset_connection();
    }
    else if (error == QSerialPort::NotOpenError)
    {
        reset_connection();
    }
/*
    else if (error == QSerialPort::ParityError)
    {
    }
    else if (error == QSerialPort::FramingError)
    {
    }
    else if (error == QSerialPort::BreakConditionError)
    {
    }
*/
    else if (error == QSerialPort::WriteError)
    {
        reset_connection();
    }
    else if (error == QSerialPort::ReadError)
    {
        reset_connection();
    }
    else if (error == QSerialPort::ResourceError)
    {
        reset_connection();
    }
    else if (error == QSerialPort::UnsupportedOperationError)
    {
    }
    else if (error == QSerialPort::TimeoutError)
    {
        reset_connection();
        //emit LOG_E("Timeout error";
        /*
        if (serial->isOpen())
            serial->flush();
        else
            serial->close();
        */
    }
    else if (error == QSerialPort::UnknownError)
    {
        reset_connection();
    }
}

void SerialPortActionsDirect::accurate_delay(double timeout)
{
    double seconds = timeout / 1000.0;
    auto spinStart = std::chrono::high_resolution_clock::now();
    while ((std::chrono::high_resolution_clock::now() - spinStart).count() / 1e9 < seconds);
}

void SerialPortActionsDirect::fast_delay(int timeout)
{
    QTime dieTime = QTime::currentTime().addMSecs(timeout);
    while (QTime::currentTime() < dieTime)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
}

void SerialPortActionsDirect::delay(int timeout)
{
    double seconds = (double)timeout / 1000.0;
    auto spinStart = std::chrono::high_resolution_clock::now();
    while ((std::chrono::high_resolution_clock::now() - spinStart).count() / 1e9 < seconds)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
    //QTime dieTime = QTime::currentTime().addMSecs(timeout);
    //while (QTime::currentTime() < dieTime)
    //    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}

QString SerialPortActionsDirect::parse_message_to_hex(QByteArray received)
{
    QByteArray msg;

    for (int i = 0; i < received.length(); i++)
    {
        msg.append(QString("%1 ").arg((uint8_t)received.at(i),2,16,QLatin1Char('0')).toUtf8());
    }

    return msg;
}

