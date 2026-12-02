#include "flash_ecu_subaru_denso_sh72543_can_diesel.h"
#include "../read_page_check.h"
#include "../page_write_retry.h"
#include "serial_port_actions.h"

FlashEcuSubaruDensoSH72543CanDiesel::FlashEcuSubaruDensoSH72543CanDiesel(SerialPortActions *serial, FileActions::EcuCalDefStructure *ecuCalDef, QString cmd_type, QWidget *parent)
    : QDialog(parent)
    , ecuCalDef(ecuCalDef)
    , cmd_type(cmd_type)
    , ui(new Ui::EcuOperationsWindow)
{
    ui->setupUi(this);

    if (cmd_type == "write")
        this->setWindowTitle("Write ROM " + ecuCalDef->FileName + " to ECU");
    else if (cmd_type == "read")
        this->setWindowTitle("Read ROM from ECU");

    this->serial = serial;
}

FlashEcuSubaruDensoSH72543CanDiesel::~FlashEcuSubaruDensoSH72543CanDiesel()
{
    delete ui;
}

void FlashEcuSubaruDensoSH72543CanDiesel::run()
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

    mcu_type_string = ecuCalDef->McuType;
    mcu_type_index = 0;

    while (flashdevices[mcu_type_index].name != 0)
    {
        if (flashdevices[mcu_type_index].name == mcu_type_string)
            break;
        mcu_type_index++;
    }
    QString mcu_name = flashdevices[mcu_type_index].name;
    emit LOG_D("MCU type: " + mcu_name + " " + mcu_type_string + " and index: " + QString::number(mcu_type_index), true, true);

    kernel = ecuCalDef->Kernel;
    flash_method = ecuCalDef->FlashMethod;

    emit external_logger("Starting");

    if (cmd_type == "read")
    {
        emit LOG_I("Read memory with flashmethod '" + flash_method + "' and kernel '" + ecuCalDef->Kernel + "'", true, true);
    }
    else if (cmd_type == "write")
    {
        emit LOG_I("Write memory with flashmethod '" + flash_method + "' and kernel '" + ecuCalDef->Kernel + "'", true, true);
    }

    // Set serial port
    serial->set_is_iso14230_connection(false);
    serial->set_add_iso14230_header(false);
    serial->set_is_can_connection(false);
    serial->set_is_iso15765_connection(true);
    serial->set_is_29_bit_id(false);
    serial->set_can_speed("500000");
    serial->set_iso15765_source_address(0x7E0);
    serial->set_iso15765_destination_address(0x7E8);
    // Open serial port
    serial->open_serial_port();


    int ret = QMessageBox::warning(this, tr("Connecting to ECU"),
                                   tr("Turn ignition ON and press OK to start initializing connection to ECU"),
                                   QMessageBox::Ok | QMessageBox::Cancel,
                                   QMessageBox::Ok);

    switch (ret)
    {
    case QMessageBox::Ok:
        emit LOG_I("Connecting to ECU Denso SH72543 Diesel CAN bootloader, please wait...", true, true);
        result = connect_bootloader();

        if (result == STATUS_SUCCESS)
        {
            if (cmd_type == "read")
            {
                emit external_logger("Reading ROM, please wait...");
                emit LOG_I("Reading ROM from ECU, Denso SH72543 Diesel using CAN", true, true);
                result = read_memory(flashdevices[mcu_type_index].fblocks[0].start, flashdevices[mcu_type_index].fblocks[0].len);
            }
            else if (cmd_type == "write")
            {
                emit external_logger("Writing ROM, please wait...");
                emit LOG_I("Writing ROM to ECU, Denso SH72543 Diesel using CAN", true, true);
                result = write_memory();
            }
        }
        emit external_logger("Finished");

        if (result == STATUS_SUCCESS)
        {
            QMessageBox::information(this, tr("ECU Operation"), "ECU operation was succesful, press OK to exit");
            this->close();
        }
        else
        {
            QMessageBox::warning(this, tr("ECU Operation"), "ECU operation failed, press OK to exit and try again");
        }
        break;
    case QMessageBox::Cancel:
        emit LOG_D("Operation canceled", true, true);
        this->close();
        break;
    default:
        QMessageBox::warning(this, tr("Connecting to ECU"), "Unknown operation selected!");
        emit LOG_D("Unknown operation selected!", true, true);
        this->close();
        break;
    }
}

void FlashEcuSubaruDensoSH72543CanDiesel::closeEvent(QCloseEvent *event)
{
    Q_UNUSED(event)
    kill_process = true;
}

/*
 * Connect to Subaru TCU Denso CAN bootloader
 *
 * @return success
 */
int FlashEcuSubaruDensoSH72543CanDiesel::connect_bootloader()
{
    QByteArray output;
    QByteArray received;
    QByteArray seed;
    QByteArray seed_key;
    QByteArray response;

    if (!serial->is_serial_port_open())
    {
        emit LOG_I("ERROR: Serial port is not open.", true, true);
        return STATUS_ERROR;
    }

    int try_count = 0;

    emit LOG_I("Checking if OBK is active...", true, true);
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x10);
    output.append((uint8_t)0x5F);
    serial->write_serial_data_echo_check(output);
    delay(50);
    received = serial->read_serial_data(serial_read_short_timeout);

    if (received.length() > 5)
    {
        if ((uint8_t)received.at(4) == 0x50 && (uint8_t)received.at(5) == 0x5f)
        {
            emit LOG_I("OBK is active!", true, true);

            return STATUS_SUCCESS;
        }
    }
    emit LOG_I("OBK not active, initialising ECU...", true, true);

    emit LOG_I("Requesting ECU ID", true, true);
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x22);
    output.append((uint8_t)0xF1);
    output.append((uint8_t)0x82);
    serial->write_serial_data_echo_check(output);

    delay(50);
    received = serial->read_serial_data(serial_read_timeout);
    if (received.length() > 6)
    {
        if ((uint8_t)received.at(4) == 0x62 && (uint8_t)received.at(5) == 0xF1 && (uint8_t)received.at(6) == 0x82)
        {
            QByteArray response = received;
            response.remove(0, 7);
            //response.remove(5, response.length()-5);

            QString ecuid;
            for (int i = 0; i < 5; i++)
                ecuid.append(QString("%1").arg((uint8_t)response.at(i),2,16,QLatin1Char('0')).toUpper());
            emit LOG_I("ECU ID: " + ecuid, true, true);
            if (cmd_type == "read")
                ecuCalDef->RomId = ecuid + "_";
        }
        else
        {
            emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

        }
    }
    else
    {
        emit LOG_E("No valid response from ECU", true, true);

    }

    emit LOG_I("Requesting VIN", true, true);
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x09);
    output.append((uint8_t)0x02);
    serial->write_serial_data_echo_check(output);

    delay(50);
    received = serial->read_serial_data(serial_read_timeout);
    if (received.length() > 5)
    {
        if ((uint8_t)received.at(4) == 0x49 && (uint8_t)received.at(5) == 0x02)
        {
            QByteArray response = received;
            response.remove(0, 7);

            emit LOG_I("VIN: " + response, true, true);
        }
        else
        {
            emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

        }
    }
    else
    {
        emit LOG_E("No valid response from ECU", true, true);

    }

    emit LOG_I("Requesting CAL ID", true, true);
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x09);
    output.append((uint8_t)0x04);
    serial->write_serial_data_echo_check(output);

    delay(50);
    received = serial->read_serial_data(serial_read_timeout);
    if (received.length() > 5)
    {
        if ((uint8_t)received.at(4) == 0x49 && (uint8_t)received.at(5) == 0x04)
        {
            QByteArray response = received;
            response.remove(0, 7);

            emit LOG_I("CAL ID: " + response, true, true);
            if (cmd_type == "read")
                ecuCalDef->RomId.insert(0, QString(response) + "_");
        }
        else
        {
            emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

        }
    }
    else
    {
        emit LOG_E("No valid response from ECU", true, true);

    }

    emit LOG_I("Requesting CVN", true, true);
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x09);
    output.append((uint8_t)0x06);
    serial->write_serial_data_echo_check(output);

    delay(50);
    received = serial->read_serial_data(serial_read_timeout);
    if (received.length() > 5)
    {
        if ((uint8_t)received.at(4) == 0x49 && (uint8_t)received.at(5) == 0x06)
        {
            QByteArray response = received;
            response.remove(0, 7);
            QString msg;
            msg.clear();
            for (int i = 0; i < response.length(); i++)
                msg.append(QString("%1").arg((uint8_t)response.at(i),2,16,QLatin1Char('0')).toUpper());

            emit LOG_I("CVN: " + msg, true, true);
        }
        else
        {
            emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

        }
    }
    else
    {
        emit LOG_E("No valid response from ECU", true, true);

    }

    emit LOG_I("Checking access method", true, true);

    // Check if ECU is in car
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x10);
    output.append((uint8_t)0x5F);
    serial->write_serial_data_echo_check(output);

    delay(50);
    received = serial->read_serial_data(serial_read_timeout);
    if (received.length() > 5)
    {
        if ((uint8_t)received.at(4) != 0x50 || (uint8_t)received.at(5) != 0x01)
        {
            emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

        }
    }
    else
    {
        emit LOG_E("No valid response from ECU", true, true);

        return STATUS_ERROR;
    }


    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x22);
    output.append((uint8_t)0x10);
    output.append((uint8_t)0x1D);
    serial->write_serial_data_echo_check(output);
    delay(50);
    received = serial->read_serial_data(serial_read_timeout);
    if (received.length() > 7)
    {
        if ((uint8_t)received.at(4) != 0x62 || (uint8_t)received.at(5) != 0x10)
        {
            emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

        }
    }
    else
    {
        emit LOG_E("No valid response from ECU", true, true);

        return STATUS_ERROR;
    }


    //if ((uint8_t)received.at(7) != 0x00)
    if ((uint8_t)received.at(7) != 0xFF)
    {
        emit LOG_I("In car programming: accessing, please wait...", true, true);
        delay(500);

        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xE0);
        output.append((uint8_t)0x10);
        output.append((uint8_t)0x5F);
        serial->write_serial_data_echo_check(output);

        delay(50);
        received = serial->read_serial_data(serial_read_timeout);
        if (received.length() > 5)
        {
            if ((uint8_t)received.at(4) != 0x50 || (uint8_t)received.at(5) != 0x01)
            {
                emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

            }
        }
        else
        {
            emit LOG_E("No valid response from ECU", true, true);

            return STATUS_ERROR;
        }


        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xA2);
        output.append((uint8_t)0x10);
        output.append((uint8_t)0xC0);
        serial->write_serial_data_echo_check(output);
        delay(50);
        received = serial->read_serial_data(serial_read_short_timeout);


        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xE0);
        output.append((uint8_t)0x10);
        output.append((uint8_t)0x63);
        serial->write_serial_data_echo_check(output);
        delay(50);
        received = serial->read_serial_data(serial_read_timeout);


        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xDF);
        output.append((uint8_t)0x10);
        output.append((uint8_t)0x03);
        serial->write_serial_data_echo_check(output);
        delay(50);
        received = serial->read_serial_data(serial_read_short_timeout);


        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xE1);
        output.append((uint8_t)0x10);
        output.append((uint8_t)0x03);
        serial->write_serial_data_echo_check(output);
        delay(50);
        received = serial->read_serial_data(serial_read_short_timeout);


        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xB0);
        output.append((uint8_t)0x10);
        output.append((uint8_t)0x03);
        serial->write_serial_data_echo_check(output);
        delay(50);
        received = serial->read_serial_data(serial_read_short_timeout);


        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xB0);
        output.append((uint8_t)0x85);
        output.append((uint8_t)0x02);
        serial->write_serial_data_echo_check(output);
        delay(50);
        received = serial->read_serial_data(serial_read_short_timeout);


        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xDF);
        output.append((uint8_t)0x85);
        output.append((uint8_t)0x02);
        serial->write_serial_data_echo_check(output);
        delay(50);
        received = serial->read_serial_data(serial_read_short_timeout);


        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xB0);
        output.append((uint8_t)0x85);
        output.append((uint8_t)0x02);
        serial->write_serial_data_echo_check(output);
        delay(50);
        received = serial->read_serial_data(serial_read_short_timeout);


        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xDF);
        output.append((uint8_t)0x85);
        output.append((uint8_t)0x02);
        serial->write_serial_data_echo_check(output);
        delay(50);
        received = serial->read_serial_data(serial_read_short_timeout);


        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xDF);
        output.append((uint8_t)0x28);
        output.append((uint8_t)0x03);
        output.append((uint8_t)0x01);
        serial->write_serial_data_echo_check(output);
        delay(50);
        received = serial->read_serial_data(serial_read_short_timeout);

        emit LOG_I("Starting seed request", true, true);

        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xE0);
        output.append((uint8_t)0x27);
        output.append((uint8_t)0x61);
        serial->write_serial_data_echo_check(output);
        delay(50);
        received = serial->read_serial_data(serial_read_timeout);
        if (received.length() > 9)
        {
            if ((uint8_t)received.at(4) != 0x67 || (uint8_t)received.at(5) != 0x61)
            {
                emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

                return STATUS_ERROR;
            }
        }
        else
        {
            emit LOG_E("No valid response from ECU", true, true);

            return STATUS_ERROR;
        }


        emit LOG_I("Seed request ok", true, true);

        seed.append(received.at(6));
        seed.append(received.at(7));
        seed.append(received.at(8));
        seed.append(received.at(9));

        seed_key = generate_can_seed_key(seed);

        emit LOG_I("Sending seed key", true, true);

        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xE0);
        output.append((uint8_t)0x27);
        output.append((uint8_t)0x62);
        output.append(seed_key);
        serial->write_serial_data_echo_check(output);

        delay(50);
        received = serial->read_serial_data(serial_read_timeout);
        if (received.length() > 5)
        {
            if ((uint8_t)received.at(4) != 0x67 || (uint8_t)received.at(5) != 0x62)
            {
                emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

                return STATUS_ERROR;
            }
        }
        else
        {
            emit LOG_E("No valid response from ECU", true, true);

            return STATUS_ERROR;
        }


        emit LOG_I("Seed key ok", true, true);

        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xE0);
        output.append((uint8_t)0x10);
        output.append((uint8_t)0x5F);
        serial->write_serial_data_echo_check(output);

        delay(50);
        received = serial->read_serial_data(serial_read_timeout);
        if (received.length() > 5)
        {
            if ((uint8_t)received.at(4) != 0x50 || (uint8_t)received.at(5) != 0x63)
            {
                emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

                return STATUS_ERROR;
            }
        }
        else
        {
            emit LOG_E("No valid response from ECU", true, true);

            return STATUS_ERROR;
        }


        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xE0);
        output.append((uint8_t)0x22);
        output.append((uint8_t)0x10);
        output.append((uint8_t)0x1D);
        serial->write_serial_data_echo_check(output);

        delay(50);
        received = serial->read_serial_data(serial_read_timeout);
        if (received.length() > 5)
        {
            if ((uint8_t)received.at(4) != 0x62 || (uint8_t)received.at(5) != 0x10)
            {
                emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

                return STATUS_ERROR;
            }
        }
        else
        {
            emit LOG_E("No valid response from ECU", true, true);

            return STATUS_ERROR;
        }


        emit LOG_I("Jump to onboad kernel", true, true);

        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xE0);
        output.append((uint8_t)0x10);
        output.append((uint8_t)0x62);
        serial->write_serial_data_echo_check(output);

        delay(50);
        received = serial->read_serial_data(serial_read_timeout);
        bool init_ready = false;
        while (!init_ready && try_count < 10)
        {
            if (received.length() > 5)
            {
                if ((uint8_t)received.at(4) == 0x50 && (uint8_t)received.at(5) == 0x62)
                    init_ready = true;
            }
            if (!init_ready)
            {
                delay(100);
                received = serial->read_serial_data(serial_read_timeout);
            }

            try_count++;
        }
    }
    else
    {
        emit LOG_I("Bench programming: accessing, please wait...", true, true);

        delay(50);
        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xE0);
        output.append((uint8_t)0x10);
        output.append((uint8_t)0x43);
        //output.append((uint8_t)0x5f);
        serial->write_serial_data_echo_check(output);
        received = serial->read_serial_data(serial_read_timeout);
        if (received.length() > 5)
        {
            if ((uint8_t)received.at(4) != 0x50 || (uint8_t)received.at(5) != 0x43)
            {
                emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

                //return STATUS_ERROR;
            }
        }
        else
        {
            emit LOG_E("No valid response from ECU", true, true);

            return STATUS_ERROR;
        }

        emit LOG_I("Starting seed request", true, true);
        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xE0);
        output.append((uint8_t)0x27);
        output.append((uint8_t)0x61);
        serial->write_serial_data_echo_check(output);
        received = serial->read_serial_data(serial_read_timeout);
        if (received.length() > 9)
        {
            if ((uint8_t)received.at(4) != 0x67 || (uint8_t)received.at(5) != 0x61)
            {
                emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

                return STATUS_ERROR;
            }
        }
        else
        {
            emit LOG_E("No valid response from ECU", true, true);

            return STATUS_ERROR;
        }

        emit LOG_I("Seed request ok", true, true);
        seed.clear();
        seed.append(received.at(6));
        seed.append(received.at(7));
        seed.append(received.at(8));
        seed.append(received.at(9));

        seed_key = generate_can_seed_key(seed);

        emit LOG_I("Sending seed key", true, true);

        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xE0);
        output.append((uint8_t)0x27);
        output.append((uint8_t)0x62);
        output.append((uint8_t)seed_key.at(0));
        output.append((uint8_t)seed_key.at(1));
        output.append((uint8_t)seed_key.at(2));
        output.append((uint8_t)seed_key.at(3));
        serial->write_serial_data_echo_check(output);
        received = serial->read_serial_data(serial_read_timeout);

        if (received.length() > 5)
        {
            if ((uint8_t)received.at(4) != 0x67 || (uint8_t)received.at(5) != 0x62)
            {
                emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

                return STATUS_ERROR;
            }
        }
        else
        {
            emit LOG_E("No valid response from ECU", true, true);

            return STATUS_ERROR;
        }

        emit LOG_I("Seed key ok", true, true);

        emit LOG_I("Jump to onboad kernel", true, true);

        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xE0);
        output.append((uint8_t)0x10);
/*        if (req_10_03_connected)
            output.append((uint8_t)0x02);
        if (req_10_43_connected)
            output.append((uint8_t)0x42);*/
        output.append((uint8_t)0x42);

        serial->write_serial_data_echo_check(output);
        received = serial->read_serial_data(serial_read_timeout);

        bool init_ready = false;
        while (!init_ready && try_count < 50)
        {
            if (received.length() > 5)
            {
                if ((uint8_t)received.at(4) == 0x50 && (uint8_t)received.at(5) == 0x42)
                    init_ready = true;
            }
            if (!init_ready)
            {
                delay(100);
                received = serial->read_serial_data(serial_read_short_timeout);
            }

            try_count++;
        }
    }

    return STATUS_SUCCESS;
}

/*
 * Read memory from Subaru ECU Denso CAN bootloader
 *
 * @return success
 */
int FlashEcuSubaruDensoSH72543CanDiesel::read_memory(uint32_t start_addr, uint32_t length)
{
    QElapsedTimer timer;
    QByteArray output;
    QByteArray received;
    QByteArray msg;
    QByteArray pagedata;
    QByteArray mapdata;
    uint32_t cplen = 0;

    uint32_t pagesize = 0x100;

    //start_addr = 0x8000;
    //length = 0x001F7F00;    // hack for testing

    uint32_t skip_start = start_addr & (pagesize - 1); //if unaligned, we'll be receiving this many extra bytes
    uint32_t addr = start_addr - skip_start;
    uint32_t willget = (skip_start + length + pagesize - 1) & ~(pagesize - 1);
    uint32_t len_done = 0;  //total data written to file

    //emit LOG_I("Settting dump start & length", true, true);
    emit LOG_I("Setting flash start: 0x" + QString::number(start_addr, 16) + " and length: 0x" + QString::number(length, 16), true, true);

    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x34);
    output.append((uint8_t)0x04);
    output.append((uint8_t)0x44);
    output.append((uint8_t)0x00);
    output.append((uint8_t)((start_addr >> 16) & 0xff));
    output.append((uint8_t)((start_addr >> 8) & 0xff));
    output.append((uint8_t)(start_addr & 0xff));
    output.append((uint8_t)0x00);
    output.append((uint8_t)((length >> 16) & 0xff));
    output.append((uint8_t)((length >> 8) & 0xff));
    output.append((uint8_t)(length & 0xff));
    serial->write_serial_data_echo_check(output);

    delay(200);
    received = serial->read_serial_data(serial_read_short_timeout);
    if (received.length() > 7)
    {
        if ((uint8_t)received.at(4) != 0x74 || (uint8_t)received.at(5) != 0x20 || (uint8_t)received.at(6) != 0x01 || (uint8_t)received.at(7) != 0x05)
        {
            emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

            return STATUS_ERROR;
        }
    }
    else
    {
        emit LOG_E("No valid response from ECU", true, true);

        return STATUS_ERROR;
    }


    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x35);
    output.append((uint8_t)0x04);
    output.append((uint8_t)0x44);
    output.append((uint8_t)0x00);
    output.append((uint8_t)((start_addr >> 16) & 0xff));
    output.append((uint8_t)((start_addr >> 8) & 0xff));
    output.append((uint8_t)(start_addr & 0xff));
    output.append((uint8_t)0x00);
    output.append((uint8_t)((length >> 16) & 0xff));
    output.append((uint8_t)((length >> 8) & 0xff));
    output.append((uint8_t)(length & 0xff));
    serial->write_serial_data_echo_check(output);

    delay(200);
    received = serial->read_serial_data(serial_read_short_timeout);
    if (received.length() > 7)
    {
        if ((uint8_t)received.at(4) != 0x75 || (uint8_t)received.at(5) != 0x20 || (uint8_t)received.at(6) != 0x01 || (uint8_t)received.at(7) != 0x01)
        {
            emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

            return STATUS_ERROR;
        }
    }
    else
    {
        emit LOG_E("No valid response from ECU", true, true);

        return STATUS_ERROR;
    }


    emit LOG_I("Start reading ROM, please wait...", true, true);

    // send 0xB7 command to kernel to dump from ROM
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0xB7);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);

    set_progressbar_value(0);

    mapdata.clear();

    while (willget)
    {
        if (kill_process)
            return STATUS_ERROR;

        uint32_t numblocks = 1;
        unsigned curspeed = 0, tleft = 0;
        float pleft = 0;
        unsigned long chrono;

        //uint32_t curblock = (addr / pagesize);


        pleft = (float)(addr - start_addr) / (float)length * 100.0f;
        set_progressbar_value(pleft);

        //length = 256;

        output[6] = (uint8_t)((addr >> 16) & 0xFF);
        output[7] = (uint8_t)((addr >> 8) & 0xFF);
        output[8] = (uint8_t)(addr & 0xFF);

        serial->write_serial_data_echo_check(output);

        received = ReadPageCheck::past_pending([&](int ms) { return serial->read_serial_data(ms); }, serial->read_serial_data(2000), 2000);

        if (received.length() > 4)
        {
            if ((uint8_t)received.at(4) != 0xF7)
            {
                emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

                return STATUS_ERROR;
            }
        }
        else
        {
            emit LOG_E("No valid response from ECU", true, true);

            return STATUS_ERROR;
        }
        pagedata.clear();
        QString page_error = ReadPageCheck::page_length_error(received, (int)(5 + pagesize), addr);
        if (!page_error.isEmpty())
        {
            emit LOG_E(page_error, true, true);
            return STATUS_ERROR;
        }
        pagedata = received.remove(0, 5);

        //emit LOG_I("Received pagedata: " + parse_message_to_hex(pagedata), true, true);
        mapdata.append(pagedata);

        // don't count skipped first bytes //
        cplen = (numblocks * pagesize) - skip_start; //this is the actual # of valid bytes in buf[]
        skip_start = 0;

        chrono = timer.elapsed();
        timer.start();

        if (cplen > 0 && chrono > 0)
            curspeed = cplen * (1000.0f / chrono);

        if (!curspeed) {
            curspeed += 1;
        }

        tleft = (willget / curspeed) % 9999;
        tleft++;

        QString start_address = QString("%1").arg(addr,8,16,QLatin1Char('0')).toUpper();
        QString block_len = QString("%1").arg(pagesize,8,16,QLatin1Char('0')).toUpper();
        msg = QString("Kernel read addr: 0x%1 length: 0x%2, %3 B/s %4 s").arg(start_address).arg(block_len).arg(curspeed, 6, 10, QLatin1Char(' ')).arg(tleft, 6, 10, QLatin1Char(' ')).toUtf8();
        emit LOG_I(msg, true, true);
        delay(1);

        // and drop extra bytes at the end //
        uint32_t extrabytes = (cplen + len_done);   //hypothetical new length
        if (extrabytes > length) {
            cplen -= (extrabytes - length);
            //thus, (len_done + cplen) will not exceed len
        }

        // increment addr, len, etc //
        len_done += cplen;
        addr += (numblocks * pagesize);
        willget -= (numblocks * pagesize);
    }

    emit LOG_I("ROM read complete", true, true);

    emit LOG_I("Sending stop command", true, true);

    bool connected = false;
    int try_count = 0;
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x37);

    while (try_count < 6 && connected == false)
    {
        serial->write_serial_data_echo_check(output);

        delay(200);
        received = serial->read_serial_data(receive_timeout);
        if (received.length() > 4)
        {
            if ((uint8_t)received.at(4) == 0x77)
            {
                connected = true;
                emit LOG_I("Stop request response: " + parse_message_to_hex(received), true, true);
            }
        }
        try_count++;
    }

    mapdata = decrypt_payload(mapdata, mapdata.length());

    // need to pad out first 0x8000 bytes with 0xFF
    QByteArray padBytes;
    padBytes.fill((uint8_t)0xFF, 0x8000);
    mapdata = mapdata.insert(0, padBytes);

    QByteArray endBytes;
    endBytes.fill((uint8_t)0xFF, 0x100);
    mapdata = mapdata.append(endBytes);

    ecuCalDef->FullRomData = mapdata;
    set_progressbar_value(100);

    return STATUS_SUCCESS;
}

/*
 * Write memory to Subaru Denso CAN 32bit TCUs, on board kernel
 *
 * @return success
 */

int FlashEcuSubaruDensoSH72543CanDiesel::write_memory()
{
    QByteArray filedata;

    filedata = ecuCalDef->FullRomData;

    QScopedArrayPointer<uint8_t> data_array(new uint8_t[filedata.length()]);

    int block_modified[16] = {1};   // assume blocks after 0x8000 are modified

    unsigned bcnt;
    unsigned blockno;

    //encrypt the data
    filedata = encrypt_payload(filedata, filedata.length());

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
        emit LOG_I("--- Erasing ECU flash memory ---", true, true);
        if (erase_memory(&flashdevices[mcu_type_index], 0))
        {
            emit LOG_I("--- Erasing did not complete successfully ---", true, true);
            return STATUS_ERROR;
        }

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
        emit LOG_I("*** No blocks require flash! ***", true, true);
    }

    return STATUS_SUCCESS;
}

/*
 * Reflash ROM 32bit CAN (iso15765) ECUs
 *
 * @return success
 */
int FlashEcuSubaruDensoSH72543CanDiesel::reflash_block(const uint8_t *newdata, const struct flashdev_t *fdt, unsigned blockno)
{


    uint32_t start_addr;
    uint32_t length;
    uint16_t maxblocks;
    uint16_t blockctr;
    uint32_t blockaddr;

    QByteArray output;
    QByteArray received;
    QByteArray msg;
    uint32_t blocksize = 0x100;

    uint32_t byteindex = fdt->fblocks[blockno].start;
    unsigned long chrono;
    unsigned curspeed = 0, tleft = 0;
    QElapsedTimer timer;

    set_progressbar_value(0);

    if (blockno >= fdt->numblocks) {
        emit LOG_I("block " + QString::number(blockno) + " out of range !", true, true);
        return STATUS_ERROR;
    }

    start_addr = fdt->fblocks[blockno].start;
    length = fdt->fblocks[blockno].len;
    maxblocks = length / blocksize;
    emit LOG_I("Setting flash start: 0x" + QString::number(start_addr, 16) + " and length: 0x" + QString::number(length, 16), true, true);

    for (blockctr = 0; blockctr < maxblocks; blockctr++)
    {
        if (kill_process)
            return STATUS_ERROR;

        blockaddr = start_addr + blockctr * blocksize;
        output.clear();
        output.resize(blocksize+9); //256 (blocksize) + header 9 bytes
        output[0] = (uint8_t)0x00;
        output[1] = (uint8_t)0x00;
        output[2] = (uint8_t)0x07;
        output[3] = (uint8_t)0xE0;
        output[4] = (uint8_t)0xB6;
        output[5] = (uint8_t)0x00;
        output[6] = (uint8_t)(blockaddr >> 16) & 0xFF;
        output[7] = (uint8_t)(blockaddr >> 8) & 0xFF;
        output[8] = (uint8_t)blockaddr & 0xFF;


        for (uint32_t i = 0; i < blocksize; i++)
        {
            output[i + 9] = (uint8_t)(newdata[i + blockctr * blocksize] & 0xFF);
        }

        // Every page is acknowledged or sent again; three failed tries in a row stop the write (page_write_retry.h).
        {
            PageWriteRetry::Options o;
            o.sid = 0xB6;
            o.address = blockaddr;
            o.answer_ms = receive_timeout;
            o.unit = "ECU";
            o.ignore = [](const QByteArray &r) { return r.length() > 4 && (uint8_t)r.at(3) != 0xE8; };
            QString error = PageWriteRetry::write_page(
                [&]() { serial->write_serial_data_echo_check(output); },
                [&](int ms) { return serial->read_serial_data(ms); },
                o, [&](const QString &line) { emit LOG_W(line, true, true); });
            if (!error.isEmpty())
            {
                emit LOG_E(error, true, true);
                return STATUS_ERROR;
            }
        }

        //start_addr += blocksize;
        byteindex += blocksize;

        chrono = timer.elapsed();
        timer.start();

        if (!chrono) {
            chrono += 1;
        }
        curspeed = blocksize * (1000.0f / chrono);  //avg B/s
        if (!curspeed) {
            curspeed += 1;
        }

        tleft = ((float)flashbytescount - byteindex) / curspeed;  //s
        if (tleft > 9999) {
            tleft = 9999;
        }
        tleft++;

        QString start_address = QString("%1").arg(blockaddr,8,16,QLatin1Char('0'));
        QString block_len = QString("%1").arg(blocksize,8,16,QLatin1Char('0')).toUpper();
        msg = QString("Kernel write addr: 0x%1 length: 0x%2, %3 B/s %4 s").arg(start_address).arg(block_len).arg(curspeed, 6, 10, QLatin1Char(' ')).arg(tleft, 6, 10, QLatin1Char(' ')).toUtf8();
        emit LOG_I(msg, true, true);

        float pleft = (float)blockctr / (float)maxblocks * 100;
        set_progressbar_value(pleft);
    }

    set_progressbar_value(100);

    emit LOG_I("Closing out Flashing of this block", true, true);

    bool connected = false;
    int try_count = 0;

    connected = false;
    try_count = 0;
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x37);

    while (try_count < 6 && connected == false)
    {
        serial->write_serial_data_echo_check(output);

        delay(200);
        received = serial->read_serial_data(serial_read_short_timeout);
        if (received.length() > 4)
        {
            if ((uint8_t)received.at(4) == 0x77)
            {
                connected = true;
                emit LOG_I("Closed succesfully: " + parse_message_to_hex(received), true, true);
            }
        }
        try_count++;
    }
    if (!connected)
    {
        emit LOG_E("No valid response to request transfer exit (0x37)", true, true);
        return STATUS_ERROR;
    }

    delay(100);

    emit LOG_I("Verifying checksum", true, true);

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
    serial->write_serial_data_echo_check(output);
    received = serial->read_serial_data(serial_read_timeout);
    // The positive response can also come at once, without "response pending" (7F 31 78) first
    if (received.length() > 6 && (uint8_t)received.at(4) == 0x71 && (uint8_t)received.at(5) == 0x01 && (uint8_t)received.at(6) == 0x02)
    {
        emit LOG_I("Checksum verified", true, true);
    }
    else if (received.length() != 7)
    {
        emit LOG_I("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);
        emit LOG_I("Checksum not verified", true, true);
        return STATUS_ERROR;
    }
    else
    {
        if ((uint8_t)received.at(4) != 0x7F || (uint8_t)received.at(5) != 0x31 || (uint8_t)received.at(6) != 0x78)
        {
            emit LOG_I("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);
            emit LOG_I("Checksum not verified", true, true);
            return STATUS_ERROR;
        }
        else
        {
            received = serial->read_serial_data(serial_read_timeout);
            if (received.length() > 6)
            {
                if ((uint8_t)received.at(4) != 0x71 || (uint8_t)received.at(5) != 0x01 || (uint8_t)received.at(6) != 0x02)
                {
                    emit LOG_I("ROM checksum error", true, true);
                    return STATUS_ERROR;
                }
            }
            else
            {
                emit LOG_E("No valid response from ECU", true, true);
                return STATUS_ERROR;
            }
        }
        emit LOG_I("Checksum verified", true, true);
    }

    return STATUS_SUCCESS;
}

/*
 * Erase Subaru Denso ECU CAN (iso15765)
 *
 * @return success
 */
int FlashEcuSubaruDensoSH72543CanDiesel::erase_memory(const struct flashdev_t *fdt, unsigned blockno)
{
    QByteArray output;
    QByteArray received;

    bool connected = false;
    int try_count = 0;

    if (!serial->is_serial_port_open())
    {
        emit LOG_I("ERROR: Serial port is not open.", true, true);
        return STATUS_ERROR;
    }

    uint32_t start_addr = fdt->fblocks[blockno].start;
    uint32_t length = fdt->fblocks[blockno].len;

    emit LOG_I("Setting flash start: 0x" + QString::number(start_addr, 16) + " and length: 0x" + QString::number(length, 16), true, true);

    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x34);
    output.append((uint8_t)0x04);
    output.append((uint8_t)0x44);
    output.append((uint8_t)0x00);
    output.append((uint8_t)((start_addr >> 16) & 0xff));
    output.append((uint8_t)((start_addr >> 8) & 0xff));
    output.append((uint8_t)(start_addr & 0xff));
    output.append((uint8_t)0x00);
    output.append((uint8_t)((length >> 16) & 0xff));
    output.append((uint8_t)((length >> 8) & 0xff));
    output.append((uint8_t)(length & 0xff));
    serial->write_serial_data_echo_check(output);

    delay(200);
    received = serial->read_serial_data(receive_timeout);
    if (received.length() > 7)
    {
        if ((uint8_t)received.at(4) != 0x74 || (uint8_t)received.at(5) != 0x20 || (uint8_t)received.at(6) != 0x01 || (uint8_t)received.at(7) != 0x05)
        {
            emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);

            return STATUS_ERROR;
        }
    }
    else
    {
        emit LOG_E("No valid response from ECU", true, true);

        return STATUS_ERROR;
    }

    emit LOG_I("Erasing ECU ROM", true, true);

    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x31);
    output.append((uint8_t)0x01);
    output.append((uint8_t)0x02);
    output.append((uint8_t)0x01);
    output.append((uint8_t)0xff);
    output.append((uint8_t)0xff);
    output.append((uint8_t)0xff);
    output.append((uint8_t)0xff);
    serial->write_serial_data_echo_check(output);

    delay(500);

    connected = false;
    try_count = 0;
    while (try_count < 20 && connected == false)
    {
        received = serial->read_serial_data(receive_timeout);
        if (received.length() > 6)
        {
            if ((uint8_t)received.at(4) != 0x71 || (uint8_t)received.at(5) != 0x01 || (uint8_t)received.at(6) != 0x02)
            {
                emit LOG_I(".", false, false);
            }
            else if ((uint8_t)received.at(4) == 0x71 && (uint8_t)received.at(5) == 0x01 && (uint8_t)received.at(6) == 0x02)
            {
                connected = true;
                emit LOG_I("", false, true);
            }
        }
        else
        {
            emit LOG_I(".", false, false);
        }
        delay(500);
        try_count++;
    }
    if (!connected)
    {
        emit LOG_I("Flash area erase failed: " + parse_message_to_hex(received), true, true);
        return STATUS_ERROR;
    }

    emit LOG_I("Flash erased! Starting flash write, do not power off!", true, true);

    return STATUS_SUCCESS;
}

/*
 * Generate seed key from received seed bytes
 *
 * @return seed key (4 bytes)
 */
QByteArray FlashEcuSubaruDensoSH72543CanDiesel::generate_can_seed_key(QByteArray requested_seed)
{
    QByteArray key;

    const uint16_t keytogenerateindex[]={
        0x78B1, 0x4625, 0x201C, 0x9EA5,
        0xAD6B, 0x35F4, 0xFD21, 0x5E71,
        0xB046, 0x7F4A, 0x4B75, 0x93F9,
        0x1895, 0x8961, 0x3ECC, 0x862B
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
 * Calculate seed key from received seed bytes
 *
 * @return seed key (4 bytes)
 */
QByteArray FlashEcuSubaruDensoSH72543CanDiesel::calculate_seed_key(QByteArray requested_seed, const uint16_t *keytogenerateindex, const uint8_t *indextransformation)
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

QByteArray FlashEcuSubaruDensoSH72543CanDiesel::encrypt_payload(QByteArray buf, uint32_t len)
{
    QByteArray encrypted;

    const uint16_t keytogenerateindex[]={
        0xC85B, 0x32C0, 0xE282, 0x92A0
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

QByteArray FlashEcuSubaruDensoSH72543CanDiesel::decrypt_payload(QByteArray buf, uint32_t len)
{
    QByteArray decrypt;

    const uint16_t keytogenerateindex[]={
        0x92A0, 0xE282, 0x32C0, 0xC85B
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

QByteArray FlashEcuSubaruDensoSH72543CanDiesel::calculate_payload(QByteArray buf, uint32_t len, const uint16_t *keytogenerateindex, const uint8_t *indextransformation)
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
QString FlashEcuSubaruDensoSH72543CanDiesel::parse_message_to_hex(QByteArray received)
{
    QString msg;

    for (int i = 0; i < received.length(); i++)
    {
        msg.append(QString("%1 ").arg((uint8_t)received.at(i),2,16,QLatin1Char('0')).toUtf8());
    }

    return msg;
}

void FlashEcuSubaruDensoSH72543CanDiesel::set_progressbar_value(int value)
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

void FlashEcuSubaruDensoSH72543CanDiesel::delay(int timeout)
{
    QTime dieTime = QTime::currentTime().addMSecs(timeout);
    while (QTime::currentTime() < dieTime)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
}

