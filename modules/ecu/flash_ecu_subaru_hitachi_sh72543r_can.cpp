#include "flash_ecu_subaru_hitachi_sh72543r_can.h"
#include "../read_page_check.h"
#include "../page_write_retry.h"
#include "serial_port_actions.h"
#include <QMessageBox>
#include <QPushButton>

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
    // Do not change the existing command sequence or allow cancellation in
    // the middle of a synchronous IPC transaction.
#if defined(_WIN32)
    SerialPortActions::ResponsiveJ2534Wait responsiveWait(*serial);
    setWindowModality(Qt::ApplicationModal);
#endif
    this->show();

    if (cmd_type != "read" && cmd_type != "write" && cmd_type != "test_write")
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
                    emit LOG_I(cmd_type == "test_write" ? "Test writing ROM to ECU Subaru using CAN (stops before the erase)" : "Writing ROM to ECU Subaru using CAN", true, true);
                    result = write_mem();
                    if (car_quieted)
                    {
                        emit LOG_I("Waking the other modules of the car...", true, true);
                        broadcast_frames(true);
                    }
                }
            }
            emit external_logger("Finished");

            if (result == STATUS_SUCCESS && stopped_before_erase)
            {
                QMessageBox::information(this, tr("ECU Operation"), QString(cmd_type == "test_write"
                                                                                ? "Test write OK: the ECU entered its on-board kernel (" + entry_way + "). Nothing was erased or written. "
                                                                                : "Write stopped before the erase: nothing was erased or written. ")
                                         + (kernel_alive ? "The ECU stays in boot mode until a ROM is written."
                                                         : "Switch the ignition off and on: the ECU starts its own program again."));
                this->close();
            }
            else if (result == STATUS_SUCCESS)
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

FlashEcuSubaruHitachiSH72543rCan::~FlashEcuSubaruHitachiSH72543rCan()
{
    delete ui;
}

void FlashEcuSubaruHitachiSH72543rCan::closeEvent(QCloseEvent *event)
{
    Q_UNUSED(event)
    kill_process = true;
}

/*
 * Connect to Subaru TCU Hitachi CAN bootloader
 *
 * @return success
 */
int FlashEcuSubaruHitachiSH72543rCan::connect_bootloader()
{
    QByteArray output;
    QByteArray received;
    QByteArray seed;
    QByteArray seed_key;

    QString ecuid;
    QString calid;

    if (!serial->is_serial_port_open())
    {
        emit LOG_I("ERROR: Serial port is not open.", true, true);
        return STATUS_ERROR;
    }

    /*
     * The probe is the write's RequestDownload (34 04 33 + window), not B7. The ECU is in one of three states:
     *  - the application: 34 needs the programming session and the key, so it is refused and nothing changes;
     *  - the on-board kernel in RAM (a write failed, the power stayed on): it answers 74 20 01 04 and only sets the window;
     *  - the boot loop (a write failed and the ECU was power-cycled: the application markers at 0x6000 / 0x1FFFF2 are
     *    missing, so the application is not started): it answers nothing but a 34, takes that one without session or key,
     *    copies the kernel to RAM and jumps into it, which answers 74 20 01 04. B7 gets no answer there.
     * (Read from the LF79100P / LF79002P / LF78001H / LF75300H boot code.)
     */
    emit LOG_I("Checking if OBK is already running...", true, true);
    output = request_download_message();
    if (!output.isEmpty())
    {
        serial->write_serial_data_echo_check(output);

        delay(50);
        received = serial->read_serial_data(serial_read_timeout);
        if (received.length() > 5)
        {
            if ((uint8_t)received.at(4) == 0x74 && (uint8_t)received.at(5) == 0x20)
            {
                emit LOG_I("OBK is active", true, true);
                emit LOG_D("Response: " + parse_message_to_hex(received), true, true);
                kernel_alive = true;
                return STATUS_SUCCESS;
            }
        }
    }

    emit LOG_I("OBK not active, initialising ECU...", true, true);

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

    emit LOG_I("Requesting CAL ID...", true, true);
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

    emit LOG_I("Initializing bootloader...", true, true);

    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0xA8);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0xD7);

    
    serial->write_serial_data_echo_check(output);
    delay(200);
    received = serial->read_serial_data(serial_read_timeout);
    // The Hitachi SH7058 tells bench from car by this answer (A0 / 20 = bench); a dealer tool's in-car SH7059 write got E8 00.
    // The write (enter_kernel_session) uses it to pick the first way in.
    programming_mode = (received.length() > 5 && (uint8_t)received.at(4) == 0xE8) ? (uint8_t)received.at(5) : -1;
    emit LOG_I("Programming mode (A8 00 00 00 D7): " + (received.length() > 4 ? parse_message_to_hex(received.mid(4)) : QString("no answer")), true, true);

    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0xA8);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x01);
    output.append((uint8_t)0x3B);

    
    serial->write_serial_data_echo_check(output);
    delay(200);
    received = serial->read_serial_data(serial_read_timeout);
    

    emit LOG_I("Test script complete", true, true);
    return STATUS_SUCCESS;
}

/*
 * Read memory from Subaru TCU Hitachi CAN bootloader
 *
 * @return success
 */
int FlashEcuSubaruHitachiSH72543rCan::read_mem(uint32_t start_addr, uint32_t length)
{
    QElapsedTimer timer;
    QByteArray output;
    QByteArray received;
    QByteArray msg;
    QByteArray pagedata;
    QByteArray mapdata;
    uint32_t cplen = 0;
    QByteArray seed;
    QByteArray seed_key;

    uint32_t pagesize = 0x400;

    if (kernel_alive)
    {
        emit LOG_E("The ECU is running its on-board kernel, not the original application, so it cannot be read. A write was interrupted: write a ROM to the ECU first.", true, true);
        return STATUS_ERROR;
    }

    // start and length come from the selected memory model (romsize): 2 MB for SH72543R, 2.5 MB for SH72544R
    if (length == 0)
        length = 0x200000;

    uint32_t skip_start = start_addr & (pagesize - 1); //if unaligned, we'll be receiving this many extra bytes
    uint32_t addr = start_addr - skip_start;
    uint32_t willget = (skip_start + length + pagesize - 1) & ~(pagesize - 1);
    uint32_t len_done = 0;  //total data written to file

    emit LOG_I("Settting dump start & length...", true, true);

    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x10);
    output.append((uint8_t)0x03);
    
    serial->write_serial_data_echo_check(output);
    delay(200);
    received = serial->read_serial_data(serial_read_timeout);
    

    if (received.length() > 5)
    {
        if ((uint8_t)received.at(4) != 0x50 || (uint8_t)received.at(5) != 0x03)
        {
            emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);
            
        }
    }
    else
    {
        emit LOG_E("No valid response from ECU", true, true);
        
    }

    emit LOG_I("Starting seed request...", true, true);

    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x27);
    output.append((uint8_t)0x01);
    
    serial->write_serial_data_echo_check(output);
    delay(200);
    received = serial->read_serial_data(serial_read_timeout);
    

    if (received.length() > 9)
    {
        if ((uint8_t)received.at(4) != 0x67 || (uint8_t)received.at(5) != 0x01)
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

    emit LOG_I("Sending seed key...", true, true);

    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x27);
    output.append((uint8_t)0x02);
    output.append(seed_key);

    
    serial->write_serial_data_echo_check(output);
    delay(200);
    received = serial->read_serial_data(serial_read_timeout);
    

    if (received.length() > 5)
    {
        if ((uint8_t)received.at(4) != 0x67 || (uint8_t)received.at(5) != 0x02)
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

    // send 0xB7 command to kernel to dump from ROM
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x23);
    output.append((uint8_t)0x24);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x04);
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

        //length = 7FFF0;

        output[7] = (uint8_t)((addr >> 16) & 0xFF);
        output[8] = (uint8_t)((addr >> 8) & 0xFF);
        output[9] = (uint8_t)(addr & 0xFF);
        //output[10] = ((uint8_t)0x04);
        //output[11] = ((uint8_t)0x00);

        
        serial->write_serial_data_echo_check(output);
        received = ReadPageCheck::past_pending([&](int ms) { return serial->read_serial_data(ms); }, serial->read_serial_data(serial_read_timeout), serial_read_timeout);

        // The answer must be 63 and the whole page: an empty or short one used to be appended as it came, shifting the rest of the ROM
        if (received.length() <= 4)
        {
            emit LOG_E(QString("Reading 0x%1: no answer from ECU").arg(addr, 0, 16), true, true);
            return STATUS_ERROR;
        }
        if ((uint8_t)received.at(4) != 0x63)
        {
            emit LOG_E(QString("Reading 0x%1: wrong response from ECU: ").arg(addr, 0, 16) + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);
            return STATUS_ERROR;
        }
        QString page_error = ReadPageCheck::page_length_error(received, (int)(5 + pagesize), addr);
        if (!page_error.isEmpty())
        {
            emit LOG_E(page_error, true, true);
            return STATUS_ERROR;
        }

        pagedata.clear();
        pagedata = received.remove(0, 5);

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
        msg = QString("Kernel read addr:  0x%1  length:  0x%2,  %3  B/s  %4 s").arg(start_address).arg(block_len).arg(curspeed, 6, 10, QLatin1Char(' ')).arg(tleft, 6, 10, QLatin1Char(' ')).toUtf8();
        emit LOG_I(msg, true, true);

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

    emit LOG_I("Sending stop command...", true, true);

    int try_count = 0;
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x10);
    output.append((uint8_t)0x01);

    while (try_count < 6)
    {
        serial->write_serial_data_echo_check(output);
        
        delay(200);
        received = serial->read_serial_data(serial_read_long_timeout);
        if (received != "")
            break;
        try_count++;
    }

    ecuCalDef->FullRomData = mapdata;
    set_progressbar_value(100);

    return STATUS_SUCCESS;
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

    // The boot block starts the application only with 0x5555 at the window start and 0xAAAA at end - 0xE (LF79100P FUN_00000C54; the same
    // words on LF9F000R and the SH7059 AF5G200D / AF5G800C). An image without them - e.g. a 2 MB SH72543R read cut off at 1.5 MB, as
    // LF75300T is - would leave the ECU in its boot loop.
    {
        uint32_t win_start = flashdevices[mcu_type_index].fblocks[1].start;
        uint32_t end_marker = flashdevices[mcu_type_index].romsize - 0x0E;
        uint16_t first = ((uint8_t)filedata.at(win_start) << 8) | (uint8_t)filedata.at(win_start + 1);
        uint16_t last = ((uint8_t)filedata.at(end_marker) << 8) | (uint8_t)filedata.at(end_marker + 1);
        if (first != 0x5555 || last != 0xAAAA)
        {
            emit LOG_E(QString("This ROM is not a complete image for this ECU: the boot block needs 0x5555 at 0x%1 and 0xAAAA at 0x%2, the ROM has 0x%3 / 0x%4 "
                               "(a read of a bigger flash cut short, or the wrong protocol). Nothing was erased.")
                       .arg(win_start, 0, 16).arg(end_marker, 0, 16).arg(first, 4, 16, QLatin1Char('0')).arg(last, 4, 16, QLatin1Char('0')), true, true);
            return STATUS_ERROR;
        }
    }

    QScopedArrayPointer<uint8_t> data_array(new uint8_t[filedata.length()]);

    int block_modified[16] = {0,1,1};   // assume blocks after 0x8000 are modified

    unsigned bcnt;  // 13 blocks in M32R_512kB, but kernelmemorymodels.h has 11. Of these 11, the first 3 are not flashed by OBK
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
        emit LOG_I("--- erasing ECU flash memory ---", true, true);
        if (erase_mem())
        {
            if (stopped_before_erase)
                return STATUS_SUCCESS;
            emit LOG_I("--- erasing did not complete successfully ---", true, true);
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
 * Upload kernel to Subaru Denso CAN (iso15765) 32bit ECUs
 *
 * @return success
 */
int FlashEcuSubaruHitachiSH72543rCan::reflash_block(const uint8_t *newdata, const struct flashdev_t *fdt, unsigned blockno)
{
    uint32_t start_address;
    uint32_t pl_len;
    uint16_t maxblocks;
    uint16_t blockctr;
    uint32_t blockaddr;

    uint32_t start = fdt->fblocks[blockno].start;
    uint32_t byteindex = fdt->fblocks[blockno].start;
    uint16_t blocksize = 0x100;
    unsigned long chrono;
    unsigned curspeed = 0, tleft = 0;
    QElapsedTimer timer;

    QByteArray output;
    QByteArray received;
    QByteArray msg;

    set_progressbar_value(0);

    if (blockno >= fdt->numblocks) {
        emit LOG_I("block " + QString::number(blockno) + " out of range !", true, true);
        return STATUS_ERROR;
    }

    start_address = fdt->fblocks[blockno].start;
    pl_len = fdt->fblocks[blockno].len;
    maxblocks = pl_len / blocksize;

    QString start_addr = QString("%1").arg((uint32_t)start_address,8,16,QLatin1Char('0')).toUpper();
    QString length = QString("%1").arg((uint32_t)pl_len,8,16,QLatin1Char('0')).toUpper();
    msg = QString("Flash block addr: 0x" + start_addr + " len: 0x" + length).toUtf8();
    emit LOG_I(msg, true, true);

    int try_count = 0;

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
            o.address = blockaddr;
            o.answer_ms = serial_read_timeout;
            o.unit = "ECU";
            QString error = PageWriteRetry::write_page(
                [&]() { serial->write_serial_data_echo_check(output); delay(10); },
                [&](int ms) { return serial->read_serial_data(ms); },
                o, [&](const QString &line) { emit LOG_W(line, true, true); });
            if (!error.isEmpty())
            {
                emit LOG_E(error, true, true);
                return STATUS_ERROR;
            }
        }
        
        //received = serial->read_serial_data(200, serial_read_short_timeout);
        //

        QString start_address = QString("%1").arg(start,8,16,QLatin1Char('0'));
        QString block_len = QString("%1").arg(blocksize,8,16,QLatin1Char('0')).toUpper();
        msg = QString("Kernel write addr: 0x%1 length: 0x%2, %3 B/s %4 s remain").arg(start_address).arg(block_len).arg(curspeed, 6, 10, QLatin1Char(' ')).arg(tleft, 6, 10, QLatin1Char(' ')).toUtf8();
        emit LOG_I(msg, true, true);

        start += blocksize;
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

        float pleft = (float)blockctr / (float)maxblocks * 100;
        set_progressbar_value(pleft);

    }

    set_progressbar_value(100);

    emit LOG_I("Closing out Flashing of this block...", true, true);
    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x37);

    try_count = 0;
    while (try_count < 20)
    {
        serial->write_serial_data_echo_check(output);
        
        received = serial->read_serial_data(serial_read_long_timeout);
        if (received.length() > 4)
        {
            if ((uint8_t)received.at(4) == 0x77)
            {
                emit LOG_I("Flashing of block closed", true, true);
                
                break;
            }
            else
            {
                emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);
                
                //return STATUS_ERROR;
            }
        }
        else
        {
            emit LOG_E("No valid response from ECU", true, true);
            
        }
        try_count++;
    }
    if (try_count == 20)
        return STATUS_ERROR;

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

    try_count = 0;
    while (try_count < 20)
    {
        serial->write_serial_data_echo_check(output);
        received = serial->read_serial_data(serial_read_timeout);
        // 7F 31 78 = response pending: the kernel is still summing the flash, the result follows (not asked again).
        for (int i = 0; i < 30 && received.length() > 6 && (uint8_t)received.at(4) == 0x7F && (uint8_t)received.at(5) == 0x31 && (uint8_t)received.at(6) == 0x78; i++)
            received = serial->read_serial_data(serial_read_timeout);
        if (received.length() > 6)
        {
            if ((uint8_t)received.at(4) == 0x71 && (uint8_t)received.at(5) == 0x01 && (uint8_t)received.at(6) == 0x02)
            {
                emit LOG_I("Checksum verified...", true, true);
                return STATUS_SUCCESS;
            }
            // 7F 31 22 is the kernel's "the flash does not add up to 0x5AA5" (routine 0x0202, LF79100P 0x319E /
            // LF9F000R 0x313A): asking again cannot change it.
            else if ((uint8_t)received.at(4) == 0x7F && (uint8_t)received.at(5) == 0x31 && (uint8_t)received.at(6) == 0x22)
            {
                emit LOG_E("ROM checksum error: the flash does not add up (" + FileActions::parse_nrc_message(received.mid(4, received.length()-1)) + ")", true, true);
                return STATUS_ERROR;
            }
            else
            {
                emit LOG_E("Wrong response from ECU: " + FileActions::parse_nrc_message(received.mid(4, received.length()-1)), true, true);
                //return STATUS_ERROR;
            }
        }
        else
        {
            emit LOG_E("No valid response from ECU", true, true);
        }
        try_count++;
    }
    return STATUS_ERROR;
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

int FlashEcuSubaruHitachiSH72543rCan::erase_mem()
{
    QByteArray output;
    QByteArray received;
    QByteArray seed;
    QByteArray seed_key;

    if (!serial->is_serial_port_open())
    {
        emit LOG_I("ERROR: Serial port is not open.", true, true);
        return STATUS_ERROR;
    }

    // With the kernel already running (see connect_bootloader) the way in is skipped: the kernel knows none of it.
    // Otherwise bench (10 43 / key / 10 42) or in-car (10 03 / key / 10 02), chosen by the ECU's answers (enter_kernel_session).
    if (kernel_alive)
        entry_way = "the kernel was already running";
    else if (enter_kernel_session() != STATUS_SUCCESS)
        return STATUS_ERROR;
    else if (car_quieted)
        delay(900);     // the captured tool's pause between 50 02 and the window request

    /*
     * The flash size of the ECU itself, before anything is erased. The kernel's 34 only sets the window and refuses one
     * longer than its own flash (SH72543R: 0x1FA000, SH72544R: 0x27A000; read from the LF79100P / LF79002P / LF78001H /
     * LF75300H / LF9F000R boot code). An SH72544R would take the 2 MB window, have only 0x6000..0x1FFFFF rewritten, keep
     * its old top block (with the 0xAAAA marker the boot block checks) and start that mixed image. So a 2 MB write first
     * asks for the 2.5 MB window: accepted = the ECU is an SH72544R, stop.
     */
    if (flashdevices[mcu_type_index].romsize == 0x200000)
    {
        emit LOG_I("Checking the flash size of the ECU...", true, true);
        output = request_download_message(0x27A000);
        if (output.isEmpty())
            return STATUS_ERROR;
        serial->write_serial_data_echo_check(output);
        delay(200);
        received = serial->read_serial_data(serial_read_timeout);
        if (received.length() > 5 && (uint8_t)received.at(4) == 0x74 && (uint8_t)received.at(5) == 0x20)
        {
            emit LOG_E("This ECU has a 2.5 MB flash (Hitachi SH72544R), not the 2 MB SH72543R the selected protocol is for. Nothing was erased. "
                       "Connect with sub_ecu_hitachi_sh72544r_can_2_5mb and a 2.5 MB ROM.", true, true);
            return STATUS_ERROR;
        }
        if (!(received.length() > 5 && (uint8_t)received.at(4) == 0x7F && (uint8_t)received.at(5) == 0x34))
        {
            emit LOG_E("Could not check the flash size of the ECU. Nothing was erased.", true, true);
            return STATUS_ERROR;
        }
    }

    /*
     * A 1.5 MB SH7059 write on a 2 MB / 2.5 MB ECU would rewrite only 0x8000..0x17FFFF of it and keep both markers: a window that
     * ends above 1.5 MB is accepted only by the bigger flashes (SH7059: end at most 0x180000), so it is asked for first.
     */
    if (flashdevices[mcu_type_index].romsize == 0x180000)
    {
        emit LOG_I("Checking the flash size of the ECU...", true, true);
        output = request_download_message(0x1F0000);
        if (output.isEmpty())
            return STATUS_ERROR;
        serial->write_serial_data_echo_check(output);
        delay(200);
        received = serial->read_serial_data(serial_read_timeout);
        if (received.length() > 5 && (uint8_t)received.at(4) == 0x74 && (uint8_t)received.at(5) == 0x20)
        {
            emit LOG_E("This ECU has a flash larger than 1.5 MB (Hitachi SH72543R / SH72544R), not the SH7059 the selected protocol is for. Nothing was erased. "
                       "Connect with sub_ecu_hitachi_sh72543r_can or sub_ecu_hitachi_sh72544r_can_2_5mb.", true, true);
            return STATUS_ERROR;
        }
        if (!(received.length() > 5 && (uint8_t)received.at(4) == 0x7F && (uint8_t)received.at(5) == 0x34))
        {
            emit LOG_E("Could not check the flash size of the ECU. Nothing was erased.", true, true);
            return STATUS_ERROR;
        }
    }

    emit LOG_I("Settting flash start & length...", true, true);

    output = request_download_message();
    if (output.isEmpty())
        return STATUS_ERROR;
    emit LOG_I("Request download: " + parse_message_to_hex(output.mid(4)), true, true);

    serial->write_serial_data_echo_check(output);
    delay(200);
    received = serial->read_serial_data(serial_read_timeout);
    

    if (received.length() > 5)
    {
        if (flashdevices[mcu_type_index].romsize > 0x200000 && (uint8_t)received.at(4) == 0x7F && (uint8_t)received.at(5) == 0x34)
        {
            emit LOG_E("The ECU refused the 2.5 MB flash window (" + FileActions::parse_nrc_message(received.mid(4, received.length()-1))
                       + "): it is most likely a 2 MB SH72543R. Nothing was erased. Connect with sub_ecu_hitachi_sh72543r_can and a 2 MB ROM.", true, true);
            return STATUS_ERROR;
        }
        if (flashdevices[mcu_type_index].romsize == 0x200000 && (uint8_t)received.at(4) == 0x7F && (uint8_t)received.at(5) == 0x34)
        {
            emit LOG_E("The ECU refused the 2 MB flash window (" + FileActions::parse_nrc_message(received.mid(4, received.length()-1))
                       + "): it may be a 1.5 MB Hitachi SH7059 (its window starts at 0x8000). Nothing was erased. Connect with sub_ecu_hitachi_sh7059_can and a 1.5 MB ROM.", true, true);
            return STATUS_ERROR;
        }
        if ((uint8_t)received.at(4) != 0x74 || (uint8_t)received.at(5) != 0x20)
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

    // The kernel runs (74 20) and nothing is erased yet: a test write stops here; a write asks the user whether the erase and the write go on.
    emit LOG_I("The on-board kernel runs (" + entry_way + "). Nothing has been erased yet.", true, true);
    if (cmd_type == "test_write")
    {
        stopped_before_erase = true;
        emit LOG_I("Test write: the way into the kernel works. Stopping before the erase - nothing was erased or written.", true, true);
        return STATUS_ERROR;
    }
    QMessageBox confirm(QMessageBox::Warning, tr("Write ECU"),
                        "The ECU's on-board kernel is running (" + entry_way + "). Nothing has been erased yet.\n\n"
                        "Erase and write: the flash is erased and the ROM written (several minutes). Do not touch the ignition, adapter or cable until it has finished.\n\n"
                        + QString(kernel_alive ? "Stop: nothing is erased; the ECU stays in boot mode until a ROM is written."
                                               : "Stop: nothing is erased; switch the ignition off and on and the ECU starts its own program again."),
                        QMessageBox::NoButton, this);
    QPushButton *erase_button = confirm.addButton(tr("Erase and write"), QMessageBox::AcceptRole);
    QPushButton *stop_button = confirm.addButton(tr("Stop"), QMessageBox::RejectRole);
    confirm.setDefaultButton(stop_button);
    confirm.setEscapeButton(stop_button);
    confirm.exec();
    if (confirm.clickedButton() != erase_button)
    {
        stopped_before_erase = true;
        emit LOG_I("Stopped by the user before the erase - nothing was erased or written.", true, true);
        return STATUS_ERROR;
    }

    emit LOG_I("Erasing ECU ROM...", true, true);

    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)0xE0);
    output.append((uint8_t)0x31);
    output.append((uint8_t)0x01);
    output.append((uint8_t)0x02);
    output.append((uint8_t)0x01);
    output.append((uint8_t)0x0f);
    output.append((uint8_t)0xff);
    output.append((uint8_t)0xff);
    output.append((uint8_t)0xff);

    
    delay(100);
    serial->write_serial_data_echo_check(output);

    received = serial->read_serial_data(serial_read_timeout);
    

    uint8_t try_count = 0;
    while (try_count < 20)
    {
        received = serial->read_serial_data(serial_read_timeout);
        if (received.length() > 6)
        {
            if ((uint8_t)received.at(4) != 0x71 || (uint8_t)received.at(5) != 0x01 || (uint8_t)received.at(6) != 0x02)
            {
                emit LOG_I(".", false, false);
            }
            else if ((uint8_t)received.at(4) == 0x71 && (uint8_t)received.at(5) == 0x01 && (uint8_t)received.at(6) == 0x02)
            {
                emit LOG_I("", false, true);
                
                break;
            }
        }
        else
        {
            emit LOG_I(".", false, false);
        }
        delay(500);
        try_count++;
    }
    if (try_count >= 20)
    {
        emit LOG_E("Flash area erase failed: " + parse_message_to_hex(received), true, true);
        
        return STATUS_ERROR;
    }

    emit LOG_I("Flash erased! Starting flash write, do not power off!", true, true);

    return STATUS_SUCCESS;
}


/*
 * One request to `id` (0x7E0 = the ECU; 0x7DF / other ids = broadcast or other modules), then one answer read.
 */
QByteArray FlashEcuSubaruHitachiSH72543rCan::uds_request(uint16_t id, const QByteArray &payload, int settle_ms)
{
    QByteArray output;
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)((id >> 8) & 0xFF));
    output.append((uint8_t)(id & 0xFF));
    output.append(payload);
    serial->write_serial_data_echo_check(output);
    delay(settle_ms);
    return serial->read_serial_data(serial_read_timeout);
}

/*
 * Quiets (wake = false) or wakes (wake = true) the other modules of the car around an in-car entry. The quieting frames and the
 * pause after each are exactly what a dealer tool sent on a Hitachi SH7059 in a car (2025-06-11 capture; Qt's Denso SH72531 set
 * plus the SH7058's 7E1 04): 7A2 10 C0; 7DF 10 03 (all modules, the ECU too, into the extended session); 7E1 04 (OBD mode 04 to
 * the TCU: clears its fault codes); 7B0 10 03; 85 02 (fault logging off) to 0x7B0 and 0x7DF, twice; 7DF 28 03 01 (normal messages
 * off). Waking (normal messages, fault logging, default session) is FastECU's own addition; the captured tool sends none.
 * Answers are not looked at; the ECU's own answers to the broadcast are drained.
 */
void FlashEcuSubaruHitachiSH72543rCan::broadcast_frames(bool wake)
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
        serial->write_serial_data_echo_check(output);
        delay(f.wait_ms);
    }
    for (int i = 0; i < 16; i++)
        if (serial->read_serial_data(serial_read_extra_short_timeout).isEmpty())
            break;
}

/*
 * Puts the application into a session in which it hands the 34 window request to the boot block, which copies the kernel to RAM
 * and jumps there: session 42 or 02, with the key (FastECU-RE RE_FINDINGS_LF9D000d.md, the application's 10 handler; the same code
 * in LF79100P; the same service table in the SH7059 AF5G200D).
 *  - Bench: 10 43 needs the gate flag 99A7F.5 and the voltage byte in 0x80..0xB4; then the key (27 is answered in session 43) and 10 42.
 *  - In-car (as the captured dealer tool on an SH7059): the car is quieted (broadcast_frames; its 7DF 10 03 puts the ECU into session 03,
 *    where 27 is answered; 7E0 10 03 only when the seed request goes unanswered), the key, four SSM reads (A8: flags 0xD5 / 0x13B,
 *    battery 0x1C, engine speed 0x0E / 0x0F; a running engine stops here), 10 02 (needs the key, the voltage byte, engine and car at rest).
 * Which first: the A8 00 00 00 D7 answer from connect_bootloader (A0 / 20 = bench, any other answer = in-car, no answer = bench). A refused
 * 10 43 / 10 42 goes in-car; a refused 10 02 goes bench unless it is "conditions not correct" (then that is reported).
 */
int FlashEcuSubaruHitachiSH72543rCan::enter_kernel_session()
{
    auto positive = [](const QByteArray &r, uint8_t sid, uint8_t sub) { return r.length() > 5 && (uint8_t)r.at(4) == sid && (uint8_t)r.at(5) == sub; };
    auto refused = [](const QByteArray &r) { return r.length() > 6 && (uint8_t)r.at(4) == 0x7F && (uint8_t)r.at(5) == 0x10; };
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
        emit LOG_I("In-car programming: accessing, please wait...", true, true);
        if (!car_quieted)
        {
            emit LOG_I("Quieting the other modules of the car...", true, true);
            car_quieted = true;
            broadcast_frames(false);
        }
        emit LOG_I("Starting seed request...", true, true);
        QByteArray received = uds_request(0x7E0, QByteArray::fromHex("2701"));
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
        QByteArray battery = value("A80000001C");
        QByteArray rpm = value("A80000000E00000F");
        int engine_rpm = rpm.length() >= 2 ? ((((uint8_t)rpm.at(0)) << 8) | (uint8_t)rpm.at(1)) / 4 : -1;
        emit LOG_I("Conditions: battery " + (battery.isEmpty() ? QString("no answer") : QString::number((uint8_t)battery.at(0) * 0.08, 'f', 1) + " V")
                   + ", engine speed " + (engine_rpm < 0 ? QString("no answer") : QString::number(engine_rpm) + " rpm")
                   + ", flags D5 " + (flag_d5.isEmpty() ? QString("-") : parse_message_to_hex(flag_d5))
                   + " / 13B " + (flag_13b.isEmpty() ? QString("-") : parse_message_to_hex(flag_13b)), true, true);
        if (engine_rpm > 0)
        {
            emit LOG_E("The engine is running (" + QString::number(engine_rpm) + " rpm). Stop the engine, leave the ignition ON and try again. Nothing was erased.", true, true);
            return -1;
        }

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
    QTime dieTime = QTime::currentTime().addMSecs(timeout);
    while (QTime::currentTime() < dieTime)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
}

