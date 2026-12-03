#include "flash_ecu_subaru_hitachi_sh72543r_can.h"
#include "hitachi_sh7254r_reply.h"
#include "rom_checksum_profile.h"
#include "../page_write_retry.h"
#include "serial_port_actions.h"
#include <QScopedValueRollback>
#include <QScopedPointer>
#include <QMessageBox>
#include <QCloseEvent>
#include <QPushButton>
#if defined(_WIN32)
#include <qt_windows.h>
#endif

//QT_CHARTS_USE_NAMESPACE

FlashEcuSubaruHitachiSH72543rCan::FlashEcuSubaruHitachiSH72543rCan(SerialPortActions *serial, FileActions::EcuCalDefStructure *ecuCalDef, QString cmd_type, QWidget *parent)
    : QDialog(parent)
    , ecuCalDef(ecuCalDef)
    , cmd_type(cmd_type)
    , ui(new Ui::EcuOperationsWindow)
{
    ui->setupUi(this);

    if (cmd_type == "test_write")
        this->setWindowTitle("Test write ROM " + ecuCalDef->FileName + " to ECU (stops before erase)");
    else if (cmd_type == "write")
        this->setWindowTitle("Write ROM " + ecuCalDef->FileName + " to ECU");
    else if (cmd_type == "read")
        this->setWindowTitle("Read ROM from ECU");

    this->serial = serial;
}

void FlashEcuSubaruHitachiSH72543rCan::run()
{
    // Prevent main-window commands while this dialog owns the transport.
    // Keep cancellation at request boundaries, not in the middle of IPC.
#if defined(_WIN32)
    SerialPortActions::ResponsiveJ2534Wait responsiveWait(*serial);
#endif
    SerialPortActions::RawIso15765Replies rawReplies(*serial);
    setWindowModality(Qt::ApplicationModal);
    ui->stopButton->hide();
    ui->stopButton->setAutoDefault(false);
    ui->vBattLabel->setText(tr("Battery: --"));
    close_button = new QPushButton(tr("Close"), this);
    close_button->setAutoDefault(false);
    close_button->setDefault(false);
    ui->horizontalLayout->insertWidget(0, close_button);
    connect(close_button, &QPushButton::clicked, this, &QDialog::reject);
    this->show();

    if (cmd_type != "read" && cmd_type != "write" && cmd_type != "test_write")
    {
        emit LOG_E("Operation '" + cmd_type + "' is not supported with this flash method", true, true);
        QMessageBox::warning(this, tr("ECU Operation"), "Operation '" + cmd_type + "' is not supported with this flash method!");
        if (!kill_process) exec();
        return;
    }

    set_progressbar_value(0);

    mcu_type_string = ecuCalDef->McuType;
    mcu_type_index = 0;

    while (flashdevices[mcu_type_index].name != 0)
    {
        if (flashdevices[mcu_type_index].name == mcu_type_string)
            break;
        mcu_type_index++;
    }
    const bool sh7059 = mcu_type_string == "SH7059";
    if (!flashdevices[mcu_type_index].name ||
        (mcu_type_string != "SH72543R" && mcu_type_string != "SH72544R" && !sh7059) ||
        (sh7059 != (ecuCalDef->FlashMethod == "sub_ecu_hitachi_sh7059_can")))
    {
        emit LOG_E("Unsupported Hitachi memory model", true, true);
        if (!kill_process) exec();
        return;
    }
    if (cmd_type != "read")
    {
        const rom_checksum_profile::Profile *profile = nullptr;
        for (const auto &p : rom_checksum_profile::profiles)
            if (mcu_type_string == p.mcu && ecuCalDef->FlashMethod == p.protocol) profile = &p;
        if (!profile || rom_checksum_profile::inspect(*profile, ecuCalDef->FullRomData.constData(),
                std::size_t(ecuCalDef->FullRomData.size())).state != rom_checksum_profile::State::Pass)
        {
            emit LOG_E("A complete checksum-valid Hitachi ROM is required. Nothing erased.", true, true);
            if (!kill_process) exec();
            return;
        }
    }
    QString mcu_name = flashdevices[mcu_type_index].name;
    emit LOG_D("MCU type: " + mcu_name + " " + mcu_type_string + " and index: " + QString::number(mcu_type_index), true, true);

    kernel = ecuCalDef->Kernel;
    flash_method = ecuCalDef->FlashMethod;

    if (cmd_type == "read")
    {
        bool ok = false;
        int value = qEnvironmentVariableIntValue("FASTECU_HITACHI_READ_TIMEOUT_MS", &ok);
        if (ok && value >= 100 && value <= 30000) read_timeout_ms = value;
        value = qEnvironmentVariableIntValue("FASTECU_HITACHI_PENDING_TIMEOUT_MS", &ok);
        if (ok && value >= 1000 && value <= 60000) read_pending_ms = value;
        emit LOG_I(QString("Hitachi read timeout: %1 ms; pending budget: %2 ms")
                   .arg(read_timeout_ms).arg(read_pending_ms), true, true);
        emit LOG_I("Read memory with flashmethod '" + flash_method + "' and kernel '" + ecuCalDef->Kernel + "'", true, true);
    }
    else
    {
        emit LOG_I("Write memory with flashmethod '" + flash_method + "' and kernel '" + ecuCalDef->Kernel + "'", true, true);
    }

    if (!serial->isDirectConnection())
        emit LOG_W("Remote transport cannot confirm adapter-level send status.", true, true);
#if !defined(_WIN32)
    else
        emit LOG_W("Legacy Linux OpenPort transport cannot confirm adapter-level send status.", true, true);
#endif

    if (cmd_type == "read")
    {
        read_button = new QPushButton(tr("Read ROM"), this);
        ident_button = new QPushButton(tr("Read ident."), this);
        for (auto *button : {read_button, ident_button})
        {
            button->setAutoDefault(false);
            button->setDefault(false);
        }
        ui->horizontalLayout->insertWidget(0, read_button);
        ui->horizontalLayout->insertWidget(1, ident_button);
        connect(read_button, &QPushButton::clicked, this, [this] { run_action(false); });
        connect(ident_button, &QPushButton::clicked, this, [this] { run_action(true); });
        emit LOG_I("Turn ignition ON, then select an operation.", true, true);
    }
    set_operation_busy(false);
    if (cmd_type != "read" && !kill_process)
        run_action(false);
    // The operation object is stack-owned by MainWindow. Keep it alive until
    // the operator explicitly closes the log; never close on completion.
    if (!kill_process)
        exec();
}

bool FlashEcuSubaruHitachiSH72543rCan::open_connection()
{
    const bool configured = serial->set_is_iso14230_connection(false) &&
        serial->set_add_iso14230_header(false) && serial->set_add_ssm_header(false) &&
        serial->set_add_iso9141_header(false) && serial->set_is_can_connection(false) &&
        serial->set_is_iso15765_connection(true) && serial->set_is_29_bit_id(false) &&
        serial->set_can_speed("500000") && serial->set_iso15765_source_address(0x7E0) &&
        serial->set_iso15765_destination_address(0x7E8);
    if (!configured)
    {
        emit LOG_E("Cannot configure Hitachi ISO15765 transport.", true, true);
        return false;
    }
    serial->set_read_vbatt(false);
    // Checked sends require the device/channel state recorded by checked
    // acquisition. Legacy open_serial_port() does not set these flags.
    QString transportError;
    bool opened;
    if (serial->isDirectConnection())
        opened = serial->open_serial_port_checked(transportError);
    else
    {
        const QString port = serial->open_serial_port();
        opened = !port.isEmpty() && serial->is_serial_port_open();
        if (!opened)
            transportError = tr("Remote interface did not open.");
    }
    if (!opened)
    {
        const QString message = tr("Cannot open Hitachi transport: ") + transportError;
        emit LOG_E(message, true, true);
        QMessageBox::warning(this, tr("ECU Operation"), message);
        return false;
    }
    return true;
}

void FlashEcuSubaruHitachiSH72543rCan::close_connection()
{
    const bool released = serial->isDirectConnection()
        ? serial->release_serial_port_checked()
        : serial->reset_connection() && !serial->is_serial_port_open();
    if (!released)
    {
        transport_unusable = true;
        emit LOG_E("Hitachi transport release failed. Close the window and resolve the adapter error before another operation.", true, true);
    }
}

void FlashEcuSubaruHitachiSH72543rCan::set_operation_busy(bool busy)
{
    operation_active = busy;
#if defined(_WIN32)
    // Change only the native Close command; do not hide/recreate the modal window.
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    if (const HMENU menu = GetSystemMenu(hwnd, FALSE))
    {
        EnableMenuItem(menu, SC_CLOSE, MF_BYCOMMAND | (busy ? MF_GRAYED : MF_ENABLED));
        DrawMenuBar(hwnd);
    }
#endif
    if (read_button)
        read_button->setEnabled(!busy && !transport_unusable && ecuCalDef->FullRomData.isEmpty());
    if (ident_button)
        ident_button->setEnabled(!busy && !transport_unusable);
    close_button->setEnabled(!busy);
    ui->stopButton->setText(tr("Stop"));
    ui->stopButton->setEnabled(busy && cmd_type == "read");
    ui->stopButton->setVisible(busy && cmd_type == "read");
}

void FlashEcuSubaruHitachiSH72543rCan::run_action(bool identify)
{
    if (operation_active || transport_unusable || (identify && cmd_type != "read") ||
        (!identify && cmd_type == "read" && !ecuCalDef->FullRomData.isEmpty()))
        return;
    kill_process = false;
    kernel_alive = false;
    diagnostic_unresolved = false;
    programming_mode = -1;
    prewrite_engine_running = false;
    car_quieted = false;
    stopped_before_erase = false;
    erase_started = false;
    entry_way.clear();
    sh7059_identity_confirmed = false;
    sh7059_geometry_confirmed = false;
    sh7059_cal_id.clear();
    read_cleanup_ok = true;
    set_operation_busy(true);
    if (!identify)
        set_progressbar_value(0);
    if (!kill_process && open_connection())
    {
        // Sample voltage once before any ECU exchange; no background poll
        // may compete with the operation or the retained log window.
        if (!kill_process) log_adapter_voltage();
        if (!kill_process)
        {
            if (identify)
                read_identifiers();
            else
            {
                const int ret = cmd_type != "read"
                    ? QMessageBox::warning(this, tr("Connecting to ECU"),
                        tr("Turn ignition ON and press OK to start initializing connection to ECU"),
                        QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Ok)
                    : QMessageBox::Ok;
                execute_operation(ret);
            }
        }
        close_connection();
    }
    emit external_logger("Finished");
    kill_process = false;
    set_operation_busy(false);
}

void FlashEcuSubaruHitachiSH72543rCan::log_adapter_voltage()
{
    if (serial->isDirectConnection() && serial->get_use_openport2_adapter() && !serial->get_is_comm_busy())
    {
        const auto mv = serial->read_vbatt();
        if (mv > 1000)
        {
            ui->vBattLabel->setText(QString("Battery: %1 V").arg(mv / 1000.0, 0, 'f', 3));
            if (cmd_type == "read") return;
            const QString message = QString("Adapter voltage: %1 V (requested range 11-14 V)").arg(mv / 1000.0, 0, 'f', 3);
            if (mv < 11000 || mv > 14000) emit LOG_W(message + "; outside requested range.", true, true);
            else emit LOG_I(message, true, true);
            return;
        }
    }
    ui->vBattLabel->setText(tr("Battery: --"));
    if (cmd_type != "read") emit LOG_W("Adapter voltage unavailable; verify power supply externally.", true, true);
}

bool FlashEcuSubaruHitachiSH72543rCan::prewrite_conditions()
{
    using namespace HitachiSh7254rReply;
    // Sample application telemetry once before any security-access request,
    // including the SH7059 read-only geometry check. Never poll it in the kernel.
    prewrite_engine_running = false;
    QByteArray reply;
    auto status = programming_exchange(QByteArray::fromHex("000007E0A80000001C"), reply, 0xA8, {0xE8}, 0, 50);
    if (status == Result::TransportError || status == Result::PendingTimeout || status == Result::Cancelled || status == Result::Invalid)
        return false;
    if (status == Result::Positive && reply.size() == 6)
    {
        const int mv = int(uint8_t(reply.at(5))) * 80;
        const QString message = QString("ECU voltage: %1 V (requested range 11-14 V)").arg(mv / 1000.0, 0, 'f', 2);
        if (mv < 11000 || mv > 14000) emit LOG_W(message + "; outside requested range.", true, true);
        else emit LOG_I(message, true, true);
    }
    else emit LOG_W("ECU voltage unavailable or invalid; verify supply externally.", true, true);
    status = programming_exchange(QByteArray::fromHex("000007E0A80000000E00000F"), reply, 0xA8, {0xE8}, 0, 50);
    if (status == Result::TransportError || status == Result::PendingTimeout || status == Result::Cancelled || status == Result::Invalid)
        return false;
    if (status == Result::Positive && reply.size() == 7)
    {
        const unsigned raw = (unsigned(uint8_t(reply.at(5))) << 8) | uint8_t(reply.at(6));
        const QString message = QString("Engine speed: %1 rpm (expected 0)").arg(raw / 4.0, 0, 'f', 2);
        prewrite_engine_running = raw != 0;
        if (prewrite_engine_running)
            emit LOG_W(message + "; ENGINE MUST BE STOPPED before programming.", true, true);
        else emit LOG_I(message, true, true);
    }
    else emit LOG_W("Engine speed unavailable; confirm the engine is stopped.", true, true);
    // Measurement warnings retain the existing policy; in-car entry checks
    // the sampled RPM below. Unresolved diagnostic transport failures stop here.
    return true;
}

bool FlashEcuSubaruHitachiSH72543rCan::read_identifiers(bool forOperation)
{
    using namespace HitachiSh7254rReply;
    bool unresolved = false;
    int valid = 0;
    int positiveResponses = 0;
    bool vinNotProgrammed = false;
    auto request = [&](const char *name, const char *hex, uint8_t service,
                       std::initializer_list<uint8_t> prefix, int exactSize) -> QByteArray {
        if (kill_process || unresolved || !serial->is_serial_port_open())
            return {};
        emit LOG_I(QString("Requesting ") + name, true, true);
        if (!send_checked_frame(QByteArray::fromHex(hex)))
        {
            unresolved = true;
            return {};
        }
        QByteArray response;
        QElapsedTimer timer;
        timer.start();
        bool pending = false;
        const auto status = wait(response, service, prefix, exactSize,
            read_timeout_ms, read_pending_ms,
            [&](int ms) {
                const QByteArray frame = serial->read_serial_data(static_cast<uint16_t>(ms));
                const auto kind = classify(frame, service, prefix, exactSize);
                if (kind == Result::Pending) pending = true;
                else if (kind == Result::Positive || kind == Result::Negative) pending = false;
                return frame;
            }, [&] { return timer.elapsed(); }, [&] { return kill_process; },
             [&] { return serial->last_receive_failed() || !serial->is_serial_port_open(); });
        if (status == Result::Positive)
        {
            ++positiveResponses;
            return response;
        }
        unresolved = pending || status == Result::TransportError || status == Result::PendingTimeout;
        emit LOG_W(QString(name) + ": " + failureReason(status) + (unresolved ? "; remaining queries cancelled." : ""), true, true);
        return {};
    };
    auto log_value = [&](const char *name, const QString &value) {
        if (value.isEmpty())
            emit LOG_W(QString(name) + ": unavailable or invalid.", true, true);
        else
        {
            emit LOG_I(QString(name) + ": [" + value + "]", true, true);
            ++valid;
        }
    };
    auto text_field = [](const QByteArray &field, bool allowPadding) -> QString {
        QByteArray text = field;
        if (text.isEmpty()) return {};
        for (int i = 0; i < text.size(); ++i)
        {
            const auto c = static_cast<unsigned char>(text.at(i));
            if (allowPadding && c == 0) text[i] = ' ';
            else if (c < 0x20 || c > 0x7E) return {};
        }
        return QString::fromLatin1(text).trimmed();
    };
    auto response = request("ECU ID", "000007E0AA", 0xAA, {0xEA}, 0);
    QByteArray ecuId = response.size() >= 13 ? response.mid(8, 5) : QByteArray();
    if (ecuId == QByteArray::fromHex("0000000000") || ecuId == QByteArray::fromHex("FFFFFFFFFF")) ecuId.clear();
    log_value("ECU ID", QString::fromLatin1(ecuId.toHex().toUpper()));
    response = request("VIN", "000007E00902", 0x09, {0x49, 0x02, 0x01}, 24);
    if (!response.isEmpty())
    {
        const auto vin = response.mid(7, 17);
        switch (classifyVin(vin))
        {
        case VinState::Valid:
            log_value("VIN", QString::fromLatin1(vin));
            break;
        case VinState::NotProgrammed:
            vinNotProgrammed = true;
            emit LOG_I("VIN: not programmed.", true, true);
            break;
        case VinState::Invalid:
            emit LOG_W("VIN: invalid format.", true, true);
            break;
        }
    }
    response = request("CAL ID", "000007E00904", 0x09, {0x49, 0x04, 0x01}, 23);
    const QByteArray calId = response.size() == 23 && rom_checksum_profile::asciiCalId(response.constData() + 7)
        ? response.mid(7, 8) : QByteArray();
    log_value("CAL ID", text_field(response.mid(7, 16), true));
    response = request("ECU Desc", "000007E022F197", 0x22, {0x62, 0xF1, 0x97}, 39);
    log_value("ECU Desc", text_field(response.mid(7, 32), true));
    response = request("CVN", "000007E00906", 0x09, {0x49, 0x06, 0x01}, 11);
    log_value("CVN", QString::fromLatin1(response.mid(7, 4).toHex().toUpper()));
    const QString summary = QString("Identification: %1/5 valid identifiers, ").arg(valid) +
        QString("%1/5 positive responses").arg(positiveResponses);
    if (positiveResponses == 5 && valid + int(vinNotProgrammed) == 5)
        emit LOG_I(summary, true, true);
    else
        emit LOG_W(summary, true, true);
    diagnostic_unresolved = unresolved;
    if (forOperation) {
        sh7059_cal_id = calId;
        sh7059_identity_confirmed = !calId.isEmpty() || !ecuId.isEmpty();
        if (cmd_type == "read") {
            ecuCalDef->RomId.clear();
            if (!calId.isEmpty()) ecuCalDef->RomId += QString::fromLatin1(calId) + "_";
            if (!ecuId.isEmpty()) ecuCalDef->RomId += QString::fromLatin1(ecuId.toHex().toUpper()) + "_";
        }
    }
    // Standalone identification never changes the loaded image or its filename.
    return !unresolved && !kill_process;
}

void FlashEcuSubaruHitachiSH72543rCan::execute_operation(int ret)
{
    int result = STATUS_ERROR;
    switch (ret)
    {
        case QMessageBox::Ok:
        {
            if (!kill_process) {
                QScopedValueRollback<bool> writing(write_in_progress, cmd_type != "read");
                emit LOG_I("Connecting to Subaru ECU Hitachi CAN bootloader, please wait...", true, true);
                result = connect_bootloader();

                if (result == STATUS_SUCCESS)
                {
                    if (cmd_type == "read")
                    {
                        emit LOG_I("Reading ROM from ECU Subaru using CAN", true, true);
                        result = read_mem(flashdevices[mcu_type_index].fblocks[0].start, flashdevices[mcu_type_index].romsize);
                    }
                    else if (cmd_type == "write" || cmd_type == "test_write")
                    {
                        if (cmd_type == "write" && kernel_alive && QMessageBox::question(this, tr("Recovery confirmation"),
                            tr("The on-board programming kernel is active. Continue the existing recovery write using the selected ROM? Verify ECU and image compatibility first."),
                            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
                        {
                            emit LOG_W("Recovery write not confirmed; no erase requested.", true, true);
                            result = STATUS_ERROR;
                        }
                        else {
                            emit LOG_I(cmd_type == "test_write" ? "Test writing ROM (stops before erase)" : "Writing ROM to ECU Subaru using CAN", true, true);
                            result = write_mem();
                        }
                    }
                }
            }
            // The upstream in-car path quiets other modules. Restore them only
            // when the ECU exchange is resolved and no destructive failure is in progress.
            if (car_quieted) {
                if (!diagnostic_unresolved && (result == STATUS_SUCCESS || !erase_started)) {
                    if (!broadcast_frames(true))
                        emit LOG_W("Vehicle module wake-up not confirmed. Check vehicle state.", true, true);
                } else {
                    emit LOG_W("Vehicle modules may remain quiet. Recovery/state check required; no default-session broadcast sent.", true, true);
                }
            }
            if (result != STATUS_SUCCESS) {
                emit LOG_E("Hitachi operation failed or cancelled.", true, true);
                if (cmd_type != "read" && !erase_started && (kernel_alive || !entry_way.isEmpty()))
                    emit LOG_W("No erase requested by this operation. ECU may remain in programming mode; verify ECU state before another operation.", true, true);
            }

            if (result == STATUS_SUCCESS)
            {
                if (cmd_type == "read") {
                    const auto size = static_cast<qulonglong>(ecuCalDef->FullRomData.size());
                    QString message = tr("ROM range read successfully.\nRead size: %1 KiB (0x%2).\nClose this window to save the BIN.")
                        .arg(size / 1024).arg(size, 0, 16);
                    if (!read_cleanup_ok) {
                        message += tr("\nDiagnostic session cleanup was not confirmed. Check ECU state.");
                        QMessageBox::warning(this, tr("Read ROM"), message);
                    } else {
                        QMessageBox::information(this, tr("Read ROM"), message);
                    }
                } else if (stopped_before_erase) {
                    QMessageBox::information(this, tr("ECU Operation"),
                        QString(cmd_type == "test_write" ? tr("Test write completed: programming window confirmed. ") : tr("Stopped before erase. "))
                        + tr("Nothing was erased or written. ")
                        + (kernel_alive ? tr("The ECU was already in recovery mode.") : tr("Cycle ignition to return to the application.")));
                } else {
                    // Programming has succeeded. The operator's response only confirms
                    // ignition handling; it cannot change the programming result.
                    QScopedValueRollback<bool> awaitingIgnition(write_in_progress, true);
                    const int confirmation = QMessageBox::information(this, tr("ECU Operation"),
                        tr("Programming completed successfully.\nECU checksum verified.\nPlease turn the ignition OFF, then press OK."),
                        QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel);
                    if (confirmation == QMessageBox::Ok)
                        emit LOG_I("Operator confirmed ignition OFF. ECU startup has not been verified.", true, true);
                    else
                        emit LOG_W("Ignition OFF not confirmed. ECU checksum verified; ECU startup has not been verified.", true, true);
                }
            }
            else
            {
                QMessageBox::warning(this, tr("ECU Operation"), "ECU operation failed. See the log above for details.");
            }
            break;
        }
        case QMessageBox::Cancel:
            emit LOG_D("Operation canceled", true, true);
            break;
        default:
            QMessageBox::warning(this, tr("Connecting to ECU"), "Unknown operation selected!");
            emit LOG_D("Unknown operation selected!", true, true);
            break;
    }
}

FlashEcuSubaruHitachiSH72543rCan::~FlashEcuSubaruHitachiSH72543rCan()
{
    delete ui;
}

void FlashEcuSubaruHitachiSH72543rCan::closeEvent(QCloseEvent *event)
{
    if (write_in_progress || operation_active) {
        event->ignore();
        if (write_in_progress || cmd_type != "read")
            emit LOG_W("Cannot close while Hitachi programming is in progress.", true, true);
        return;
    }
    kill_process = true;
    QDialog::closeEvent(event);
}

void FlashEcuSubaruHitachiSH72543rCan::reject()
{
    if (write_in_progress || operation_active) return;
    kill_process = true;
    QDialog::reject();
}

void FlashEcuSubaruHitachiSH72543rCan::request_stop()
{
    // Stop is an explicit read cancellation, never a request to close the dialog.
    if (!operation_active || write_in_progress || cmd_type != "read" || kill_process)
        return;
    kill_process = true;
    ui->stopButton->setEnabled(false);
    ui->stopButton->setText(tr("Stopping..."));
    emit LOG_I("Stopping the read after the current request...", true, true);
}

/*
 * Connect to Subaru TCU Hitachi CAN bootloader
 *
 * @return success
 */
int FlashEcuSubaruHitachiSH72543rCan::connect_bootloader()
{
    using namespace HitachiSh7254rReply;
    if (!serial->is_serial_port_open() || kill_process) return STATUS_ERROR;
    QByteArray received;
    // Do not probe a programming window during an ordinary Read or Read ident.
    // Retain upstream's existing recovery detection for Write and Test Write.
    if (cmd_type != "read") {
        const auto probe = programming_exchange(request_download_message(), received,
            0x34, {0x74, 0x20, 0x01, 0x04}, 0, 50);
        if (probe == Result::Positive) {
            kernel_alive = true;
            emit LOG_I("Existing on-board programming kernel detected.", true, true);
            return STATUS_SUCCESS;
        }
        if (probe != Result::Negative && probe != Result::Timeout) {
            emit LOG_E("Programming kernel state is uncertain; nothing erased.", true, true);
            return STATUS_ERROR;
        }
    }
    if (!read_identifiers(true)) return STATUS_ERROR;
    if (flashdevices[mcu_type_index].romsize == 0x180000 && !sh7059_identity_confirmed) {
        emit LOG_E("SH7059 identification failed; no valid identifier received.", true, true);
        return STATUS_ERROR;
    }
    if (cmd_type == "read") return STATUS_SUCCESS;
    if (!prewrite_conditions()) return STATUS_ERROR;
    // A generic NRC 22 on a larger download window is not a size proof.
    // For ordinary SH7059 access, verify the live read-only geometry before
    // entering the programming kernel. No extra access is attempted in recovery.
    if (flashdevices[mcu_type_index].romsize == 0x180000 && !confirm_sh7059_geometry())
        return STATUS_ERROR;
    // Preserve the upstream ECU-reported bench/in-car selection.
    auto mode = programming_exchange(QByteArray::fromHex("000007E0A8000000D7"), received, 0xA8, {0xE8}, 0, 200);
    if (mode != Result::Positive && mode != Result::Negative && mode != Result::Timeout) return STATUS_ERROR;
    programming_mode = mode == Result::Positive && received.size() == 6 ? uint8_t(received.at(5)) : -1;
    emit LOG_I("Programming mode (SSM D7): " + (programming_mode < 0 ? QString("no valid response") : QString::number(programming_mode, 16).toUpper()), true, true);
    const auto flag = programming_exchange(QByteArray::fromHex("000007E0A80000013B"), received, 0xA8, {0xE8}, 0, 200);
    if (flag != Result::Positive && flag != Result::Negative && flag != Result::Timeout) return STATUS_ERROR;
    return STATUS_SUCCESS;
}

/*
 * Read memory from Subaru TCU Hitachi CAN bootloader
 *
 * @return success
 */
bool FlashEcuSubaruHitachiSH72543rCan::send_checked_frame(const QByteArray &request, bool cleanup)
{
    if ((!cleanup && kill_process) || !serial->is_serial_port_open())
        return false;
    bool ok;
    if (serial->isDirectConnection())
        ok = serial->write_serial_frame_checked(request);
    else {
        serial->write_serial_data_echo_check(request);
        ok = serial->is_serial_port_open();
    }
    if (!ok) emit LOG_E("Hitachi request was not accepted by the transport.", true, true);
    return ok;
}

bool FlashEcuSubaruHitachiSH72543rCan::read_exchange(
    const QByteArray &request, QByteArray &response, uint8_t service,
    std::initializer_list<uint8_t> positive, int exactSize, int settleMs, bool cleanup, bool rangeBoundary)
{
    using namespace HitachiSh7254rReply;
    diagnostic_unresolved = false;
    if (!send_checked_frame(request, cleanup)) { diagnostic_unresolved = true; return false; }
    if (settleMs) delay(settleMs);
    QElapsedTimer timer;
    timer.start();
    bool pending = false;
    const auto result = wait(response, service, positive, exactSize,
        read_timeout_ms, read_pending_ms,
        [&](int ms) {
            const auto frame = serial->read_serial_data(static_cast<uint16_t>(ms));
            const auto kind = classify(frame, service, positive, exactSize);
            if (kind == Result::Pending) pending = true;
            else if (kind == Result::Positive || kind == Result::Negative) pending = false;
            return frame;
        },
        [&] { return timer.elapsed(); },
        [&] { return !cleanup && kill_process; },
        [&] { return serial->last_receive_failed() || !serial->is_serial_port_open(); });
    diagnostic_unresolved = pending || result == Result::TransportError || result == Result::PendingTimeout || result == Result::Cancelled;
    if (result == Result::Positive) return true;
    if (rangeBoundary && result == Result::Negative && response == QByteArray::fromHex("000007E87F2331"))
        return false; // Expected at a flash boundary; caller must verify the image/geometry.
    const char *reason = failureReason(result);
    emit LOG_E(QString("Hitachi diagnostic request 0x%1 failed: %2")
               .arg(service, 2, 16, QLatin1Char('0')).arg(reason), true, true);
    return false;
}

bool FlashEcuSubaruHitachiSH72543rCan::finish_read_session()
{
    QByteArray response;
    const bool ok = read_exchange(QByteArray::fromHex("000007E01001"), response,
                                  0x10, {0x50, 0x01}, 0, 0, true);
    if (!ok)
        emit LOG_W("Diagnostic session cleanup was not confirmed; check ECU state.", true, true);
    return ok;
}

int FlashEcuSubaruHitachiSH72543rCan::read_mem(uint32_t start_addr, uint32_t length)
{
    // This driver exposes complete selected-model reads, not arbitrary ranges.
    // Reject invalid geometry before sending any session request.
    const auto &device = flashdevices[mcu_type_index];
    const uint32_t pagesize = 0x400;
    if (kill_process || kernel_alive || start_addr != 0 || length != device.romsize ||
        (length != 0x180000 && length != 0x200000 && length != 0x280000) ||
        (length == 0x180000 && !sh7059_identity_confirmed) || length % pagesize)
    {
        emit LOG_E("Invalid or unavailable Hitachi ROM read geometry.", true, true);
        return STATUS_ERROR;
    }

    QByteArray image;
    const int status = read_image(length, image);
    if (diagnostic_unresolved) {
        read_cleanup_ok = false;
        emit LOG_W("Read exchange unresolved; diagnostic cleanup not attempted. Check ECU state.", true, true);
    } else {
        read_cleanup_ok = finish_read_session();
    }
    if (status != STATUS_SUCCESS || kill_process)
        return STATUS_ERROR;

    const uint32_t actualSize = static_cast<uint32_t>(image.size());
    if (actualSize == 0x180000 && !sh7059_cal_id.isEmpty() && image.mid(0x19040, 8) != sh7059_cal_id && image.mid(0x18FC4, 8) != sh7059_cal_id)
    {
        emit LOG_E("SH7059 readback calibration does not match the identified target.", true, true);
        return STATUS_ERROR;
    }
    if (actualSize != length) {
        const auto *profile = rom_checksum_profile::verifiedSmallerReadback(image.constData(), actualSize,
            sh7059_cal_id.constData(), static_cast<std::size_t>(sh7059_cal_id.size()));
        if (!profile || actualSize >= length) return STATUS_ERROR;
        // Record the actual readback model, not the originally selected model.
        ecuCalDef->McuType = QString::fromLatin1(profile->mcu);
        ecuCalDef->FlashMethod = QString::fromLatin1(profile->protocol);
        emit LOG_W(QString("Selected model mismatch: verified %1 readback (%2 KiB).")
            .arg(ecuCalDef->McuType).arg(actualSize / 1024), true, true);
    }
    ecuCalDef->FullRomData = image;
    emit LOG_I("Selected ROM range read completely. Close the operation window to save the BIN.", true, true);
    return STATUS_SUCCESS;
}

bool FlashEcuSubaruHitachiSH72543rCan::begin_read_session()
{
    QByteArray received;
    if (!read_exchange(QByteArray::fromHex("000007E01003"), received,
                       0x10, {0x50, 0x03}, 0, 200))
        return false;

    emit LOG_I("Starting seed request...", true, true);
    if (!read_exchange(QByteArray::fromHex("000007E02701"), received,
                       0x27, {0x67, 0x01}, 0, 200))
        return false;
    if (received.size() < 10)
    {
        emit LOG_E("Invalid Hitachi seed response length.", true, true);
        return false;
    }
    const QByteArray seed = received.mid(6, 4);
    const QByteArray seed_key = generate_can_seed_key(seed);
    QByteArray output = QByteArray::fromHex("000007E02702");
    output.append(seed_key);
    if (!read_exchange(output, received, 0x27, {0x67, 0x02}, 0, 200))
        return false;
    return true;
}

bool FlashEcuSubaruHitachiSH72543rCan::confirm_sh7059_geometry()
{
    // This is additional read-only evidence, not a second programming route.
    // Only the normal application can provide it. Preserve the existing strict
    // larger-window rule when the calibration identity is unavailable.
    sh7059_geometry_confirmed = false;
    if (sh7059_cal_id.isEmpty()) return true;
    const auto &rom = ecuCalDef->FullRomData;
    const uint32_t calAddr = rom.mid(0x19040, 8) == sh7059_cal_id ? 0x19040 :
                            rom.mid(0x18FC4, 8) == sh7059_cal_id ? 0x18FC4 : 0;
    if (!calAddr) return true; // Existing write admission rejects a CAL mismatch.
    emit LOG_I("SH7059: verifying live flash geometry before programming.", true, true);
    QByteArray reply;
    auto page = [&](uint32_t addr, bool boundary = false) {
        QByteArray request = QByteArray::fromHex("000007E02324000000000400");
        request[7] = char((addr >> 16) & 0xFF);
        request[8] = char((addr >> 8) & 0xFF);
        request[9] = char(addr & 0xFF);
        return read_exchange(request, reply, 0x23, {0x63}, 0x405, 0, false, boundary);
    };
    bool confirmed = false;
    if (begin_read_session()) {
        if (page(0x180000, true)) {
            emit LOG_E("SH7059 geometry mismatch: the ECU reads beyond 1.5 MiB. Nothing erased.", true, true);
        } else if (!diagnostic_unresolved && reply == QByteArray::fromHex("000007E87F2331")) {
            confirmed = page(0x8000) && uint8_t(reply.at(5)) == 0x55 && uint8_t(reply.at(6)) == 0x55 &&
                        page(0x17FC00) && uint8_t(reply.at(5 + 0x400 - 0xE)) == 0xAA &&
                        uint8_t(reply.at(6 + 0x400 - 0xE)) == 0xAA &&
                        page(calAddr & ~uint32_t(0x3FF)) && reply.mid(5 + (calAddr & 0x3FF), 8) == sh7059_cal_id;
        }
    }
    if (diagnostic_unresolved || !finish_read_session()) {
        emit LOG_E("SH7059 read-only geometry exchange unresolved; nothing erased.", true, true);
        return false;
    }
    if (!confirmed) {
        emit LOG_E("SH7059 live geometry or calibration identity not confirmed; nothing erased.", true, true);
        return false;
    }
    sh7059_geometry_confirmed = true;
    emit LOG_I("SH7059 live geometry: 1.5 MiB boundary, boot markers and CAL ID confirmed.", true, true);
    return true;
}

int FlashEcuSubaruHitachiSH72543rCan::read_image(uint32_t length, QByteArray &image)
{
    const uint32_t pagesize = 0x400;
    QByteArray received;
    if (!begin_read_session()) return STATUS_ERROR;
    emit LOG_I("Reading selected ROM range; physical flash size is not independently verified.", true, true);
    QByteArray output = QByteArray::fromHex("000007E02324000000000400");
    image.reserve(static_cast<int>(length));
    QElapsedTimer timer;
    timer.start();
    for (uint32_t addr = 0; addr < length; addr += pagesize)
    {
        if (kill_process) return STATUS_ERROR;
        output[7] = char((addr >> 16) & 0xFF);
        output[8] = char((addr >> 8) & 0xFF);
        output[9] = char(addr & 0xFF);
        const bool supportedBoundary = addr == 0x180000 || addr == 0x200000;
        if (!read_exchange(output, received, 0x23, {0x63}, 5 + pagesize, 0, false, supportedBoundary))
        {
            if (supportedBoundary && !kill_process && !diagnostic_unresolved &&
                received == QByteArray::fromHex("000007E87F2331") && static_cast<uint32_t>(image.size()) == addr &&
                rom_checksum_profile::verifiedSmallerReadback(image.constData(), addr,
                    sh7059_cal_id.constData(), static_cast<std::size_t>(sh7059_cal_id.size()))) {
                emit LOG_W(QString("ECU rejected the next page at 0x%1; smaller ROM layout, checksum and CAL ID confirmed.")
                    .arg(addr, 0, 16), true, true);
                set_progressbar_value(100);
                return kill_process ? STATUS_ERROR : STATUS_SUCCESS;
            }
            emit LOG_E(QString("ROM read stopped at 0x%1; incomplete or unverified image discarded.").arg(addr, 0, 16), true, true);
            return STATUS_ERROR;
        }
        image.append(received.mid(5));
        const auto elapsed = timer.restart();
        const auto speed = elapsed > 0 ? (pagesize * 1000 / elapsed) : 0;
        const auto remaining = speed > 0 ? (length - addr - pagesize) / speed : 0;
        emit LOG_I(QString("Kernel read addr: 0x%1 length: 0x%2, %3 B/s, %4 s remain")
                   .arg(addr, 8, 16, QLatin1Char('0')).arg(pagesize, 0, 16).arg(speed).arg(remaining), true, true);
        set_progressbar_value(static_cast<int>(100ULL * (addr + pagesize) / length));
    }

    return !kill_process && static_cast<uint32_t>(image.size()) == length
        ? STATUS_SUCCESS : STATUS_ERROR;
}

/*
 * Write memory to Subaru Hitachi CAN 32bit ECUs, on board kernel
 *
 * @return success
 */

int FlashEcuSubaruHitachiSH72543rCan::write_mem()
{
    QByteArray filedata;
    QString file_name_str;
    QString filename;

    filedata = ecuCalDef->FullRomData;
    const auto &device = flashdevices[mcu_type_index];
    const rom_checksum_profile::Profile *profile = nullptr;
    for (const auto &p : rom_checksum_profile::profiles)
        if (p.size == device.romsize) profile = &p;
    if (!profile || rom_checksum_profile::inspect(*profile, filedata.constData(),
            std::size_t(filedata.size())).state != rom_checksum_profile::State::Pass) {
        emit LOG_E("ROM layout or checksum invalid; nothing erased.", true, true);
        return STATUS_ERROR;
    }
    if (device.romsize == 0x180000 && !kernel_alive) {
        if (!sh7059_identity_confirmed) {
            emit LOG_E("SH7059 normal-access identification not confirmed; nothing erased.", true, true);
            return STATUS_ERROR;
        }
        if (sh7059_cal_id.isEmpty())
            emit LOG_W("ECU CAL ID is unavailable; exact ROM calibration match cannot be verified.", true, true);
        else if (filedata.mid(0x19040, 8) != sh7059_cal_id && filedata.mid(0x18FC4, 8) != sh7059_cal_id) {
            emit LOG_E("ECU CAL ID does not match the loaded ROM CAL ID. Write cancelled.", true, true);
            return STATUS_ERROR;
        }
    }

    // Refuse to start (before anything is erased) if the image does not cover every flashed block of the
    // memory model. Otherwise the transfer loop would read past the end of the image, e.g. a 2 MB file
    // opened against the 2.5 MB SH72544R model.
    uint32_t rom_end = 0;
    for (unsigned b = 0; b < flashdevices[mcu_type_index].numblocks; b++)
    {
        uint32_t end = flashdevices[mcu_type_index].fblocks[b].start + flashdevices[mcu_type_index].fblocks[b].len;
        if (end > rom_end)
            rom_end = end;
    }
    if ((uint32_t)filedata.length() < rom_end)
    {
        emit LOG_E("ROM image is " + QString::number(filedata.length()) + " bytes, memory model " + QString(flashdevices[mcu_type_index].name)
                   + " needs " + QString::number(rom_end) + " bytes. Nothing was erased.", true, true);
        return STATUS_ERROR;
    }
    // The image must be exactly the memory model's size: a 2.5 MB SH72544R image under the 2 MB SH72543R model would
    // otherwise have only its first 2 MB written.
    if ((uint32_t)filedata.length() != flashdevices[mcu_type_index].romsize)
    {
        emit LOG_E("ROM image is " + QString::number(filedata.length()) + " bytes, memory model " + QString(flashdevices[mcu_type_index].name)
                   + " is " + QString::number(flashdevices[mcu_type_index].romsize) + " bytes. Pick the protocol of this ROM's ECU. Nothing was erased.", true, true);
        return STATUS_ERROR;
    }

    QScopedArrayPointer<uint8_t> data_array(new uint8_t[filedata.length()]);

    int block_modified[16] = {0,1,1};   // assume blocks after 0x8000 are modified

    unsigned bcnt;  // 13 blocks in M32R_512kB, but kernelmemorymodels.h has 11. Of these 11, the first 3 are not flashed by OBK
    unsigned blockno;

    //encrypt the data
    filedata = encrypt_payload(filedata, filedata.length());
    if (static_cast<uint32_t>(filedata.length()) != flashdevices[mcu_type_index].romsize)
    {
        emit LOG_E("Payload transformation returned an unexpected length; nothing erased.", true, true);
        return STATUS_ERROR;
    }

    for (int i = 0; i < filedata.length(); i++)
    {
        data_array[i] = filedata.at(i);
    }

    bcnt = 0;
    emit LOG_I("Blocks to flash: ", true, false);
    for (blockno = 0; blockno < flashdevices[mcu_type_index].numblocks; blockno++) {
        if (block_modified[blockno]) {
            emit LOG_I(QString::number(blockno) + ", ", false, false);
            bcnt += 1;
        }
    }
    emit LOG_I(" (total: " + QString::number(bcnt) + ")", false, true);

    if (bcnt)
    {
        emit LOG_I("--- preparing ECU flash programming ---", true, true);
        if (erase_mem())
        {
            emit LOG_I("--- programming preparation or erase failed ---", true, true);
            return STATUS_ERROR;
        }

        if (stopped_before_erase) return STATUS_SUCCESS;

        flashbytescount = 0;
        flashbytesindex = 0;

        for (blockno = 0; blockno < flashdevices[mcu_type_index].numblocks; blockno++)
        {
            if (block_modified[blockno])
            {
                flashbytescount += flashdevices[mcu_type_index].fblocks[blockno].len;
            }
        }

        emit LOG_I("--- Start writing ROM file to ECU flash memory ---", true, true);
        for (blockno = 0; blockno < flashdevices[mcu_type_index].numblocks; blockno++)  // hack so that only 1 flash loop done for the entire ROM above 0x8000
        {
            if (block_modified[blockno])
            {
                if (reflash_block(&data_array[flashdevices[mcu_type_index].fblocks->start], &flashdevices[mcu_type_index], blockno))
                {
                    emit LOG_I("Block " + QString::number(blockno) + " reflash failed.", true, true);
                    return STATUS_ERROR;
                }
                else
                {
                    flashbytesindex += flashdevices[mcu_type_index].fblocks[blockno].len;
                    emit LOG_I("Block " + QString::number(blockno) + " reflash complete.", true, true);
                }
            }
        }

    }
    else
    {
        emit LOG_E("No blocks programmed; ECU checksum verification was not performed.", true, true);
        return STATUS_ERROR;
    }

    return STATUS_SUCCESS;

}

/*
 * Upload kernel to Subaru Denso CAN (iso15765) 32bit ECUs
 *
 * @return success
 */
int FlashEcuSubaruHitachiSH72543rCan::reflash_block(const uint8_t *newdata, const struct flashdev_t *fdt, unsigned blockno)
{
    if (!fdt || !newdata || blockno >= fdt->numblocks)
        return STATUS_ERROR;
    uint32_t start_address;
    uint32_t pl_len;
    uint16_t maxblocks;
    uint16_t blockctr;
    uint32_t blockaddr;

    uint32_t start = fdt->fblocks[blockno].start;
    uint16_t blocksize = 0x100;
    unsigned long chrono;
    unsigned curspeed = 0, tleft = 0;
    QElapsedTimer timer;

    QByteArray output;
    QByteArray received;
    QByteArray msg;

    set_progressbar_value(0);

    start_address = fdt->fblocks[blockno].start;
    pl_len = fdt->fblocks[blockno].len;
    if (!pl_len || pl_len % blocksize || pl_len / blocksize > 0xFFFF)
        return STATUS_ERROR;
    maxblocks = pl_len / blocksize;

    QString start_addr = QString("%1").arg((uint32_t)start_address,8,16,QLatin1Char('0')).toUpper();
    QString length = QString("%1").arg((uint32_t)pl_len,8,16,QLatin1Char('0')).toUpper();
    msg = QString("Flash block addr: 0x" + start_addr + " len: 0x" + length).toUtf8();
    emit LOG_I(msg, true, true);

    // Direct Hitachi traces show that the next page can follow F6 immediately.
    // Keep legacy pacing for unvalidated memory models and remote transports.
    // Do not inject a keep-alive or any other diagnostic request here.
    const bool immediatePageAck = serial->isDirectConnection() &&
        (fdt->romsize == 0x180000 || fdt->romsize == 0x200000 || fdt->romsize == 0x280000);
    constexpr int pageSettleMs = 7;
    if (immediatePageAck)
        emit LOG_I("Hitachi direct write: no fixed inter-page delay; final page settling 7 ms.", true, true);
    else
        emit LOG_I(QString("Hitachi write: minimum %1 ms settling after each confirmed page.")
                   .arg(pageSettleMs), true, true);
    timer.start();
    for (blockctr = 0; blockctr < maxblocks; blockctr++)
    {
        if (kill_process)
            return STATUS_ERROR;

        blockaddr = start_address + blockctr * blocksize;
        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xE0);
        output.append((uint8_t)0xB6);
        output.append((uint8_t)(blockaddr >> 16) & 0xFF);
        output.append((uint8_t)(blockaddr >> 8) & 0xFF);
        output.append((uint8_t)blockaddr & 0xFF);
        
        for (int i = 0; i < blocksize; i++)
        {
            output.append((uint8_t)(newdata[i + blockaddr] & 0xFF));
        }
        // Every page is acknowledged or sent again; three failed tries in a row stop the write (page_write_retry.h).
        {
            PageWriteRetry::Options o;
            o.sid = 0xB6;
            // SH7059 retransmission safety is not established by the captures.
            // Stop on an uncertain acknowledgement instead of replaying a page.
            if (fdt->romsize == 0x180000) o.attempts = 1;
            o.address = blockaddr;
            o.answer_ms = serial_read_timeout;
            o.unit = "ECU";
            bool sendFailed = false;
            o.sendFailed = [&] { return sendFailed; };
            o.receiveFailed = [&] { return serial->last_receive_failed() || !serial->is_serial_port_open(); };
            o.ignore = [](const QByteArray &frame) {
                return HitachiSh7254rReply::classify(frame, 0xB6, {0xF6}) == HitachiSh7254rReply::Result::Foreign;
            };
            QString error = PageWriteRetry::write_page(
                [&]() { sendFailed = !send_checked_frame(output); if (!sendFailed && !immediatePageAck) delay(10); },
                [&](int ms) { return serial->read_serial_data(ms); },
                o, [&](const QString &line) { emit LOG_W(line, true, true); });
            if (!error.isEmpty())
            {
                emit LOG_E(error, true, true);
                return STATUS_ERROR;
            }
        }
        
        // Never advance before a positive page acknowledgement.
        // Keep the existing final-page pause before RequestTransferExit.
        if (!immediatePageAck || blockctr + 1 == maxblocks)
            delay(pageSettleMs);

        QString start_address = QString("%1").arg(start,8,16,QLatin1Char('0'));
        QString block_len = QString("%1").arg(blocksize,8,16,QLatin1Char('0')).toUpper();
        msg = QString("Kernel write addr: 0x%1 length: 0x%2, %3 B/s %4 s remain").arg(start_address).arg(block_len).arg(curspeed, 6, 10, QLatin1Char(' ')).arg(tleft, 6, 10, QLatin1Char(' ')).toUtf8();
        emit LOG_I(msg, true, true);

        start += blocksize;

        chrono = timer.elapsed();
        timer.start();

        if (!chrono) {
            chrono += 1;
        }
        curspeed = blocksize * (1000.0f / chrono);  //avg B/s
        if (!curspeed) {
            curspeed += 1;
        }

        const uint64_t done = uint64_t(flashbytesindex) + uint64_t(blockctr + 1) * blocksize;
        tleft = done < flashbytescount ? (flashbytescount - done) / curspeed : 0;
        if (tleft > 9999) {
            tleft = 9999;
        }
        tleft++;

        float pleft = (float)blockctr / (float)maxblocks * 100;
        set_progressbar_value(pleft);

    }

    emit LOG_I("Closing out Flashing of this block...", true, true);
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x37);

    if (programming_exchange(output, received, 0x37, {0x77}, 16000) != HitachiSh7254rReply::Result::Positive)
    {
        emit LOG_E("Transfer completion not confirmed; ECU state may be uncertain.", true, true);
        return STATUS_ERROR;
    }
    emit LOG_I("Flashing of block closed", true, true);

    delay(100);

    emit LOG_I("Verifying checksum...", true, true);
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x31);
    output.append((uint8_t)0x01);
    output.append((uint8_t)0x02);
    output.append((uint8_t)0x02);
    output.append((uint8_t)0x01);

    if (programming_exchange(output, received, 0x31, {0x71, 0x01, 0x02, 0x02}, 60000) != HitachiSh7254rReply::Result::Positive)
    {
        emit LOG_E("ECU checksum confirmation failed; image match is not established.", true, true);
        return STATUS_ERROR;
    }
    emit LOG_I("ECU checksum confirmed (not a byte-for-byte image verification).", true, true);
    set_progressbar_value(100);
    return STATUS_SUCCESS;
}

/*
 * Erase Subaru Hitachi ECU CAN (iso15765)
 *
 * @return success
 */
/*
 * The RequestDownload message (header included). The download window is the flashed block of the selected memory model:
 * 0x006000 / 0x1FA000 for SH72543R (2 MB) and 0x006000 / 0x27A000 for SH72544R (2.5 MB). Address and length are sent as
 * 3 bytes each (format 0x33). `length_override` (non-zero) asks for another length, for the flash size check in erase_mem.
 *
 * @return the message, empty when the memory model has no usable flash block
 */
QByteArray FlashEcuSubaruHitachiSH72543rCan::request_download_message(uint32_t length_override)
{
    QByteArray output;

    if (flashdevices[mcu_type_index].numblocks < 2)
    {
        emit LOG_E("Memory model has no flash block to write", true, true);
        return output;
    }
    uint32_t dl_start = flashdevices[mcu_type_index].fblocks[1].start;
    uint32_t dl_len = length_override ? length_override : flashdevices[mcu_type_index].fblocks[1].len;
    if (dl_start > 0xFFFFFF || dl_len > 0xFFFFFF)
    {
        emit LOG_E("Download window does not fit 3-byte address/length", true, true);
        return output;
    }

    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x34);
    output.append((uint8_t)0x04);
    output.append((uint8_t)0x33);
    output.append((uint8_t)((dl_start >> 16) & 0xFF));
    output.append((uint8_t)((dl_start >> 8) & 0xFF));
    output.append((uint8_t)(dl_start & 0xFF));
    output.append((uint8_t)((dl_len >> 16) & 0xFF));
    output.append((uint8_t)((dl_len >> 8) & 0xFF));
    output.append((uint8_t)(dl_len & 0xFF));
    return output;
}

HitachiSh7254rReply::Result FlashEcuSubaruHitachiSH72543rCan::programming_exchange(
    const QByteArray &request, QByteArray &response, uint8_t service,
    std::initializer_list<uint8_t> positive, int completionMs, int settleMs)
{
    using namespace HitachiSh7254rReply;
    response.clear();
    if (diagnostic_unresolved || request.isEmpty() || !send_checked_frame(request)) {
        diagnostic_unresolved = true;
        return Result::TransportError;
    }
    if (settleMs) delay(settleMs);
    QElapsedTimer timer;
    timer.start();
    const auto read = [&](int ms) { return serial->read_serial_data(static_cast<uint16_t>(ms)); };
    const auto elapsed = [&] { return timer.elapsed(); };
    const auto failed = [&] { return serial->last_receive_failed() || !serial->is_serial_port_open(); };
    const auto status = completionMs > 0
        ? waitCompletion(response, service, positive, completionMs, serial_read_timeout, read, elapsed, failed)
        : wait(response, service, positive, 0, serial_read_timeout, 5000, read, elapsed,
               [&] { return kill_process; }, failed);
    if (status == Result::TransportError || status == Result::PendingTimeout ||
        status == Result::Invalid || status == Result::Cancelled)
        diagnostic_unresolved = true;
    if (status != Result::Positive)
    {
        const QString message = QString("Hitachi request 0x%1: %2").arg(service, 2, 16, QLatin1Char('0')).arg(failureReason(status));
        if (status == Result::TransportError || status == Result::PendingTimeout) emit LOG_E(message, true, true);
        else emit LOG_W(message, true, true);
    }
    return status;
}

int FlashEcuSubaruHitachiSH72543rCan::erase_mem()
{
    using namespace HitachiSh7254rReply;
    if (kill_process || !serial->is_serial_port_open()) return STATUS_ERROR;
    if (kernel_alive) {
        entry_way = "the kernel was already running";
        emit LOG_W("Existing recovery state: ECU voltage/RPM unavailable; verify stopped engine and stable supply.", true, true);
    } else {
        if (enter_kernel_session() != STATUS_SUCCESS) return STATUS_ERROR;
        if (car_quieted) delay(900); // Preserve upstream's in-car settling time.
    }
    QByteArray received;
    const auto size = flashdevices[mcu_type_index].romsize;
    const uint32_t largerWindow = size == 0x180000 ? 0x1F0000 : size == 0x200000 ? 0x27A000 : 0;
    if (largerWindow) {
        const auto probe = programming_exchange(request_download_message(largerWindow), received,
            0x34, {0x74, 0x20, 0x01, 0x04}, 0, 200);
        if (probe == Result::Positive) {
            emit LOG_E("ECU accepts a larger flash window; selected memory model is incompatible. Nothing erased.", true, true);
            return STATUS_ERROR;
        }
        // NRC 22 alone does not establish size. The observed SH7059 reply
        // can be handled only after independent, fresh read-only geometry
        // verification in this normal-access operation. All other refusals
        // and all recovery paths retain the strict range rejection rule.
        const bool rangeRejected = probe == Result::Negative && received == QByteArray::fromHex("000007E87F3431");
        const bool verified7059 = probe == Result::Negative && size == 0x180000 && !kernel_alive &&
            sh7059_geometry_confirmed && received == QByteArray::fromHex("000007E87F3422");
        if (!rangeRejected && !verified7059) {
            emit LOG_E("Flash size compatibility check inconclusive; nothing erased.", true, true);
            return STATUS_ERROR;
        }
        if (verified7059)
            emit LOG_I("Larger window returned NRC 22; live SH7059 geometry was independently confirmed.", true, true);
        else
            emit LOG_W("Larger flash window rejected; exact physical ECU identity is not independently verified.", true, true);
    }
    if (programming_exchange(request_download_message(), received,
            0x34, {0x74, 0x20, 0x01, 0x04}, 0, 200) != Result::Positive) {
        emit LOG_E("Selected download window not confirmed; nothing erased.", true, true);
        return STATUS_ERROR;
    }
    emit LOG_I("The on-board kernel runs (" + entry_way + "). Nothing has been erased yet.", true, true);
    if (cmd_type == "test_write") {
        stopped_before_erase = true;
        emit LOG_I("Test write: stopped before erase. Nothing was erased or written.", true, true);
        return STATUS_SUCCESS;
    }
    QMessageBox confirm(QMessageBox::Warning, tr("Write ECU"),
        tr("The ECU's on-board kernel is running. Nothing has been erased yet.\n\n"
           "Erase and write: do not touch the ignition, adapter or cable until programming is complete.\n\n")
        + QString(kernel_alive ? tr("Stop: ECU stays in recovery mode; nothing has been erased by this operation.") :
                                  tr("Stop: nothing is erased; switch the ignition off and on to return to the application.")),
        QMessageBox::NoButton, this);
    QPushButton *erase_button = confirm.addButton(tr("Erase and write"), QMessageBox::AcceptRole);
    QPushButton *stop_button = confirm.addButton(tr("Stop"), QMessageBox::RejectRole);
    confirm.setDefaultButton(stop_button);
    confirm.setEscapeButton(stop_button);
    confirm.exec();
    if (confirm.clickedButton() != erase_button) {
        stopped_before_erase = true;
        emit LOG_I("Stopped by the user before erase; nothing was erased or written.", true, true);
        return STATUS_SUCCESS;
    }
    emit LOG_I("Erasing ECU ROM...", true, true);
    delay(100);
    // From here even an uncertain send can have modified flash. Never replay it.
    erase_started = true;
    if (programming_exchange(QByteArray::fromHex("000007E0310102010FFFFFFF"), received,
            0x31, {0x71, 0x01, 0x02, 0x01}, 50000) != Result::Positive) {
        emit LOG_E("Erase completion not confirmed; ECU state may be uncertain. Write stopped.", true, true);
        return STATUS_ERROR;
    }
    emit LOG_I("Flash erased! Starting flash write, do not power off!", true, true);
    return STATUS_SUCCESS;
}

QByteArray FlashEcuSubaruHitachiSH72543rCan::uds_request(uint16_t id, const QByteArray &payload, int settle_ms)
{
    using namespace HitachiSh7254rReply;
    if (diagnostic_unresolved || id != 0x7E0 || payload.isEmpty()) return {};
    QByteArray request = QByteArray::fromHex("000007E0");
    request.append(payload);
    QByteArray received;
    const uint8_t sid = uint8_t(payload.at(0));
    Result status = Result::Invalid;
    if ((sid == 0x10 || sid == 0x27) && payload.size() >= 2)
        status = programming_exchange(request, received, sid, {uint8_t(sid + 0x40), uint8_t(payload.at(1))}, 0, settle_ms);
    else if (sid == 0xA8)
        status = programming_exchange(request, received, sid, {0xE8}, 0, settle_ms);
    if (status == Result::Positive || status == Result::Negative) return received;
    if (status != Result::Timeout) diagnostic_unresolved = true;
    return {};
}

bool FlashEcuSubaruHitachiSH72543rCan::broadcast_frames(bool wake)
{
    struct frame_t { uint16_t id; QByteArray payload; int wait_ms; };
    const QList<frame_t> quiet = {
        { 0x7A2, QByteArray::fromHex("10C0"), 500 }, { 0x7DF, QByteArray::fromHex("1003"), 1000 }, { 0x7E1, QByteArray::fromHex("04"), 50 },
        { 0x7B0, QByteArray::fromHex("1003"), 50 }, { 0x7B0, QByteArray::fromHex("8502"), 50 }, { 0x7DF, QByteArray::fromHex("8502"), 200 },
        { 0x7B0, QByteArray::fromHex("8502"), 50 }, { 0x7DF, QByteArray::fromHex("8502"), 200 }, { 0x7DF, QByteArray::fromHex("280301"), 200 }
    };
    const QList<frame_t> awake = {
        { 0x7DF, QByteArray::fromHex("280001"), 50 }, { 0x7DF, QByteArray::fromHex("8501"), 50 }, { 0x7DF, QByteArray::fromHex("1001"), 50 }
    };
    for (const frame_t &f : (wake ? awake : quiet))
    {
        QByteArray output;
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)((f.id >> 8) & 0xFF));
        output.append((uint8_t)(f.id & 0xFF));
        output.append(f.payload);
        if (!send_checked_frame(output)) {
            diagnostic_unresolved = true;
            emit LOG_E("Vehicle module communication request failed; check vehicle state.", true, true);
            return false;
        }
        delay(f.wait_ms);
    }
    for (int i = 0; i < 16; i++) {
        const auto frame = serial->read_serial_data(serial_read_extra_short_timeout);
        if (serial->last_receive_failed() || !serial->is_serial_port_open()) {
            diagnostic_unresolved = true;
            return false;
        }
        if (frame.isEmpty()) return true;
    }
    emit LOG_W("Vehicle module reply drain did not become idle.", true, true);
    diagnostic_unresolved = true;
    return false;
}

int FlashEcuSubaruHitachiSH72543rCan::enter_kernel_session()
{
    auto positive = [](const QByteArray &r, uint8_t sid, uint8_t sub) { return r.length() > 5 && (uint8_t)r.at(4) == sid && (uint8_t)r.at(5) == sub; };
    auto refused = [](const QByteArray &r) { return r.length() > 6 && (uint8_t)r.at(4) == 0x7F && (uint8_t)r.at(5) == 0x10 && (uint8_t)r.at(6) != 0x78; };
    auto nrc = [](const QByteArray &r) { return r.length() > 4 ? FileActions::parse_nrc_message(r.mid(4, r.length() - 1)) : QString("no answer"); };

    auto send_key = [&](const QByteArray &seed_reply) -> int {
        if (!(seed_reply.length() > 9 && (uint8_t)seed_reply.at(4) == 0x67 && (uint8_t)seed_reply.at(5) == 0x01))
        {
            emit LOG_E("Wrong response from ECU to the seed request: " + nrc(seed_reply), true, true);
            return STATUS_ERROR;
        }
        emit LOG_I("Seed request ok", true, true);
        QByteArray key = QByteArray::fromHex("2702");
        key.append(generate_can_seed_key(seed_reply.mid(6, 4)));
        emit LOG_I("Sending seed key...", true, true);
        QByteArray received = uds_request(0x7E0, key);
        if (!positive(received, 0x67, 0x02))
        {
            emit LOG_E("Wrong response from ECU to the seed key: " + nrc(received), true, true);
            return STATUS_ERROR;
        }
        emit LOG_I("Seed key ok", true, true);
        return STATUS_SUCCESS;
    };

    // 1 = in, 0 = refused (try the other way), -1 = error (stop)
    auto bench = [&]() -> int {
        emit LOG_I("Requesting the bench programming session (10 43)...", true, true);
        QByteArray received = uds_request(0x7E0, QByteArray::fromHex("1043"));
        if (refused(received))
        {
            emit LOG_I("The ECU refused 10 43 (" + nrc(received) + ")", true, true);
            return 0;
        }
        if (!positive(received, 0x50, 0x43))
        {
            emit LOG_E("Wrong response from ECU to the bench session request (10 43): " + nrc(received), true, true);
            return -1;
        }
        emit LOG_I("Bench programming: accessing, please wait...", true, true);
        emit LOG_I("Starting seed request...", true, true);
        if (send_key(uds_request(0x7E0, QByteArray::fromHex("2701"))) != STATUS_SUCCESS)
            return -1;
        emit LOG_I("Requesting the programming session (10 42)...", true, true);
        received = uds_request(0x7E0, QByteArray::fromHex("1042"));
        if (positive(received, 0x50, 0x42))
        {
            entry_way = "bench way in: 10 43 / 10 42";
            return 1;
        }
        if (!refused(received))
        {
            emit LOG_E("Wrong response from ECU to the programming session request (10 42): " + nrc(received), true, true);
            return -1;
        }
        emit LOG_W("The ECU refused 10 42 (" + nrc(received) + ")", true, true);
        return 0;
    };

    auto in_car = [&]() -> int {
        // Keep upstream's in-car interlock, including bench-to-car fallback.
        // The value was measured before the first security-access request.
        if (prewrite_engine_running) {
            emit LOG_E("Engine is running; in-car programming refused. Nothing erased.", true, true);
            return -1;
        }
        emit LOG_I("In-car programming: accessing, please wait...", true, true);
        if (!car_quieted)
        {
            emit LOG_I("Quieting the other modules of the car...", true, true);
            car_quieted = true;
            if (!broadcast_frames(false)) return -1;
        }
        emit LOG_I("Starting seed request...", true, true);
        QByteArray received = uds_request(0x7E0, QByteArray::fromHex("2701"));
        if (diagnostic_unresolved) return -1;
        if (received.length() <= 4)
        {
            // 27 is answered in session 03 only: this ECU did not take the broadcast 10 03.
            emit LOG_I("No answer to the seed request: requesting the extended session (10 03) directly", true, true);
            received = uds_request(0x7E0, QByteArray::fromHex("1003"));
            if (!positive(received, 0x50, 0x03))
            {
                emit LOG_E("Wrong response from ECU to the extended session request (10 03): " + nrc(received), true, true);
                return -1;
            }
            received = uds_request(0x7E0, QByteArray::fromHex("2701"));
        }
        if (send_key(received) != STATUS_SUCCESS)
            return -1;

        // The captured tool's condition reads (SSM): the ECU checks its own conditions at 10 02; a running engine stops here.
        auto value = [&](const char *address) -> QByteArray {
            QByteArray r = uds_request(0x7E0, QByteArray::fromHex(address), 50);
            return (r.length() > 5 && (uint8_t)r.at(4) == 0xE8) ? r.mid(5) : QByteArray();
        };
        QByteArray flag_d5 = value("A8000000D5");
        QByteArray flag_13b = value("A80000013B");
        if (diagnostic_unresolved) return -1;
        emit LOG_I("In-car condition flags D5 " + (flag_d5.isEmpty() ? QString("-") : parse_message_to_hex(flag_d5))
                   + " / 13B " + (flag_13b.isEmpty() ? QString("-") : parse_message_to_hex(flag_13b)), true, true);

        emit LOG_I("Requesting the programming session (10 02)...", true, true);
        received = uds_request(0x7E0, QByteArray::fromHex("1002"));
        if (positive(received, 0x50, 0x02))
        {
            entry_way = "in-car way in: 10 03 / 10 02";
            return 1;
        }
        if (refused(received) && (uint8_t)received.at(6) == 0x22)
        {
            emit LOG_E("The ECU refused the programming session (10 02: " + nrc(received) + ", conditions not correct): the battery voltage is out of range, "
                       "or the engine is running or the car is moving. Nothing was erased.", true, true);
            return -1;
        }
        if (!refused(received))
        {
            emit LOG_E("Wrong response from ECU to the programming session request (10 02): " + nrc(received), true, true);
            return -1;
        }
        emit LOG_W("The ECU refused 10 02 (" + nrc(received) + ")", true, true);
        return 0;
    };

    bool car_by_mode = programming_mode >= 0 && programming_mode != 0xA0 && programming_mode != 0x20;
    int r;
    if (car_by_mode)
    {
        emit LOG_I("The ECU reports a car around (A8 00 00 00 D7 = " + QString::number(programming_mode, 16).toUpper() + "): in-car way first", true, true);
        r = in_car();
        if (r == 0)
        {
            emit LOG_W("Trying the bench way (10 43)", true, true);
            r = bench();
        }
    }
    else
    {
        emit LOG_I(programming_mode < 0 ? QString("No programming mode answer: bench way first")
                                        : "The ECU reports the bench (A8 00 00 00 D7 = " + QString::number(programming_mode, 16).toUpper() + "): bench way first", true, true);
        r = bench();
        if (r == 0)
        {
            emit LOG_I("Trying the in-car way (10 02)", true, true);
            r = in_car();
        }
    }
    if (r == 1)
        return STATUS_SUCCESS;
    if (r == 0)
        emit LOG_E("The ECU refused both ways into its programming session (10 43 and 10 02). Nothing was erased.", true, true);
    return STATUS_ERROR;
}


/*
 * Generate tcu hitachi can seed key from received seed bytes
 *
 * @return seed key (4 bytes)
 */
QByteArray FlashEcuSubaruHitachiSH72543rCan::generate_can_seed_key(QByteArray requested_seed)
{
    QByteArray key;

    const uint16_t keytogenerateindex[]={
//1
//        0x78B1, 0x4625, 0x201C, 0x9EA5,
//        0xAD6B, 0x35F4, 0xFD21, 0x5E71,
//        0xB046, 0x7F4A, 0x4B75, 0x93F9,
//        0x1895, 0x8961, 0x3ECC, 0x862B
//Normal2
        0x794B, 0x3CAF, 0x3019, 0x8B57,
        0x52A0, 0xA77C, 0x38C9, 0xB0B5,
        0x6520, 0x3B66, 0xA09D, 0x2877,
        0x479F, 0xB685, 0x7568, 0x84D7
    };

    const uint8_t indextransformation[]={
        0x5, 0x6, 0x7, 0x1, 0x9, 0xC, 0xD, 0x8,
        0xA, 0xD, 0x2, 0xB, 0xF, 0x4, 0x0, 0x3,
        0xB, 0x4, 0x6, 0x0, 0xF, 0x2, 0xD, 0x9,
        0x5, 0xC, 0x1, 0xA, 0x3, 0xD, 0xE, 0x8
    };

    key = calculate_seed_key(requested_seed, keytogenerateindex, indextransformation);

    return key;
}

/*
 * Calculate subaru tcu hitachi seed key from received seed bytes
 *
 * @return seed key (4 bytes)
 */
QByteArray FlashEcuSubaruHitachiSH72543rCan::calculate_seed_key(QByteArray requested_seed, const uint16_t *keytogenerateindex, const uint8_t *indextransformation)
{
    QByteArray key;

    uint32_t seed, index;
    uint16_t wordtogenerateindex, wordtobeencrypted, encryptionkey;
    int ki, n;

    seed = (requested_seed.at(0) << 24) & 0xFF000000;
    seed += (requested_seed.at(1) << 16) & 0x00FF0000;
    seed += (requested_seed.at(2) << 8) & 0x0000FF00;
    seed += requested_seed.at(3) & 0x000000FF;
    //seed = reconst_32(seed8);

    for (ki = 15; ki >= 0; ki--) {

        wordtogenerateindex = seed;
        wordtobeencrypted = seed >> 16;
        index = wordtogenerateindex ^ keytogenerateindex[ki];
        index += index << 16;
        encryptionkey = 0;

        for (n = 0; n < 4; n++) {
            encryptionkey += indextransformation[(index >> (n * 4)) & 0x1F] << (n * 4);
        }

        encryptionkey = (encryptionkey >> 3) + (encryptionkey << 13);
        seed = (encryptionkey ^ wordtobeencrypted) + (wordtogenerateindex << 16);
    }

    seed = (seed >> 16) + (seed << 16);

    key.clear();
    key.append((uint8_t)(seed >> 24));
    key.append((uint8_t)(seed >> 16));
    key.append((uint8_t)(seed >> 8));
    key.append((uint8_t)seed);

    //write_32b(seed, key);

    return key;
}
/*
 * Encrypt upload data
 *
 * @return encrypted data
 */

QByteArray FlashEcuSubaruHitachiSH72543rCan::encrypt_payload(QByteArray buf, uint32_t len)
{
    QByteArray encrypted;

    const uint16_t keytogenerateindex[]={
//	0x5FB1, 0xA7CA, 0x42DA, 0xB740
       0xB740, 0x42DA, 0xA7CA, 0x5FB1
    };

    const uint8_t indextransformation[]={
        0x5, 0x6, 0x7, 0x1, 0x9, 0xC, 0xD, 0x8,
        0xA, 0xD, 0x2, 0xB, 0xF, 0x4, 0x0, 0x3,
        0xB, 0x4, 0x6, 0x0, 0xF, 0x2, 0xD, 0x9,
        0x5, 0xC, 0x1, 0xA, 0x3, 0xD, 0xE, 0x8
    };

    encrypted = calculate_payload(buf, len, keytogenerateindex, indextransformation);

    return encrypted;
}

QByteArray FlashEcuSubaruHitachiSH72543rCan::decrypt_payload(QByteArray buf, uint32_t len)
{
    QByteArray decrypt;

    const uint16_t keytogenerateindex[]={
//	0xB740, 0x42DA, 0xA7CA, 0x5FB1
	0x5FB1, 0xA7CA, 0x42DA, 0xB740
    };

    const uint8_t indextransformation[]={
        0x5, 0x6, 0x7, 0x1, 0x9, 0xC, 0xD, 0x8,
        0xA, 0xD, 0x2, 0xB, 0xF, 0x4, 0x0, 0x3,
        0xB, 0x4, 0x6, 0x0, 0xF, 0x2, 0xD, 0x9,
        0x5, 0xC, 0x1, 0xA, 0x3, 0xD, 0xE, 0x8
    };

    decrypt = calculate_payload(buf, len, keytogenerateindex, indextransformation);

    return decrypt;
}

QByteArray FlashEcuSubaruHitachiSH72543rCan::calculate_payload(QByteArray buf, uint32_t len, const uint16_t *keytogenerateindex, const uint8_t *indextransformation)
{
    QByteArray encrypted;
    uint32_t datatoencrypt32, index;
    uint16_t wordtogenerateindex, wordtobeencrypted, encryptionkey;
    int ki, n;

    if (!buf.length() || !len) {
        return NULL;
    }

    encrypted.clear();

    len &= ~3;
    for (uint32_t i = 0; i < len; i += 4) {
        datatoencrypt32 = ((buf.at(i) << 24) & 0xFF000000) | ((buf.at(i + 1) << 16) & 0xFF0000) | ((buf.at(i + 2) << 8) & 0xFF00) | (buf.at(i + 3) & 0xFF);

        for (ki = 0; ki < 4; ki++) {

            wordtogenerateindex = datatoencrypt32;
            wordtobeencrypted = datatoencrypt32 >> 16;
            index = wordtogenerateindex ^ keytogenerateindex[ki];
            index += index << 16;
            encryptionkey = 0;

            for (n = 0; n < 4; n++) {
                encryptionkey += indextransformation[(index >> (n * 4)) & 0x1F] << (n * 4);
            }

            encryptionkey = (encryptionkey >> 3) + (encryptionkey << 13);
            datatoencrypt32 = (encryptionkey ^ wordtobeencrypted) + (wordtogenerateindex << 16);
        }

        datatoencrypt32 = (datatoencrypt32 >> 16) + (datatoencrypt32 << 16);

        encrypted.append((datatoencrypt32 >> 24) & 0xFF);
        encrypted.append((datatoencrypt32 >> 16) & 0xFF);
        encrypted.append((datatoencrypt32 >> 8) & 0xFF);
        encrypted.append(datatoencrypt32 & 0xFF);
        //encrypted.append(sub_encrypt(tempbuf));
    }
    return encrypted;
}

/*
 * Parse QByteArray to readable form
 *
 * @return parsed message
 */
QString FlashEcuSubaruHitachiSH72543rCan::parse_message_to_hex(QByteArray received)
{
    QString msg;

    for (int i = 0; i < received.length(); i++)
    {
        msg.append(QString("%1 ").arg((uint8_t)received.at(i),2,16,QLatin1Char('0')).toUtf8());
    }

    return msg;
}

void FlashEcuSubaruHitachiSH72543rCan::set_progressbar_value(int value)
{
    if (ui->progressbar)
        ui->progressbar->setValue(value);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
}

void FlashEcuSubaruHitachiSH72543rCan::delay(int timeout)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeout)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
}

