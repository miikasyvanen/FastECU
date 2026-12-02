#include "dataterminal.h"
#include "window_fit.h"
#include <QVBoxLayout>
#include "serial_port_actions.h"
#include "file_actions.h"
#include "ui_data_terminal.h"
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QMessageBox>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSerialPort>
#include <QTextStream>
#include <QThread>

namespace {
QString hexDisplay(const QByteArray &bytes)
{
    return QString::fromLatin1(bytes.toHex(' ')).toUpper();
}
}

DataTerminal::DataTerminal(SerialPortActions *serial, QWidget *parent)
    : QDialog(parent), serial(serial), ui(new Ui::DataTerminalWindow)
{
    ui->setupUi(this);
    auto *content = new QWidget;
    content->setLayout(ui->verticalLayout);
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0,0,0,0);
    outer->addWidget(WindowFit::scrollable(content));
    WindowFit::attach(this);
    saved = {serial->get_is_can_connection(), serial->get_is_iso15765_connection(),
             serial->get_is_iso14230_connection(), serial->get_is_29_bit_id(),
             serial->get_add_ssm_header(), serial->get_add_iso9141_header(),
             serial->get_add_iso14230_header(), serial->get_read_vbatt(),
             serial->get_can_speed(), serial->get_serial_port_baudrate(),
             serial->get_can_source_address(), serial->get_can_destination_address(),
             serial->get_iso15765_source_address(), serial->get_iso15765_destination_address(),
             serial->get_kline_startbyte(), serial->get_kline_tester_id(),
             serial->get_kline_target_id(), serial->get_serial_port_parity()};
    ui->transport->addItems({"ISO15765", "CAN (raw)", "K-Line SSM", "K-Line ISO14230 (raw frame)"});
    ui->idLength->addItems({"11 bit", "29 bit"});
    ui->parity->addItem(tr("None"), int(QSerialPort::NoParity));
    ui->parity->addItem(tr("Odd"), int(QSerialPort::OddParity));
    ui->parity->addItem(tr("Even"), int(QSerialPort::EvenParity));
    ui->baud->setText("500000");
    ui->testerId->setText("7E0");
    ui->targetId->setText("7E8");

    // Suggestions only. No service allowlist is consulted before sending.
    ui->known->addItem(tr("Manual HEX"), QString());
    ui->known->addItem(tr("ECU ID (AA)"), "AA");
    ui->known->addItem(tr("VIN (09 02)"), "09 02");
    ui->known->addItem(tr("CAL ID (09 04)"), "09 04");
    ui->known->addItem(tr("CVN (09 06)"), "09 06");
    ui->known->addItem(tr("ECU Desc (22 F1 97)"), "22 F1 97");
    ui->known->addItem(tr("Supported PIDs (01 00)"), "01 00");
    ui->known->addItem(tr("ECU voltage (01 42)"), "01 42");
    ui->known->addItem(tr("Engine speed (01 0C)"), "01 0C");
    ui->known->addItem(tr("Coolant temperature (01 05)"), "01 05");
    ui->known->addItem(tr("Freeze-frame DTC (02 02 00)"), "02 02 00");
    ui->known->addItem(tr("Stored DTCs (03)"), "03");
    ui->known->addItem(tr("Supported monitors (06 00)"), "06 00");
    ui->known->addItem(tr("Pending DTCs (07)"), "07");
    ui->known->addItem(tr("Supported vehicle information (09 00)"), "09 00");
    ui->known->addItem(tr("ECU name (09 0A)"), "09 0A");
    ui->known->addItem(tr("Permanent DTCs (0A)"), "0A");
    ui->known->addItem(tr("UDS DTC count (19 01 FF)"), "19 01 FF");
    ui->known->addItem(tr("UDS DTC list (19 02 FF)"), "19 02 FF");
    ui->known->addItem(tr("UDS snapshot identification (19 03)"), "19 03");
    ui->known->addItem(tr("UDS supported DTCs (19 0A)"), "19 0A");
    ui->known->addItem(tr("UDS snapshot by DTC (19 04 + DTC + record)"), "19 04 ");
    ui->known->addItem(tr("UDS extended data (19 06 + DTC + record)"), "19 06 ");
    ui->known->addItem(tr("UDS VIN (22 F1 90)"), "22 F1 90");
    ui->known->addItem(tr("Read memory (23 24 + address + length)"), "23 24 ");
    ui->known->addItem(tr("Read one SSM address (A8 00)"), "A8 00 00 00 1C");
    ui->known->addItem(tr("Read multiple SSM addresses (A8 00)"), "A8 00 00 00 FC 00 00 FD 00 00 FE 00 00 FF");
    ui->known->addItem(tr("Tester present (3E 00)"), "3E 00");
    ui->known->addItem(tr("Default session (10 01)"), "10 01");
    ui->known->addItem(tr("Extended session (10 03)"), "10 03");
    ui->known->addItem(tr("Hitachi session (10 42)"), "10 42");
    ui->known->addItem(tr("Hitachi session (10 43)"), "10 43");
    for (auto *button : findChildren<QPushButton *>())
    {
        button->setAutoDefault(false);
        button->setDefault(false);
    }
    listenTimer.setSingleShot(true);
    connect(&listenTimer, &QTimer::timeout, this, &DataTerminal::listenOnce);
    connect(ui->transport, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &DataTerminal::modeChanged);
    connect(ui->known, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &DataTerminal::presetChanged);
    connect(ui->connectButton, &QPushButton::clicked, this, &DataTerminal::connectInterface);
    connect(ui->disconnectButton, &QPushButton::clicked, this, &DataTerminal::disconnectInterface);
    connect(ui->listenButton, &QPushButton::toggled, this, &DataTerminal::listenChanged);
    connect(ui->command, &QLineEdit::returnPressed, this, &DataTerminal::submit);
    connect(ui->sendButton, &QPushButton::clicked, this, &DataTerminal::submit);
    connect(ui->fileButton, &QPushButton::clicked, this, &DataTerminal::sendFile);
    connect(ui->cancelButton, &QPushButton::clicked, this, [this] { cancelled = true; });
    connect(ui->saveButton, &QPushButton::clicked, this, &DataTerminal::saveLog);
    connect(ui->clearButton, &QPushButton::clicked, ui->text_edit, &QPlainTextEdit::clear);
    connect(ui->wordWrap, &QCheckBox::toggled, this, [this](bool enabled) {
        ui->text_edit->setLineWrapMode(enabled ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
    });
    connect(ui->closeButton, &QPushButton::clicked, this, &DataTerminal::reject);
    modeChanged();
    appendLog(tr("Select the transport and Connect. Commands are hexadecimal bytes. Suggestions do not restrict manual input."));
    if (!serial->isDirectConnection())
        appendLog(tr("Remote compatibility mode: operator-reserved adapter; server ownership and driver-level I/O status are not verified."), 'W');
}

DataTerminal::~DataTerminal()
{
    listenTimer.stop();
    if (!settingsRestored)
    {
        busy = true;
        closeTransport();
        restoreSettings();
    }
    delete ui;
}

void DataTerminal::reject()
{
    if (busy)
    {
        cancelled = true;
        closeRequested = true;
        listenTimer.stop();
        return;
    }
    busy = true;
    updateControls();
    closeTransport();
    restoreSettings();
    busy = false;
    QDialog::reject();
}

void DataTerminal::closeEvent(QCloseEvent *event)
{
    if (busy)
    {
        reject();
        event->ignore();
        return;
    }
    QDialog::closeEvent(event);
}

void DataTerminal::restoreSettings()
{
    if (settingsRestored) return;
    if (!serial->terminal_can_configure())
    {
        settingsRestored = true;
        appendLog(tr("Remote settings were not restored: source or adapter state is uncertain."), 'W');
        return;
    }
    bool restored = true;
    restored = serial->set_is_can_connection(saved.can) && restored;
    restored = serial->set_is_iso15765_connection(saved.iso) && restored;
    restored = serial->set_is_iso14230_connection(saved.kwp) && restored;
    restored = serial->set_is_29_bit_id(saved.extended) && restored;
    restored = serial->set_add_ssm_header(saved.ssmHeader) && restored;
    restored = serial->set_add_iso9141_header(saved.iso9141Header) && restored;
    restored = serial->set_add_iso14230_header(saved.kwpHeader) && restored;
    restored = serial->set_can_speed(saved.canSpeed) && restored;
    restored = serial->set_serial_port_baudrate(saved.baud) && restored;
    restored = serial->set_can_source_address(saved.canTx) && restored;
    restored = serial->set_can_destination_address(saved.canRx) && restored;
    restored = serial->set_iso15765_source_address(saved.isoTx) && restored;
    restored = serial->set_iso15765_destination_address(saved.isoRx) && restored;
    restored = serial->set_kline_startbyte(saved.start) && restored;
    restored = serial->set_kline_tester_id(saved.tester) && restored;
    restored = serial->set_kline_target_id(saved.target) && restored;
    restored = serial->set_serial_port_parity(saved.parity) && restored;
    serial->set_read_vbatt(saved.readBattery);
    if (!restored || !serial->terminal_transport_valid())
    {
        serial->invalidate_terminal_transport();
        appendLog(tr("Could not fully restore transport settings."), 'W');
    }
    settingsRestored = true;
}

void DataTerminal::appendLog(const QString &message, char level)
{
    ui->text_edit->appendPlainText(QDateTime::currentDateTime().toString("HH:mm:ss.zzz") + " " + message);
    switch (level)
    {
    case 'E': emit LOG_E(message, true, true); break;
    case 'W': emit LOG_W(message, true, true); break;
    case 'D': emit LOG_D(message, true, true); break;
    default: emit LOG_I(message, true, true); break;
    }
}

void DataTerminal::modeChanged()
{
    const auto next = static_cast<Mode>(ui->transport->currentIndex());
    const bool can = terminal_protocol::canMode(next);
    if (can != terminal_protocol::canMode(mode))
    {
        ui->baud->setText(can ? "500000" : "4800");
        ui->testerId->setText(can ? "7E0" : "F0");
        ui->targetId->setText(can ? "7E8" : "10");
    }
    mode = next;
    ui->idLength->setEnabled(can);
    ui->parity->setEnabled(!can);
    ui->known->setCurrentIndex(0);
    ui->command->clear();
    switch (mode)
    {
    case Mode::Iso15765:
        ui->modeHint->setText(tr("ISO-TP is handled by the adapter. Enter diagnostic payload only; CAN IDs are added automatically."));
        ui->command->setPlaceholderText("09 06"); break;
    case Mode::RawCan:
        ui->modeHint->setText(tr("Raw classic CAN: 1-8 data bytes. CAN ID is added automatically. No automatic ISO-TP segmentation or Flow Control."));
        ui->command->setPlaceholderText("02 09 06 00 00 00 00 00"); break;
    case Mode::Ssm:
        ui->modeHint->setText(tr("K-Line SSM: enter payload; SSM header and checksum are added. Serial framing: 8 data bits, 1 stop bit."));
        ui->command->setPlaceholderText(tr("SSM payload in HEX")); break;
    case Mode::Kwp:
        ui->modeHint->setText(tr("K-Line ISO14230: enter the complete raw KWP frame. Serial framing: 8 data bits, 1 stop bit."));
        ui->command->setPlaceholderText(tr("Complete KWP frame in HEX")); break;
    }
    updateControls();
}

void DataTerminal::updateControls()
{
    const bool listening = ui->listenButton->isChecked();
    const bool idle = !busy && !listening;
    const bool valid = serial->terminal_transport_valid();
    const bool ready = connected && idle && valid;
    ui->settings->setEnabled(!connected && !busy && valid);
    ui->connectButton->setEnabled(!connected && !busy && !releaseFailed && valid);
    ui->disconnectButton->setEnabled(ready);
    ui->listenButton->setEnabled(connected && ((valid && !busy) || listening));
    ui->listenButton->setText(listening ? tr("Stop listening") : tr("Listen"));
    ui->known->setEnabled(ready && (mode == Mode::Iso15765 || mode == Mode::Ssm));
    ui->correlate->setEnabled(ready);
    ui->command->setEnabled(ready);
    ui->sendButton->setEnabled(ready);
    ui->fileButton->setEnabled(ready);
    ui->cancelButton->setEnabled(busy && !listening);
    ui->clearButton->setEnabled(idle);
    ui->saveButton->setEnabled(idle);
    ui->connectionStatus->setText(!valid ? tr("Remote session unavailable") : listening ? tr("Listening") : busy ? tr("Busy") : !connected ? tr("Disconnected") : tr("Connected"));
}

void DataTerminal::connectInterface()
{
    if (busy || connected || releaseFailed || !serial->terminal_transport_valid()) return;
    bool speedOk = false, txOk = false, rxOk = false;
    const unsigned speed = ui->baud->text().toUInt(&speedOk);
    const unsigned tx = ui->testerId->text().toUInt(&txOk, 16);
    const unsigned rx = ui->targetId->text().toUInt(&rxOk, 16);
    const bool can = terminal_protocol::canMode(mode);
    const bool extended = can && ui->idLength->currentIndex() == 1;
    const unsigned maxId = can ? (extended ? 0x1fffffffu : 0x7ffu) : 0xffu;
    if (!speedOk || speed < 300 || speed > 2000000 || !txOk || !rxOk || tx > maxId || rx > maxId)
    {
        appendLog(tr("Invalid baud rate or address for the selected transport."), 'E');
        return;
    }
    busy = true;
    cancelled = false;
    updateControls();
    // Do not change remote configuration if an unexpected channel is open.
    if (!serial->terminal_can_configure())
    {
        appendLog(tr("Interface unavailable; no configuration or acquisition attempted."), 'E');
        finishBusy();
        return;
    }
    bool configured = true;
    streamBuffer.clear();
    tester = tx; target = rx;
    configured = configured && serial->set_is_can_connection(mode == Mode::RawCan);
    configured = configured && serial->set_is_iso15765_connection(mode == Mode::Iso15765);
    configured = configured && serial->set_is_iso14230_connection(mode == Mode::Kwp);
    configured = configured && serial->set_is_29_bit_id(extended);
    // The terminal frames its own messages (including raw KWP input).
    configured = configured && serial->set_add_ssm_header(false);
    configured = configured && serial->set_add_iso9141_header(false);
    configured = configured && serial->set_add_iso14230_header(false);
    if (can)
    {
        configured = configured && serial->set_can_speed(QString::number(speed));
        configured = configured && serial->set_can_source_address(tx);
        configured = configured && serial->set_can_destination_address(rx);
        configured = configured && serial->set_iso15765_source_address(tx);
        configured = configured && serial->set_iso15765_destination_address(rx);
    }
    else
    {
        configured = configured && serial->set_serial_port_baudrate(QString::number(speed));
        configured = configured && serial->set_serial_port_parity(ui->parity->currentData().toUInt());
        configured = configured && serial->set_kline_startbyte(0x80);
        configured = configured && serial->set_kline_tester_id(static_cast<uint8_t>(tx));
        configured = configured && serial->set_kline_target_id(static_cast<uint8_t>(rx));
    }
    serial->set_read_vbatt(false);
    QString error;
    if (!configured) error = tr("Transport configuration failed.");
    connected = configured && !cancelled && serial->open_terminal_port(error);
    if (!connected)
    {
        if (cancelled) appendLog(tr("Connection cancelled."));
        else appendLog(tr("Connection refused: ") + error, 'E');
    }
    else if (cancelled || (can && !serial->get_use_openport2_adapter()))
    {
        appendLog(cancelled ? tr("Connection cancelled.") : tr("CAN requires a compatible CAN/J2534 adapter."), 'E');
        closeTransport();
    }
    else
    {
        streamTransport = !can;
        checkedTransport = false;
#if defined(_WIN32)
        checkedTransport = serial->isDirectConnection() && serial->get_use_openport2_adapter();
#endif
        appendLog(tr("Connected: %1; %2 bit/s; TX %3; RX %4")
                  .arg(ui->transport->currentText()).arg(speed).arg(QString::number(tx,16).toUpper()).arg(QString::number(rx,16).toUpper()));
        if (!serial->isDirectConnection())
            appendLog(tr("Remote port reported open. Send/receive RPC results do not confirm driver-level delivery."), 'W');
        else if (!checkedTransport)
            appendLog(tr("OS serial port acquired; this transport does not expose all J2534 send/receive status."), 'W');
        previousIncomplete = false;
        refreshBattery();
    }
    serial->set_comm_busy(false);
    finishBusy();
    if (connected && !closeRequested) ui->command->setFocus();
}

void DataTerminal::closeTransport()
{
    listenTimer.stop();
    ui->listenButton->setChecked(false);
    const bool hadConnection = connected;
    if (hadConnection && !serial->release_terminal_port())
    {
        releaseFailed = true;
        appendLog(tr("Adapter release failed. Close the terminal and resolve the driver error before reconnecting."), 'E');
    }
    connected = false;
    checkedTransport = false;
    streamTransport = false;
    streamBuffer.clear();
    previousIncomplete = false;
    serial->set_comm_busy(false);
    serial->set_read_vbatt(false);
    ui->vBattLabel->setText(tr("Battery: --"));
    if (hadConnection && !releaseFailed) appendLog(tr("Disconnected."));
}

void DataTerminal::disconnectInterface()
{
    if (busy) return;
    busy = true;
    updateControls();
    closeTransport();
    finishBusy();
}

void DataTerminal::finishBusy()
{
    busy = false;
    if (closeRequested)
    {
        closeRequested = false;
        reject();
        return;
    }
    updateControls();
}

void DataTerminal::listenChanged(bool enabled)
{
    if (enabled && connected && !busy)
    {
        appendLog(tr("Listening for frames matching the configured receive address. No commands are sent."));
        listenTimer.start(0);
    }
    else if (!enabled)
    {
        listenTimer.stop();
        if (busy) cancelled = true;
        if (connected && !busy) appendLog(tr("Listening stopped."));
    }
    updateControls();
}

bool DataTerminal::readFrame(int timeout, QByteArray &frame)
{
    frame.clear();
    std::string ready;
    if (streamTransport && terminal_protocol::takeKlineFrame(mode, streamBuffer, ready))
    {
        frame = QByteArray::fromStdString(ready);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
        return true;
    }
    QByteArray received;
    const bool ok = serial->read_terminal_frame(static_cast<uint16_t>(timeout), received);
    if (ok && streamTransport)
    {
        streamBuffer += received.toStdString();
        if (terminal_protocol::takeKlineFrame(mode, streamBuffer, ready))
            frame = QByteArray::fromStdString(ready);
        if (streamBuffer.size() > 8192)
        {
            streamBuffer.clear();
            appendLog(tr("K-Line receive buffer overflow; reconnect before retrying."), 'E');
            return false;
        }
    }
    else if (ok)
        frame = received;
    QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
    return ok;
}

void DataTerminal::listenOnce()
{
    if (busy || !connected || !ui->listenButton->isChecked()) return;
    busy = true;
    cancelled = false;
    // busy protects the transport during this read, not the visible Listen state.
    // Do not toggle controls or status on each polling tick.
    QByteArray frame;
    const bool ok = readFrame(50, frame);
    if (!frame.isEmpty() && !cancelled)
        appendLog(tr("Response received: ") + hexDisplay(frame), 'D');
    if (!ok)
    {
        appendLog(tr("Transport receive failed; listening stopped."), 'E');
        closeTransport();
    }
    if (cancelled) ui->listenButton->setChecked(false);
    if (connected && ui->listenButton->isChecked() && !cancelled && !closeRequested)
    {
        busy = false;
        listenTimer.start(10);
        return;
    }
    // A stop requested during a responsive read is completed here, after
    // the transport call has returned. Refresh the UI only on this transition.
    if (ok && connected && !closeRequested)
        appendLog(tr("Listening stopped."));
    finishBusy();
}

void DataTerminal::presetChanged(int index)
{
    if (index <= 0) return;
    const QString value = ui->known->currentData().toString();
    if (value.endsWith(' '))
    {
        // A template is an instruction, not a ready-made frame.
        ui->command->clear();
        ui->command->setPlaceholderText(tr("Enter complete request: ") + value + tr("..."));
    }
    else
    {
        ui->command->setText(value);
        ui->command->selectAll();
    }
    ui->command->setFocus();
}

bool DataTerminal::parseInput(const QString &text, QByteArray &bytes) const
{
    std::string payload;
    if (!terminal_protocol::parseHex(text.toUtf8().toStdString(), terminal_protocol::maxPayload(mode), payload))
        return false;
    bytes = QByteArray::fromStdString(payload);
    return true;
}

void DataTerminal::submit()
{
    if (busy || !connected || ui->listenButton->isChecked()) return;
    QByteArray bytes;
    if (!parseInput(ui->command->text(), bytes))
    {
        appendLog(tr("Invalid HEX or payload length. Enter 1-%1 complete bytes.").arg(terminal_protocol::maxPayload(mode)), 'W');
        return;
    }
    runSteps({Step(bytes)});
    if (connected)
    {
        ui->command->selectAll();
        ui->command->setFocus();
    }
}

void DataTerminal::sendFile()
{
    if (busy || !connected || ui->listenButton->isChecked()) return;
    const auto name = QFileDialog::getOpenFileName(this, tr("Select command file"), QString(), tr("Text files (*.txt);;All files (*)"));
    if (name.isEmpty()) return;
    QFile file(name);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        appendLog(tr("Unable to read command file: ") + file.errorString(), 'E');
        return;
    }
    QList<Step> steps;
    QTextStream stream(&file);
    const QRegularExpression delayPattern("^delay\\(\\s*([0-9]+)\\s*\\)$");
    int line = 0, commands = 0;
    while (!stream.atEnd())
    {
        ++line;
        const QString text = stream.readLine().trimmed();
        if (text.isEmpty() || text.startsWith('#')) continue;
        const auto match = delayPattern.match(text);
        if (match.hasMatch())
        {
            bool ok = false;
            const int ms = match.captured(1).toInt(&ok);
            if (ok && ms >= 0) { steps.append(Step(QByteArray(), ms)); continue; }
        }
        QByteArray bytes;
        if (!parseInput(text, bytes))
        {
            appendLog(tr("Invalid command file line %1. Nothing sent.").arg(line), 'E');
            return;
        }
        steps.append(Step(bytes));
        ++commands;
    }
    if (stream.status() != QTextStream::Ok || !commands)
    {
        appendLog(tr("Command file unreadable or contains no commands. Nothing sent."), 'E');
        return;
    }
    if (QMessageBox::question(this, tr("Send command file"), tr("Send %1 commands from the selected file? The sequence stops on the first error or cancellation.").arg(commands), QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
        return;
    runSteps(steps);
}

void DataTerminal::runSteps(const QList<Step> &steps)
{
    if (busy || !connected || steps.isEmpty() || ui->listenButton->isChecked()) return;
    busy = true;
    cancelled = false;
    listenTimer.stop();
    updateControls();
    bool completed = true;
    {
        for (const auto &step : steps)
        {
            if (cancelled || !serial->terminal_port_open()) { completed = false; break; }
            if (step.delayMs >= 0)
            {
                QElapsedTimer timer;
                timer.start();
                while (!cancelled && timer.elapsed() < step.delayMs)
                {
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
                    QThread::msleep(1);
                }
            }
            else if (!exchange(step.bytes))
            {
                completed = false;
                break;
            }
        }
    }
    if (steps.size() > 1)
        appendLog(completed && !cancelled ? tr("Command file completed.") : tr("Command file stopped; no automatic retries."), completed && !cancelled ? 'I' : 'W');
    if (!serial->terminal_port_open()) closeTransport();
    if (connected && !cancelled && !previousIncomplete) refreshBattery();
    finishBusy();
}

bool DataTerminal::exchange(const QByteArray &bytes)
{
    using namespace terminal_protocol;
    const auto request = requestPayload(mode, bytes.toStdString(), tester, target);
    const auto frame = QByteArray::fromStdString(terminal_protocol::frame(mode, bytes.toStdString(), tester, target));
    if (frame.isEmpty()) return false;
    if (previousIncomplete)
        appendLog(tr("Previous request was incomplete. Late replies may still arrive; reconnect or listen before interpreting a new reply."), 'W');
    appendLog(tr("Command send: ") + hexDisplay(frame), 'D');
    QElapsedTimer timer;
    timer.start();
    terminal_wait::Deadline wait;
    if (!serial->write_terminal_frame(frame))
    {
        previousIncomplete = true;
        appendLog(tr("Command send failed; delivery not confirmed. No retry."), 'E');
        return false;
    }
    qint64 nextLog = 10000;
    while (!cancelled && serial->terminal_port_open())
    {
        const qint64 remaining = wait.expires - timer.elapsed();
        if (remaining <= 0) break;
        QByteArray received;
        const bool ok = readFrame(int(qMin<qint64>(remaining, 50)), received);
        if (cancelled) break;
        if (!ok)
        {
            previousIncomplete = true;
            appendLog(tr("Transport receive failed. No retry."), 'E');
            return false;
        }
        if (!received.isEmpty())
        {
            const auto rx = received.toStdString();
            const bool targetMatch = targetFrame(mode, rx, target);
            const auto payload = replyPayload(mode, rx, tester, target);
            const bool validAddress = targetMatch && (canMode(mode) || !payload.empty());
            const auto result = validAddress && timer.elapsed() < wait.expires
                    ? classify(request, payload, ui->correlate->isChecked()) : Reply::Unrelated;
            QString message = tr("Response received: ") + hexDisplay(received);
            if (result == Reply::Positive)
            {
                const auto decoded = describe(request, payload);
                if (!decoded.empty()) message += " | " + QString::fromStdString(decoded);
            }
            appendLog(message, 'D');
            if (result == Reply::Pending)
            {
                wait.renew(timer.elapsed());
                nextLog = wait.pendingSince + 10000;
                appendLog(tr("Response Pending (NRC 0x78); waiting up to %1 seconds for next ECU response").arg(terminal_wait::pendingTimeoutMs / 1000));
            }
            else if (result == Reply::Negative)
            {
                previousIncomplete = false;
                appendLog(FileActions::parse_nrc_message(QByteArray::fromStdString(payload)), 'W');
                if (terminal_wait::keyRejected(request, payload))
                {
                    const QString warning = tr("SecurityAccess 27 02 rejected by ECU. Repeated attempts may lock the ECU. Check the ECU conditions before another manual attempt. No automatic retry.");
                    appendLog(warning, 'W');
                    QMessageBox::warning(this, tr("Security access"), warning);
                }
                return false;
            }
            else if (result == Reply::Positive || result == Reply::Raw)
            {
                previousIncomplete = false;
                if (result == Reply::Raw) appendLog(tr("Raw reply received (not a confirmed diagnostic success)."));
                return true;
            }
        }
        const auto elapsed = timer.elapsed();
        if (elapsed >= nextLog && elapsed < wait.expires)
        {
            appendLog(tr("Waiting for ECU response: %1 s").arg((elapsed - wait.pendingSince) / 1000));
            nextLog = elapsed + 10000;
        }
        QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
        if (received.isEmpty()) QThread::msleep(1);
    }
    previousIncomplete = true;
    if (cancelled) appendLog(tr("Request cancelled; delivery or final ECU result may be unknown."), 'W');
    else if (!serial->terminal_port_open()) appendLog(tr("ECU connection lost while waiting for response."), 'E');
    else if (wait.pending) appendLog(tr("Response Pending timeout: no final ECU response within %1 seconds.").arg(terminal_wait::pendingTimeoutMs / 1000), 'E');
    else appendLog(tr("No matching response within %1 seconds.").arg(terminal_wait::initialTimeoutMs / 1000), 'W');
    return false;
}

void DataTerminal::refreshBattery()
{
    if (cancelled || !serial->terminal_port_open() || !serial->get_use_openport2_adapter()) return;
    const auto mv = serial->read_vbatt();
    serial->set_read_vbatt(false);
    if (mv == STATUS_ERROR || mv == 0)
        ui->vBattLabel->setText(tr("Battery: --"));
    else
        ui->vBattLabel->setText(tr("Battery: %1 V").arg(mv / 1000.0, 0, 'f', 3));
}

void DataTerminal::saveLog()
{
    if (busy) return;
    const auto name = QFileDialog::getSaveFileName(this, tr("Save terminal log"), "terminal.log", tr("Log files (*.log *.txt);;All files (*)"));
    if (name.isEmpty()) return;
    QSaveFile file(name);
    const auto data = ui->text_edit->toPlainText().toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        appendLog(tr("Unable to save terminal log: ") + file.errorString(), 'E');
}
