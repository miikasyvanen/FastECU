#include "flash_tcu_cvt_subaru_mitsu_mh8104_can.h"
#include "melco_cvt_kernel.h"
#include "serial_port_actions.h"

/*
 * Subaru Mitsubishi MH8104 CVT TCU on CAN (sub_tcu_cvt_mitsu_mh8104_can): Legacy / Outback 2010-2014 TR690, M32R, 512 kB.
 * The conversation with the TCU's on-board kernel is modules/tcu/melco_cvt_kernel.h, shared with the MH8111 (the two kernels are one program), written
 * from the TCUs' own code (FastECU-RE RE_FINDINGS_CAD9006000.md / RE_FINDINGS_B2B3E16000.md, 2026-12-04). The kernel serves 0x8000..0x7FFFF; the
 * boot block below is 0xFF in a read image and never written.
 */

FlashTcuCvtSubaruMitsuMH8104Can::FlashTcuCvtSubaruMitsuMH8104Can(SerialPortActions *serial, FileActions::EcuCalDefStructure *ecuCalDef, QString cmd_type, QWidget *parent)
    : QDialog(parent)
    , ecuCalDef(ecuCalDef)
    , cmd_type(cmd_type)
    , ui(new Ui::EcuOperationsWindow)
{
    ui->setupUi(this);

    if (cmd_type == "write")
        this->setWindowTitle("Write ROM " + ecuCalDef->FileName + " to TCU");
    else if (cmd_type == "read")
        this->setWindowTitle("Read ROM from TCU");

    this->serial = serial;
}

void FlashTcuCvtSubaruMitsuMH8104Can::run()
{
    this->show();

    if (cmd_type != "read" && cmd_type != "write")
    {
        emit LOG_E("Operation '" + cmd_type + "' is not supported with this flash method", true, true);
        QMessageBox::warning(this, tr("ECU Operation"), "Operation '" + cmd_type + "' is not supported with this flash method!");
        return;
    }

    int result = STATUS_ERROR;
    set_progressbar_value(0);

    flash_method = ecuCalDef->FlashMethod;
    emit external_logger("Starting");
    emit LOG_I((cmd_type == "read" ? "Read" : "Write") + QString(" memory with flashmethod '") + flash_method + "'", true, true);

    // Set serial port
    serial->set_is_iso14230_connection(false);
    serial->set_add_iso14230_header(false);
    serial->set_is_can_connection(false);
    serial->set_is_iso15765_connection(true);
    serial->set_is_29_bit_id(false);
    serial->set_can_speed("500000");
    serial->set_iso15765_source_address(0x7E1);
    serial->set_iso15765_destination_address(0x7E9);
    // Open serial port
    serial->open_serial_port();

    int ret = QMessageBox::warning(this, tr("Connecting to TCU"),
                                   tr("Turn ignition ON and press OK to start initializing connection to TCU"),
                                   QMessageBox::Ok | QMessageBox::Cancel,
                                   QMessageBox::Ok);

    switch (ret)
    {
        case QMessageBox::Ok:
        {
            MelcoCvtKernel::Hooks hooks;
            hooks.info = [this](const QString &line) { emit LOG_I(line, true, true); };
            hooks.warning = [this](const QString &line) { emit LOG_W(line, true, true); };
            hooks.error = [this](const QString &line) { emit LOG_E(line, true, true); };
            hooks.debug = [this](const QString &line) { emit LOG_D(line, true, true); };
            hooks.progress = [this](int value) { set_progressbar_value(value); };
            hooks.delay = [this](int ms) { delay(ms); };
            hooks.killed = [this]() { return kill_process; };
            MelcoCvtKernel tcu(serial, MelcoCvtKernel::mh8104(), hooks);

            emit LOG_I("Connecting to Subaru TCU Mitsubishi CAN bootloader, please wait...", true, true);
            result = tcu.connect();

            if (result == STATUS_SUCCESS)
            {
                if (cmd_type == "read")
                {
                    emit external_logger("Reading ROM, please wait...");
                    emit LOG_I("Reading ROM from TCU Subaru Mitsubishi MH8104 using CAN", true, true);
                    QByteArray rom;
                    result = tcu.read(&rom);
                    if (result == STATUS_SUCCESS)
                        ecuCalDef->FullRomData = rom;
                }
                else if (cmd_type == "write")
                {
                    emit external_logger("Writing ROM, please wait...");
                    emit LOG_I("Writing ROM to TCU Subaru Mitsubishi MH8104 using CAN", true, true);
                    result = tcu.write(ecuCalDef->FullRomData);
                }
            }
            emit external_logger("Finished");

            if (result == STATUS_SUCCESS)
            {
                QMessageBox::information(this, tr("TCU Operation"), "TCU operation was succesful, press OK to exit");
                this->close();
            }
            else
            {
                QMessageBox::warning(this, tr("TCU Operation"), "TCU operation failed, press OK to exit and try again");
            }
            break;
        }
        case QMessageBox::Cancel:
            emit LOG_D("Operation canceled", true, true);
            this->close();
            break;
        default:
            QMessageBox::warning(this, tr("Connecting to TCU"), "Unknown operation selected!");
            this->close();
            break;
    }
}

FlashTcuCvtSubaruMitsuMH8104Can::~FlashTcuCvtSubaruMitsuMH8104Can()
{
    delete ui;
}

void FlashTcuCvtSubaruMitsuMH8104Can::closeEvent(QCloseEvent *event)
{
    Q_UNUSED(event)
    kill_process = true;
}

void FlashTcuCvtSubaruMitsuMH8104Can::set_progressbar_value(int value)
{
    bool valueChanged = true;
    if (ui->progressbar)
    {
        valueChanged = ui->progressbar->value() != value;
        ui->progressbar->setValue(value);
    }
    if (valueChanged)
        emit external_logger(value);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
}

void FlashTcuCvtSubaruMitsuMH8104Can::delay(int timeout)
{
    QTime dieTime = QTime::currentTime().addMSecs(timeout);
    while (QTime::currentTime() < dieTime)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
}
