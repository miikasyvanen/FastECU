#include "eeprom_ecu_subaru_denso_sh705x_can.h"
#include "serial_port_actions.h"

EepromEcuSubaruDensoSH705xCan::EepromEcuSubaruDensoSH705xCan(SerialPortActions *serial, FileActions::EcuCalDefStructure *ecuCalDef, QString cmd_type, QWidget *parent)
    : QDialog(parent)
    , ecuCalDef(ecuCalDef)
    , cmd_type(cmd_type)
    , ui(new Ui::EcuOperationsWindow)
{
    ui->setupUi(this);

    if (cmd_type == "test_write")
        this->setWindowTitle("Test write ROM " + ecuCalDef->FileName + " to ECU");
    else if (cmd_type == "write")
        this->setWindowTitle("Write ROM " + ecuCalDef->FileName + " to ECU");
    else if (cmd_type == "read")
        this->setWindowTitle("Read ROM from ECU");

    this->serial = serial;
}

void EepromEcuSubaruDensoSH705xCan::run()
{
    this->show();

    int result = STATUS_ERROR;
    set_progressbar_value(0);

    //result = init_flash_denso_subarucan(ecuCalDef, cmd_type);

    EEPROM_MODE = 2;

    bool ok = false;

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
    else if (cmd_type == "test_write")
    {
        test_write = true;
        emit LOG_I("Test write memory with flashmethod '" + flash_method + "' and kernel '" + ecuCalDef->Kernel + "'", true, true);
    }
    else if (cmd_type == "write")
    {
        test_write = false;
        emit LOG_I("Write memory with flashmethod '" + flash_method + "' and kernel '" + ecuCalDef->Kernel + "'", true, true);
    }

    // Set serial port
    serial->set_is_iso14230_connection(false);
    serial->set_is_can_connection(false);
    serial->set_is_iso15765_connection(true);
    serial->set_is_29_bit_id(false);
    serial->set_can_speed("500000");
    serial->set_can_source_address(0x7e0);
    serial->set_can_destination_address(0x7e8);
    serial->set_iso15765_source_address(0x7e0);
    serial->set_iso15765_destination_address(0x7e8);
    // Open serial port
    serial->open_serial_port();

    int ret = QMessageBox::information(this, tr("Connecting to ECU"),
                                       tr("Downloading EEPROM content. The kernel finds which wiring the EEPROM is on and "
                                          "how big it is, and the whole chip is read in one go (with an older kernel the "
                                          "3 wirings are tried in turn, with the ignition turned off and on between them).\n\n"
                                          "Turn ignition ON and press OK to start initializing connection to ECU"),
                                       QMessageBox::Ok | QMessageBox::Cancel,
                                       QMessageBox::Ok);

    bool legacy_wiring_loop = false;    // the kernel has no probe: modes 2, 3 and 4 in turn, as before
    switch (ret)
    {
    case QMessageBox::Ok:
        for (int i = 2; i < 5; i++)
        {
            bool save_and_exit = false;

            emit external_logger("Preparing, please wait...");
            emit LOG_I("Connecting to Subaru 07+ 32-bit CAN bootloader, please wait...", true, true);
            result = connect_bootloader();

            if (result == STATUS_SUCCESS && !kernel_alive)
            {
                emit LOG_I("Initializing Subaru 07+ 32-bit CAN kernel upload, please wait...", true, true);
                result = upload_kernel(kernel, ecuCalDef->KernelStartAddr.toUInt(&ok, 16));
            }
            if (result == STATUS_SUCCESS)
            {
                if (cmd_type == "read")
                {
                    emit external_logger("Reading EEPROM, please wait...");
                    emit LOG_I("Reading EEPROM from Subaru 07+ 32-bit using CAN", true, true);
                    uint32_t eeprom_size = 0;
                    if (!legacy_wiring_loop)
                    {
                        int probe = probe_eeprom(&eeprom_size);
                        if (probe == EEPROM_PROBE_FOUND)
                            EEPROM_MODE = 0;            // the wiring the probe found
                        else if (probe == EEPROM_PROBE_UNSUPPORTED)
                            legacy_wiring_loop = true;
                        else
                            result = STATUS_ERROR;
                    }
                    if (result == STATUS_SUCCESS)
                    {
                        if (legacy_wiring_loop)
                            result = read_mem(flashdevices[mcu_type_index].eblocks[0].start, flashdevices[mcu_type_index].eblocks[0].len);
                        else
                            result = read_mem(0, eeprom_size);
                    }
                }
                else if (cmd_type == "test_write" || cmd_type == "write")
                {
                    emit external_logger("Writing EEPROM, please wait...");
                    emit LOG_I("Writing ROM to Subaru 07+ 32-bit using CAN", true, true);
                    //result = write_mem(ecuCalDef, test_write);
                }
            }
            emit external_logger("Finished");
            if (result != STATUS_SUCCESS && !legacy_wiring_loop)
                break;                          // the probe answered for every wiring: nothing to retry
            if (result == STATUS_SUCCESS)
            {
                int ret = QMessageBox::information(this, tr("Downloaded EEPROM content"),
                                                   tr("If downloaded content looks ok, click 'Save' to save content and exit, otherwise click 'discard' and continue with next method."),
                                                   QMessageBox::Save | QMessageBox::Ignore,
                                                   QMessageBox::Save);

                switch (ret)
                {
                case QMessageBox::Save:
                    save_and_exit = true;
                    break;
                case QMessageBox::Ignore: {
                    result = STATUS_ERROR;
                    ecuCalDef->FullRomData.clear();
                    if (!legacy_wiring_loop)
                    {
                        save_and_exit = true;           // the probe chose the wiring: there is no other one to try
                        break;
                    }
                    EEPROM_MODE++;
                    int ret = QMessageBox::warning(this, tr("Connecting to ECU"),
                                                   tr("Turn ignition OFF and back ON and press OK to start initializing connection to ECU"),
                                                   QMessageBox::Ok | QMessageBox::Cancel,
                                                   QMessageBox::Ok);

                    switch (ret)
                    {
                    case QMessageBox::Ok:

                        break;
                    case QMessageBox::Cancel:
                        save_and_exit = true;
                        break;
                    default:
                        // should never be reached
                        break;
                    }
                    break;
                }
                default:
                    // should never be reached
                    break;
                }
            }
            if (save_and_exit)
                break;
        }
        this->close();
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
    if (result != STATUS_SUCCESS)
    {
        QMessageBox::warning(this, tr("ECU Operation"), "ECU operation failed, press OK to exit and try again");
    }
}

EepromEcuSubaruDensoSH705xCan::~EepromEcuSubaruDensoSH705xCan()
{
    delete ui;
}

void EepromEcuSubaruDensoSH705xCan::closeEvent(QCloseEvent *event)
{
    Q_UNUSED(event)
    kill_process = true;
}

/*
 * Connect to Subaru Denso CAN (iso15765) bootloader 32bit ECUs
 *
 * @return success
 */
int EepromEcuSubaruDensoSH705xCan::connect_bootloader()
{
    QByteArray output;
    QByteArray received;
    QByteArray seed;
    QByteArray seed_key;
    QString msg;

    uint32_t ram_value = 0;

    if (!serial->is_serial_port_open())
    {
        emit LOG_E("ERROR: Serial port is not open.", true, true);
        return STATUS_ERROR;
    }

    emit LOG_I("Checking if kernel is already running...", true, true);

    emit LOG_I("Requesting kernel ID", true, true);

    received.clear();
    received = request_kernel_id();
    if (received.length() > 8)
    {
        if ((uint8_t)received.at(4) != ((SUB_KERNEL_START_COMM >> 8) & 0xFF) || (uint8_t)received.at(5) != (SUB_KERNEL_START_COMM & 0xFF) || (uint8_t)received.at(8) != (SUB_KERNEL_ID | 0x40))
        {
            emit LOG_E("Wrong response from ECU: " + FileActions::parse_kernel_reply(received, 4), true, true);
            
        }
        else
        {
            received.remove(0, 9);
            emit LOG_I("Kernel ID: " + received, true, true);
            kernel_alive = true;
            return STATUS_SUCCESS;
        }
    }
    else
    {
        emit LOG_E("No valid response from ECU", true, true);
        
    }

    emit LOG_I("No response from kernel, initialising ECU...", true, true);

    if (flash_method.endsWith("_ecutek_racerom_alt"))
    {
        serial->reset_connection();
        serial->set_is_iso14230_connection(false);
        serial->set_is_can_connection(false);
        serial->set_is_iso15765_connection(false);
        serial->set_is_29_bit_id(false);
        serial->set_serial_port_baudrate("4800");
        serial->set_can_speed("500000");
        serial->set_can_source_address(0x7E0);
        serial->set_can_destination_address(0x7E8);
        serial->set_iso15765_source_address(0x7E0);
        serial->set_iso15765_destination_address(0x7E8);
        // Open serial port
        serial->open_serial_port();

        // AE5Z500V
        ram_value = read_ram_location(0xffff1ed8);
        emit LOG_D("Value at RAM loc 0xffff1ed8: 0x" + QString::number(ram_value, 16), true, true);
        seed_alter = ram_value;
        ram_value = read_ram_location(0xffff1e80);
        emit LOG_D("Value at RAM loc 0xffff1e80: 0x" + QString::number(ram_value, 16), true, true);
        xor_byte_1 = ((ram_value >> 8) & 0xff);
        xor_byte_2 = (ram_value & 0xff);
        /*
        // AE5I910V
        ram_value = read_ram_location(0xffffbba8);
        emit LOG_D("Value at RAM loc 0xffffbba8: 0x" + QString::number(ram_value, 16), true, true);
        seed_alter = ram_value;
        ram_value = read_ram_location(0xffffbbf0);
        emit LOG_D("Value at RAM loc 0xffffbbf0: 0x" + QString::number(ram_value, 16), true, true);
        xor_byte_1 = ((ram_value >> 8) & 0xff);
        xor_byte_2 = (ram_value & 0xff);
*/
        emit LOG_I("Seed alter is: 0x" + QString::number(seed_alter, 16), true, true);
        emit LOG_I("XOR values are: 0x" + QString::number(xor_byte_1, 16) + " and 0x" + QString::number(xor_byte_2, 16), true, true);
        serial->reset_connection();
        serial->set_is_iso15765_connection(true);
        serial->open_serial_port();
    }

    emit LOG_I("Initializing connection...", true, true);

    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x01);
    output.append((uint8_t)0x00);

    serial->write_serial_data_echo_check(output);
    
    delay(50);
    received = serial->read_serial_data(serial_read_timeout);
    if (received.length() > 5)
    {
        if ((uint8_t)received.at(4) == 0x41 && (uint8_t)received.at(5) == 0x00)
        {
            QByteArray response = received;
            response.remove(0, 6);
            QString msg;
            msg.clear();
            for (int i = 0; i < response.length(); i++)
                msg.append(QString("%1").arg((uint8_t)response.at(i),2,16,QLatin1Char('0')).toUpper());
            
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

    emit LOG_I("Requesting ECU ID", true, true);
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0xAA);

    serial->write_serial_data_echo_check(output);
    
    delay(50);
    received = serial->read_serial_data(serial_read_timeout);
    if (received.length() > 5)
    {
        if ((uint8_t)received.at(4) == 0xEA)
        {
            QByteArray response = received;
            response.remove(0, 8);
            response.remove(5, response.length()-5);
            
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

    bool req_10_03_connected = false;
    bool req_10_43_connected = false;

    emit LOG_I("Requesting session mode", true, true);
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x10);
    output.append((uint8_t)0x03);
    serial->write_serial_data_echo_check(output);
    
    delay(50);
    received = serial->read_serial_data(serial_read_timeout);
    if (received.length() > 5)
    {
        if ((uint8_t)received.at(4) == 0x50 && (uint8_t)received.at(5) == 0x03)
        {
            req_10_03_connected = true;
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

    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x10);
    output.append((uint8_t)0x43);
    serial->write_serial_data_echo_check(output);
    
    delay(50);
    received = serial->read_serial_data(serial_read_timeout);
    if (received.length() > 5)
    {
        if ((uint8_t)received.at(4) == 0x50 && (uint8_t)received.at(5) == 0x43)
        {
            req_10_43_connected = true;
            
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

    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x27);
    output.append((uint8_t)0x01);

    serial->write_serial_data_echo_check(output);
    
    delay(50);
    received = serial->read_serial_data(serial_read_timeout);
    if (received.length() > 9)
    {
        if ((uint8_t)received.at(4) == 0x67 && (uint8_t)received.at(5) == 0x01)
        {
            QByteArray response = received;
            response.remove(0, 6);
            QString msg;
            msg.clear();
            for (int i = 0; i < response.length(); i++)
                msg.append(QString("%1").arg((uint8_t)response.at(i),2,16,QLatin1Char('0')).toUpper());
            
        }
        else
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

    if (flash_method.endsWith("_ecutek_racerom_alt"))
        seed_key = generate_ecutek_seed_key(seed);
    else if (flash_method.endsWith("_ecutek_racerom"))
        seed_key = generate_ecutek_racerom_can_seed_key(seed);
    else if (flash_method.endsWith("_ecutek"))
        seed_key = generate_ecutek_seed_key(seed);
    else if (flash_method.endsWith("_cobb"))
        seed_key = generate_cobb_seed_key(seed);
    else
        seed_key = generate_seed_key(seed);

    emit LOG_I("Sending seed key", true, true);
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x27);
    output.append((uint8_t)0x02);
    output.append(seed_key);

    serial->write_serial_data_echo_check(output);
    
    delay(50);
    received = serial->read_serial_data(serial_read_timeout);
    if (received.length() > 5)
    {
        if ((uint8_t)received.at(4) == 0x67 && (uint8_t)received.at(5) == 0x02)
        {
            QByteArray response = received;
            response.remove(0, 6);
            QString msg;
            msg.clear();
            for (int i = 0; i < response.length(); i++)
                msg.append(QString("%1").arg((uint8_t)response.at(i),2,16,QLatin1Char('0')).toUpper());
            
        }
        else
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

    emit LOG_I("Set session mode", true, true);
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x10);
    if (req_10_03_connected)
        output.append((uint8_t)0x02);
    if (req_10_43_connected)
        output.append((uint8_t)0x42);

    serial->write_serial_data_echo_check(output);
    
    delay(50);
    received = serial->read_serial_data(serial_read_timeout);
    if (received.length() > 5)
    {
        if ((uint8_t)received.at(4) == 0x50 && ((uint8_t)received.at(5) == 0x02 || (uint8_t)received.at(5) == 0x42))
        {
            QByteArray response = received;
            response.remove(0, 6);
            QString msg;
            msg.clear();
            for (int i = 0; i < response.length(); i++)
                msg.append(QString("%1").arg((uint8_t)response.at(i),2,16,QLatin1Char('0')).toUpper());
            
        }
        else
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
    emit LOG_I("Succesfully set to programming session", true, true);

    return STATUS_SUCCESS;
}

uint32_t EepromEcuSubaruDensoSH705xCan::read_ram_location(uint32_t loc)
{
    QByteArray output;
    QByteArray received;
    QByteArray response;

    emit LOG_D("Reading RAM value at location: 0x" + QString::number(loc, 16), true, true);

    output.clear();
    if (serial->get_is_iso15765_connection())
    {
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xE0);
    }

    output.append((uint8_t)0xA8);
    output.append((uint8_t)0x00);
    for (int i = 0; i < 4; i++)
    {
        output.append((uint8_t)((loc >> 16) & 0xff));
        output.append((uint8_t)((loc >> 8) & 0xff));
        output.append((uint8_t)(loc & 0xff));
        loc++;
    }
    if (!serial->get_is_iso15765_connection())
        output = add_ssm_header(output, tester_id, target_id, false);

    serial->write_serial_data_echo_check(output);
    
    received = serial->read_serial_data(serial_read_timeout);
    if (received.length() > 8)
    {
        if ((uint8_t)received.at(4) != 0xe8)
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

    uint32_t result = 0;
    result = (response.at(5) << 24) & 0xFF000000;
    result += (response.at(6) << 16) & 0x00FF0000;
    result += (response.at(7) << 8) & 0x0000FF00;
    result += response.at(8) & 0x000000FF;

    return result;
}

/*
 * Upload kernel to Subaru Denso CAN (iso15765) 32bit ECUs
 *
 * @return success
 */
int EepromEcuSubaruDensoSH705xCan::upload_kernel(QString kernel, uint32_t kernel_start_addr)
{
    QFile file(kernel);

    QByteArray output;
    QByteArray received;
    QByteArray pl_encr;
    uint32_t file_len = 0;
    uint32_t pl_len = 0;
    uint32_t start_address = 0;
    uint32_t end_addr = 0;
    uint32_t chk_sum = 0;
    uint32_t blockaddr = 0;
    uint16_t blockno = 0;
    uint16_t maxblocks = 0;

    start_address = kernel_start_addr;//flashdevices[mcu_type_index].kblocks->start;
    emit LOG_D("Start address to upload kernel: 0x" + QString::number(start_address, 16), true, true);

    if (!serial->is_serial_port_open())
    {
        emit LOG_E("ERROR: Serial port is not open.", true, true);
        return STATUS_ERROR;
    }

    serial->set_add_iso14230_header(false);

    // Check kernel file
    if (!file.open(QIODevice::ReadOnly))
    {
        emit LOG_E("Unable to open kernel file for reading", true, true);
        return STATUS_ERROR;
    }
    file_len = file.size();
    pl_len = (file_len + 3) & ~3;
    pl_encr = file.readAll();
    maxblocks = pl_len / 128;
    if((pl_len % 128) != 0)
        maxblocks++;
    end_addr = (start_address + (maxblocks * 128)) & 0xFFFFFFFF;
    uint32_t data_len = end_addr - start_address;
    while ((uint32_t)pl_encr.length() < data_len)
        pl_encr.append((uint8_t)0x00);
    pl_encr.remove(pl_encr.length() - 4, 4);
    chk_sum = 0;
    for (int i = 0; i < pl_encr.length(); i+=4)
        chk_sum += ((pl_encr.at(i) << 24) & 0xFF000000) | ((pl_encr.at(i + 1) << 16) & 0xFF0000) | ((pl_encr.at(i + 2) << 8) & 0xFF00) | ((pl_encr.at(i + 3)) & 0xFF);
    chk_sum = 0x5aa5a55a - chk_sum;

    pl_encr.append((uint8_t)((chk_sum >> 24) & 0xFF));
    pl_encr.append((uint8_t)((chk_sum >> 16) & 0xFF));
    pl_encr.append((uint8_t)((chk_sum >> 8) & 0xFF));
    pl_encr.append((uint8_t)(chk_sum & 0xFF));
    pl_encr = encrypt_payload(pl_encr, pl_encr.length());
    //pl_encr = decrypt_payload(pl_encr, pl_encr.length());

    set_progressbar_value(0);

    emit LOG_I("Initialize kernel upload", true, true);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x34);
    output.append((uint8_t)0x04);
    output.append((uint8_t)0x33);
    output.append((uint8_t)((start_address >> 16) & 0xFF));
    output.append((uint8_t)((start_address >> 8) & 0xFF));
    output.append((uint8_t)(start_address & 0xFF));
    output.append((uint8_t)((data_len >> 16) & 0xFF));
    output.append((uint8_t)((data_len >> 8) & 0xFF));
    output.append((uint8_t)(data_len & 0xFF));

    serial->write_serial_data_echo_check(output);
    
    delay(50);
    received = serial->read_serial_data(10);
    if (received.length() > 5)
    {
        if ((uint8_t)received.at(4) == 0x74 && (uint8_t)received.at(5) == 0x20)
        {
            
        }
        else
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

    emit LOG_I("Uploading kernel, please wait...", true, true);
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0xB6);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append(128, (uint8_t)0x00);

    int data_bytes_sent = 0;
    for (blockno = 0; blockno <= maxblocks; blockno++)
    {
        if (kill_process)
            return STATUS_ERROR;

        blockaddr = start_address + blockno * 128;
        output.clear();
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x00);
        output.append((uint8_t)0x07);
        output.append((uint8_t)0xE0);
        output.append((uint8_t)0xB6);
        output.append((uint8_t)(blockaddr >> 16) & 0xFF);
        output.append((uint8_t)(blockaddr >> 8) & 0xFF);
        output.append((uint8_t)blockaddr & 0xFF);

        if (blockno == maxblocks)
        {
            for (uint32_t i = 0; i < data_len; i++)
            {
                output.append(pl_encr.at(i + blockno * 128));
                data_bytes_sent++;
            }
        }
        else
        {
            for (int i = 0; i < 128; i++)
            {
                output.append(pl_encr.at(i + blockno * 128));
                data_bytes_sent++;
            }
            data_len -= 128;
        }

        serial->write_serial_data_echo_check(output);
        received = serial->read_serial_data(receive_timeout);

        float pleft = (float)blockno / (float)maxblocks * 100;
        set_progressbar_value(pleft);
    }
    emit LOG_D("Data bytes sent: 0x" + QString::number(data_bytes_sent), true, true);

    emit LOG_I("Kernel uploaded, starting...", true, true);

    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x37);

    serial->write_serial_data_echo_check(output);
    
    delay(50);
    received = serial->read_serial_data(10);
    if (received.length() > 4)
    {
        if ((uint8_t)received.at(4) == 0x77)
        {
            
        }
        else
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

    delay(100);

    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x31);
    output.append((uint8_t)0x01);
    output.append((uint8_t)0x02);
    output.append((uint8_t)0x02);
    output.append((uint8_t)0x02);

    serial->write_serial_data_echo_check(output);
    
    delay(50);
    received = serial->read_serial_data(10);
    if (received.length() > 4)
    {
        if ((uint8_t)received.at(4) == 0x71)
        {
            
        }
        else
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

    emit LOG_I("Kernel requesting kernel ID...", true, true);

    received.clear();
    received = request_kernel_id();
    if (received.length() > 8)
    {
        if ((uint8_t)received.at(4) != ((SUB_KERNEL_START_COMM >> 8) & 0xFF) || (uint8_t)received.at(5) != (SUB_KERNEL_START_COMM & 0xFF) || (uint8_t)received.at(8) != (SUB_KERNEL_ID | 0x40))
        {
            emit LOG_E("Wrong response from ECU: " + FileActions::parse_kernel_reply(received, 4), true, true);
            
            return STATUS_ERROR;
        }
        else
        {
            received.remove(0, 9);
            emit LOG_I("Kernel ID: " + received, true, true);
            kernel_alive = true;
            return STATUS_SUCCESS;
        }
    }
    else
    {
        emit LOG_E("No valid response from ECU", true, true);
        
        return STATUS_ERROR;
    }

    return STATUS_ERROR;
}

/*
 * EEPROM probe (kernel command 0x08): the kernel finds which wiring the 93Cxx EEPROM is on and its address width.
 * Reply 48 + [format 1][chosen mode, 0 none][address bits][stock flags] + one 10-byte record per wiring + 16 register bytes.
 *
 * @return EEPROM_PROBE_FOUND (size set), EEPROM_PROBE_NONE, EEPROM_PROBE_UNSUPPORTED (an older kernel: 7F 08 34) or EEPROM_PROBE_ERROR
 */
int EepromEcuSubaruDensoSH705xCan::probe_eeprom(uint32_t *size)
{
    static const char *wiring_names[] = { "", "", "SCI3 + PJ2", "SCI3 + PJ3", "SCI4 + PF10" };
    QByteArray payload;

    emit LOG_I("Probing the EEPROM wirings...", true, true);
    payload.append((uint8_t)SUB_KERNEL_PROBE_EEPROM);
    kernel_send(payload);
    QByteArray rsp = kernel_read_payload(serial_read_extra_long_timeout);
    if (rsp.isEmpty())
    {
        emit LOG_E("No valid answer to the EEPROM probe", true, true);
        return EEPROM_PROBE_ERROR;
    }
    if ((uint8_t)rsp.at(0) == 0x7F)
    {
        if (rsp.length() > 2 && (uint8_t)rsp.at(2) == 0x34)
        {
            emit LOG_W("This kernel has no EEPROM probe (an older kernel): trying the wirings one by one", true, true);
            return EEPROM_PROBE_UNSUPPORTED;
        }
        emit LOG_E("EEPROM probe refused: " + FileActions::parse_kernel_nrc_message(rsp), true, true);
        return EEPROM_PROBE_ERROR;
    }
    if ((uint8_t)rsp.at(0) != (SUB_KERNEL_PROBE_EEPROM | 0x40) || rsp.length() < 1 + 4 + 10 + 16 || (uint8_t)rsp.at(1) != 1)
    {
        emit LOG_E("Unexpected answer to the EEPROM probe: " + parse_message_to_hex(rsp), true, true);
        return EEPROM_PROBE_ERROR;
    }

    uint8_t chosen = (uint8_t)rsp.at(2);
    uint8_t abits = (uint8_t)rsp.at(3);
    int records = (rsp.length() - 1 - 4 - 16) / 10;
    if (chosen == 0 || abits < 6 || abits > 11 || chosen > 4)
    {
        emit LOG_E("No EEPROM answered on any wiring", true, true);
        for (int i = 0; i < records; i++)
        {
            const char *r = rsp.constData() + 5 + 10 * i;
            uint8_t mode = (uint8_t)r[0];
            uint8_t flags = (uint8_t)r[3];
            QString what;
            if (flags & 0x08) what = "not tried";
            else
            {
                what = QString("dummy zero %1, both reads %2%3").arg((flags & 0x01) ? "seen" : "not seen").arg((flags & 0x02) ? "equal" : "differ")
                    .arg((flags & 0x04) ? ", DO low too early" : "");
            }
            emit LOG_I(QString("Wiring %1 (%2): address bits %3, flags 0x%4 (%5), DO trace 0x%6, reads 0x%7 / 0x%8")
                .arg(mode).arg(mode <= 4 ? wiring_names[mode] : "?").arg((uint8_t)r[2])
                .arg(flags, 2, 16, QLatin1Char('0')).arg(what)
                .arg(((uint8_t)r[4] << 8) | (uint8_t)r[5], 4, 16, QLatin1Char('0'))
                .arg(((uint8_t)r[6] << 8) | (uint8_t)r[7], 4, 16, QLatin1Char('0'))
                .arg(((uint8_t)r[8] << 8) | (uint8_t)r[9], 4, 16, QLatin1Char('0')), true, true);
        }
        return EEPROM_PROBE_NONE;
    }

    bool x8 = abits & 1;
    *size = x8 ? (1u << abits) : (2u << abits);
    QString chip = (abits <= 7) ? "93C46" : (abits <= 9) ? "93C56 / 93C66" : "93C76 / 93C86";
    emit LOG_I(QString("EEPROM found: %1, %2 bytes, %3, wiring %4 = %5").arg(chip).arg(*size).arg(x8 ? "x8" : "x16")
        .arg(chosen).arg(wiring_names[chosen]), true, true);
    return EEPROM_PROBE_FOUND;
}

/*
 * Read the EEPROM with kernel command 0x07, 0x400 bytes per request, wiring EEPROM_MODE (0 = the one the probe found).
 * The kernel answers 47, then one "7F 07 xx" notice per word whose dummy zero was missing, then the data as a message of its own.
 *
 * @return success
 */
int EepromEcuSubaruDensoSH705xCan::read_mem(uint32_t start_addr, uint32_t length)
{
    QElapsedTimer timer;
    QByteArray mapdata;
    uint32_t addr = start_addr;
    uint32_t remain = length;
    int notices_total = 0;

    emit LOG_I(QString("Reading EEPROM 0x%1 bytes from 0x%2 with wiring mode %3").arg(length, 0, 16).arg(start_addr, 0, 16).arg(EEPROM_MODE), true, true);
    set_progressbar_value(0);
    timer.start();

    while (remain)
    {
        if (kill_process)
            return STATUS_ERROR;

        uint32_t chunk = remain > 0x400 ? 0x400 : remain;
        QByteArray payload;
        payload.append((uint8_t)SUB_KERNEL_READ_EEPROM);
        payload.append((uint8_t)EEPROM_MODE);
        payload.append((uint8_t)(addr >> 16) & 0xFF);
        payload.append((uint8_t)(addr >> 8) & 0xFF);
        payload.append((uint8_t)addr & 0xFF);
        payload.append((uint8_t)(chunk >> 8) & 0xFF);
        payload.append((uint8_t)chunk & 0xFF);
        kernel_send(payload);

        QByteArray rsp = kernel_read_payload(serial_read_extra_long_timeout);
        if (rsp.isEmpty())
        {
            emit LOG_E("No valid response from ECU", true, true);
            return STATUS_ERROR;
        }
        if ((uint8_t)rsp.at(0) != (SUB_KERNEL_READ_EEPROM | 0x40))
        {
            emit LOG_E(QString("EEPROM read at 0x%1 refused: ").arg(addr, 0, 16) + FileActions::parse_kernel_nrc_message(rsp), true, true);
            return STATUS_ERROR;
        }

        int notices = 0;
        QByteArray data;
        while (true)
        {
            if (kill_process)
                return STATUS_ERROR;
            rsp = kernel_read_payload(serial_read_extra_long_timeout);
            if (rsp.isEmpty())
            {
                emit LOG_E(QString("EEPROM data at 0x%1: no answer").arg(addr, 0, 16), true, true);
                return STATUS_ERROR;
            }
            // a notice is 3 bytes, the data at least 4: data starting with 0x7F is not a notice
            if (rsp.length() == 3 && (uint8_t)rsp.at(0) == 0x7F && (uint8_t)rsp.at(1) == SUB_KERNEL_READ_EEPROM)
            {
                notices++;
                continue;
            }
            if ((uint32_t)rsp.length() != chunk)
            {
                emit LOG_E(QString("EEPROM data at 0x%1: the answer is %2 bytes, %3 were expected").arg(addr, 0, 16).arg(rsp.length()).arg(chunk), true, true);
                return STATUS_ERROR;
            }
            data = rsp;
            break;
        }
        if (notices)
            emit LOG_W(QString("EEPROM 0x%1..0x%2: %3 words had no dummy zero (the chip did not answer them, their bytes are not trustworthy)")
                .arg(addr, 0, 16).arg(addr + chunk - 1, 0, 16).arg(notices), true, true);
        notices_total += notices;

        for (int i = 0; i < data.length(); i += 16)
            emit LOG_I(parse_message_to_hex(data.mid(i, 16)), true, true);
        mapdata.append(data);

        addr += chunk;
        remain -= chunk;
        set_progressbar_value((float)(length - remain) / (float)length * 100.0f);
    }

    emit LOG_I(QString("EEPROM read ready, 0x%1 bytes in %2 ms%3").arg(length, 0, 16).arg(timer.elapsed())
        .arg(notices_total ? QString(", %1 words unanswered").arg(notices_total) : QString()), true, true);

    ecuCalDef->FullRomData = mapdata;
    set_progressbar_value(100);

    return STATUS_SUCCESS;
}

/*
 * Send one kernel message over ISO 15765: BE EF len16 payload (padded to 8 bytes, as the kernel ID request)
 */
void EepromEcuSubaruDensoSH705xCan::kernel_send(QByteArray payload)
{
    QByteArray output;
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)((SUB_KERNEL_START_COMM >> 8) & 0xFF));
    output.append((uint8_t)(SUB_KERNEL_START_COMM & 0xFF));
    output.append((uint8_t)(payload.length() >> 8) & 0xFF);
    output.append((uint8_t)payload.length() & 0xFF);
    output.append(payload);
    while (output.length() < 12)
        output.append((uint8_t)0x00);
    serial->write_serial_data_echo_check(output);
}

/*
 * Read one kernel message and return its payload; empty when none came or it is not a BE EF message.
 * Every kernel message is framed BE EF len16 (refusals and EEPROM notices too), after the 4-byte CAN id.
 */
QByteArray EepromEcuSubaruDensoSH705xCan::kernel_read_payload(uint16_t timeout)
{
    QByteArray received = serial->read_serial_data(timeout);
    if (received.length() < 9 || (uint8_t)received.at(4) != ((SUB_KERNEL_START_COMM >> 8) & 0xFF) || (uint8_t)received.at(5) != (SUB_KERNEL_START_COMM & 0xFF))
        return QByteArray();
    int len = ((uint8_t)received.at(6) << 8) | (uint8_t)received.at(7);
    if (received.length() < 8 + len)
    {
        emit LOG_D("Kernel message too short: " + parse_message_to_hex(received), true, true);
        return QByteArray();
    }
    return received.mid(8, len);
}

/*
 * 8bit checksum
 *
 * @return
 */
uint8_t EepromEcuSubaruDensoSH705xCan::cks_add8(QByteArray chksum_data, unsigned len)
{
    uint16_t sum = 0;
/*
    for (int i = 0; i < chksum_data.length(); i++)
    {
        data[i] = chksum_data.at(i);
    }
*/
    for (unsigned i = 0; i < len; i++) {
        sum += (uint8_t)chksum_data.at(i);//data[i];
        if (sum & 0x100) {
            sum += 1;
        }
        sum = (uint8_t) sum;
    }
    return sum;
}

/*
 * Generate denso can seed key from received seed bytes
 *
 * @return seed key (4 bytes)
 */
QByteArray EepromEcuSubaruDensoSH705xCan::generate_seed_key(QByteArray requested_seed)
{
    QByteArray key;

    const uint16_t keytogenerateindex_1[]={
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

    emit LOG_I("Using stock seed key algo", true, true);
    key = calculate_seed_key(requested_seed, keytogenerateindex_1, indextransformation);

    return key;
}

// RSA: Function to compute base^expo mod m
unsigned long long EepromEcuSubaruDensoSH705xCan::decrypt_racerom_seed(unsigned long long base, unsigned long long exponent, unsigned long long modulus) {
    unsigned long long result = 1;
    base = base % modulus;
    while (exponent > 0) {
        if (exponent & 1)
            result = (result * 1LL * base) % modulus;
        base = (base * 1LL * base) % modulus;
        exponent = exponent / 2;
    }
    return result;
}

QByteArray EepromEcuSubaruDensoSH705xCan::generate_ecutek_racerom_can_seed_key(QByteArray requested_seed)
{
    emit LOG_I("Using EcuTek RaceRom RSA algo", true, true);
    // Function 000a86fc
    QByteArray key;
    uint32_t seed;

    seed = (requested_seed.at(0) << 24) & 0xFF000000;
    seed += (requested_seed.at(1) << 16) & 0x00FF0000;
    seed += (requested_seed.at(2) << 8) & 0x0000FF00;
    seed += requested_seed.at(3) & 0x000000FF;
    //seed = 0x00a80730;

    uint32_t d = 0x0A863281;
    uint32_t n = 0x0fda9293;
    seed = decrypt_racerom_seed(seed, d, n);
    QString msg = QString("Seed key: 0x%1").arg(seed, 8, 16, QLatin1Char('0')).toUtf8();
    emit LOG_I(msg, true, true);

    key.clear();
    key.append((uint8_t)(seed >> 24));
    key.append((uint8_t)(seed >> 16));
    key.append((uint8_t)(seed >> 8));
    key.append((uint8_t)seed);

    return key;
}

/*
 * Generate denso can ecutek seed key from received seed bytes
 *
 * @return seed key (4 bytes)
 */
QByteArray EepromEcuSubaruDensoSH705xCan::generate_ecutek_seed_key(QByteArray requested_seed)
{
    QByteArray seed_key;

    const uint16_t keytogenerateindex_1[]={
        0x78B1, 0x4625, 0x201C, 0x9EA5,
        0xAD6B, 0x35F4, 0xFD21, 0x5E71,
        0xB046, 0x7F4A, 0x4B75, 0x93F9,
        0x1895, 0x8961, 0x3ECC, 0x862B
    };


    const uint8_t indextransformation[]={
        0x4, 0x2, 0x5, 0x1, 0x8, 0xC, 0xD, 0x8,
        0xA, 0xD, 0x2, 0xB, 0xF, 0x4, 0x0, 0x3,
        0xB, 0x4, 0x6, 0x0, 0xF, 0x2, 0xD, 0x9,
        0x5, 0xC, 0x1, 0xA, 0x3, 0xD, 0xE, 0x8
    };

    emit LOG_I("Using EcuTek seed key algo", true, true);
    seed_key = calculate_seed_key(requested_seed, keytogenerateindex_1, indextransformation);

    if (flash_method.endsWith("_ecutek_racerom_alt"))
    {
        uint32_t et_rr_seed = 0;
        et_rr_seed = ((uint8_t)seed_key.at(0) << 24) & 0xFF000000;
        et_rr_seed += ((uint8_t)seed_key.at(1) << 16) & 0x00FF0000;
        et_rr_seed += ((uint8_t)seed_key.at(2) << 8) & 0x0000FF00;
        et_rr_seed += (uint8_t)seed_key.at(3) & 0x000000FF;

        et_rr_seed = ((seed_alter^et_rr_seed)^xor_byte_1)*xor_multi;
        et_rr_seed = (et_rr_seed^xor_byte_2)*xor_multi;

        seed_key.clear();
        seed_key.append((uint8_t)(et_rr_seed >> 24) & 0xff);
        seed_key.append((uint8_t)(et_rr_seed >> 16) & 0xff);
        seed_key.append((uint8_t)(et_rr_seed >> 8) & 0xff);
        seed_key.append((uint8_t)(et_rr_seed & 0xff));
        emit LOG_D("Altered seed key: " + parse_message_to_hex(seed_key), true, true);
    }

    return seed_key;
}

/************************************
 * COBB'd Denso CAN ECUs seed key
 ***********************************/
QByteArray EepromEcuSubaruDensoSH705xCan::generate_cobb_seed_key(QByteArray requested_seed)
{
    QByteArray key;

    // 2017 VA model
    const uint16_t keytogenerateindex_1[]={
        0x9DDB, 0x9CFB, 0x9B9A, 0x6136,
        0x59E1, 0xBA03, 0xD683, 0x7092,
        0x9E05, 0x8723, 0xF998, 0x15BB,
        0xB8D5, 0xFF0C, 0x9D91, 0x24B9
    };

    // 2012 STi

    const uint8_t indextransformation[]={
        0x5, 0x6, 0x7, 0x1, 0x9, 0xC, 0xD, 0x8,
        0xA, 0xD, 0x2, 0xB, 0xF, 0x4, 0x0, 0x3,
        0xB, 0x4, 0x6, 0x0, 0xF, 0x2, 0xD, 0x9,
        0x5, 0xC, 0x1, 0xA, 0x3, 0xD, 0xE, 0x8
    };

    emit LOG_I("Using COBB seed key algo", true, true);
    key = calculate_seed_key(requested_seed, keytogenerateindex_1, indextransformation);

    return key;
}

/*
 * Calculate denso seed key from received seed bytes
 *
 * @return seed key (4 bytes)
 */
QByteArray EepromEcuSubaruDensoSH705xCan::calculate_seed_key(QByteArray requested_seed, const uint16_t *keytogenerateindex, const uint8_t *indextransformation)
{
    QByteArray key;

    uint32_t seed, index;
    uint16_t wordtogenerateindex, wordtobeencrypted, encryptionkey;
    int ki, n;

    seed = (requested_seed.at(0) << 24) & 0xFF000000;
    seed += (requested_seed.at(1) << 16) & 0x00FF0000;
    seed += (requested_seed.at(2) << 8) & 0x0000FF00;
    seed += requested_seed.at(3) & 0x000000FF;

    QString msg = QString("Seed: 0x%1").arg(seed, 8, 16, QLatin1Char('0')).toUtf8();
    emit LOG_I(msg, true, true);

    //for (ki = 0; ki < 16; ki++) // Calculate seed from key
    for (ki = 15; ki >= 0; ki--) // Calculate key from seed
    {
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
    msg = QString("Seed key: 0x%1").arg(seed, 8, 16, QLatin1Char('0')).toUtf8();
    emit LOG_I(msg, true, true);

    key.clear();
    key.append((uint8_t)(seed >> 24));
    key.append((uint8_t)(seed >> 16));
    key.append((uint8_t)(seed >> 8));
    key.append((uint8_t)seed);

    return key;
}

/*
 * Encrypt upload data
 *
 * @return encrypted data
 */
QByteArray EepromEcuSubaruDensoSH705xCan::encrypt_payload(QByteArray buf, uint32_t len)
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

QByteArray EepromEcuSubaruDensoSH705xCan::decrypt_payload(QByteArray buf, uint32_t len)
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

QByteArray EepromEcuSubaruDensoSH705xCan::calculate_payload(QByteArray buf, uint32_t len, const uint16_t *keytogenerateindex, const uint8_t *indextransformation)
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
 * Request kernel id
 *
 * @return kernel id
 */
QByteArray EepromEcuSubaruDensoSH705xCan::request_kernel_id()
{
    QByteArray output;
    QByteArray received;
    QByteArray kernelid;
    uint32_t datalen = 0;

    request_denso_kernel_id = true;

    datalen = 0;
    //emit LOG_I("Requesting kernel ID", true, true);
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)((SUB_KERNEL_START_COMM >> 8) & 0xFF));
    output.append((uint8_t)(SUB_KERNEL_START_COMM & 0xFF));
    output.append((uint8_t)((datalen + 1) >> 8) & 0xFF);
    output.append((uint8_t)(datalen + 1) & 0xFF);
    output.append((uint8_t)(SUB_KERNEL_ID & 0xFF));
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);

    serial->write_serial_data_echo_check(output);
    
    delay(200);
    received = serial->read_serial_data(serial_read_long_timeout);
    
    kernelid = received;

    request_denso_kernel_id = false;

    return kernelid;
}

/*
 * Add SSM header to message
 *
 * @return parsed message
 */
QByteArray EepromEcuSubaruDensoSH705xCan::add_ssm_header(QByteArray output, uint8_t tester_id, uint8_t target_id, bool dec_0x100)
{
    uint8_t length = output.length();

    output.insert(0, (uint8_t)0x80);
    output.insert(1, target_id & 0xFF);
    output.insert(2, tester_id & 0xFF);
    output.insert(3, length);

    output.append(calculate_checksum(output, dec_0x100));

    //
    //qDebug () << "Send:" << parse_message_to_hex(output);
    return output;
}

/*
 * Calculate SSM checksum to message
 *
 * @return 8-bit checksum
 */
uint8_t EepromEcuSubaruDensoSH705xCan::calculate_checksum(QByteArray output, bool dec_0x100)
{
    uint8_t checksum = 0;

    for (uint16_t i = 0; i < output.length(); i++)
        checksum += (uint8_t)output.at(i);

    if (dec_0x100)
        checksum = (uint8_t) (0x100 - checksum);

    return checksum;
}

/*
 * Parse QByteArray to readable form
 *
 * @return parsed message
 */
QString EepromEcuSubaruDensoSH705xCan::parse_message_to_hex(QByteArray received)
{
    QString msg;

    for (int i = 0; i < received.length(); i++)
    {
        msg.append(QString("%1 ").arg((uint8_t)received.at(i),2,16,QLatin1Char('0')).toUtf8());
    }

    return msg;
}

void EepromEcuSubaruDensoSH705xCan::set_progressbar_value(int value)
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

void EepromEcuSubaruDensoSH705xCan::delay(int timeout)
{
    QTime dieTime = QTime::currentTime().addMSecs(timeout);
    while (QTime::currentTime() < dieTime)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
}


