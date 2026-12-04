#include "checksum_tcu_mitsu_mh8104_can.h"

ChecksumTcuMitsuMH8104Can::ChecksumTcuMitsuMH8104Can()
{

}

ChecksumTcuMitsuMH8104Can::~ChecksumTcuMitsuMH8104Can()
{

}

QByteArray ChecksumTcuMitsuMH8104Can::calculate_checksum(QByteArray romData)
{
    /****************************
     *
     *  The check the TCU's own boot kernel makes (routine 31 01 02 02 01, kernel fn 0x287C in the TR690 CVT TCU ROM B2B3E16000; startup
     *  FUN_00001578 checks 0x8000 = 0x5aa5 and 0x7fffe = 0xa55a): the 32-bit big-endian words from 0x8000 to 0x7ffff are added up, the u16 at
     *  0x3ffce and the five u32 words at 0x3ffd0..0x3ffe3 are taken off again, 0xffff - 5 is added, and the result must be 0x5aa55aa5.
     *  The balance word is at 0x81fc. With 0x3ffce..0x3ffe3 all 0xff (every known dump) this is the same as the earlier fixed form
     *  (sum - 0xffff + 5 == 0x5aa45aab); the kernel subtracts the real words, so this form stays right if that area is not 0xff.
     *
     * *************************/

    uint32_t checksum_balance_value = 0;
    uint32_t checksum_balance_value_address = 0x81fc;
    uint32_t checksum_target = 0x5aa55aa5;

    QByteArray msg;
    uint32_t checksum = 0;

    bool checksum_ok = true;

    if (romData.length() < 0x80000)
    {
        qDebug() << "Subaru Mitsu MH8104 CAN CVT TCU checksum: ROM shorter than 512 kB, not checked";
        return romData;
    }

    auto word32 = [&romData](int i) -> uint32_t {
        return ((uint8_t)romData.at(i) << 24) + ((uint8_t)romData.at(i + 1) << 16) + ((uint8_t)romData.at(i + 2) << 8) + (uint8_t)romData.at(i + 3);
    };

    for (int i = 0x8000; i < 0x80000; i += 4)
    {
        checksum += word32(i);
    }
    checksum -= ((uint8_t)romData.at(0x3ffce) << 8) + (uint8_t)romData.at(0x3ffcf);
    for (int j = 0x3ffd0; j < 0x3ffe4; j += 4)
    {
        checksum -= word32(j);
    }
    checksum += 0xffff;
    checksum -= 5;
    msg.clear();
    msg.append(QString("Checksum calculated: 0x%1").arg(checksum,8,16,QLatin1Char('0')).toUtf8());
    qDebug() << msg;

    if (checksum != checksum_target)
    {
        qDebug() << "Checksum value mismatch!";
        checksum_ok = false;

        QByteArray balance_value_array;

        checksum_balance_value = ((uint8_t)romData.at(checksum_balance_value_address) << 24);
        checksum_balance_value += ((uint8_t)romData.at(checksum_balance_value_address + 1) << 16);
        checksum_balance_value += ((uint8_t)romData.at(checksum_balance_value_address + 2) << 8);
        checksum_balance_value += ((uint8_t)romData.at(checksum_balance_value_address + 3));

        msg.clear();
        msg.append(QString("Balance value before: 0x%1").arg(checksum_balance_value,8,16,QLatin1Char('0')).toUtf8());
        qDebug() << msg;

        if (checksum > checksum_target)
        {
            checksum_balance_value += checksum_target - checksum;
        }
        else
        {
            checksum_balance_value += checksum_target - checksum;
        }
        msg.clear();
        msg.append(QString("Balance value after: 0x%1").arg(checksum_balance_value,8,16,QLatin1Char('0')).toUtf8());
        qDebug() << msg;

        balance_value_array.append((uint8_t)((checksum_balance_value >> 24) & 0xff));
        balance_value_array.append((uint8_t)((checksum_balance_value >> 16) & 0xff));
        balance_value_array.append((uint8_t)((checksum_balance_value >> 8) & 0xff));
        balance_value_array.append((uint8_t)(checksum_balance_value & 0xff));
        romData.replace(checksum_balance_value_address, balance_value_array.length(), balance_value_array);

        qDebug() << "Subaru Mitsu MH8104 CAN CVT TCU checksum corrected";
    }
    else
    {
        qDebug() << "Subaru Mitsu MH8104 CAN CVT TCU checksum OK";
    }
    if (!checksum_ok)
    {
        QMessageBox::information(nullptr, QObject::tr("Subaru Mitsubishi MH8104 CAN CVT TCU Checksum"), "Checksums corrected");
    }

    return romData;
}

QByteArray ChecksumTcuMitsuMH8104Can::calculate_checksum_mh8111(QByteArray romData)
{
    /****************************
     *
     *  The MH8111 CVT TCU's kernel check (31 01 02 02 01, fn 0x222e6 in BF82408100; FastECU-RE RE_FINDINGS_CAD9006000.md 2026-12-04 cont. 2): the
     *  MH8104 rule over 0x80000..0x17ffff - the BE32 words added up, the u16 at 0x3ffce and the five u32 at 0x3ffd0..0x3ffe3 (in the boot block,
     *  0xff in every known image) taken off, + 0xffff - 5, = 0x5aa55aa5. Balance word 0x8000c (between the vectors at 0x80004 / 0x80008 and 0xff;
     *  different in every calibration, read by no code but whole-block sums).
     *
     * *************************/

    const uint32_t balance_address = 0x8000c;
    const uint32_t target = 0x5aa55aa5;

    if (romData.length() < 0x180000)
    {
        qDebug() << "Subaru Mitsu MH8111 CAN CVT TCU checksum: ROM shorter than 1.5 MB, not checked";
        return romData;
    }

    auto word32 = [&romData](int i) -> uint32_t {
        return ((uint32_t)(uint8_t)romData.at(i) << 24) + ((uint8_t)romData.at(i + 1) << 16) + ((uint8_t)romData.at(i + 2) << 8) + (uint8_t)romData.at(i + 3);
    };

    uint32_t checksum = 0;
    for (int i = 0x80000; i < 0x180000; i += 4)
        checksum += word32(i);
    checksum -= ((uint8_t)romData.at(0x3ffce) << 8) + (uint8_t)romData.at(0x3ffcf);
    for (int j = 0x3ffd0; j < 0x3ffe4; j += 4)
        checksum -= word32(j);
    checksum += 0xffff;
    checksum -= 5;
    qDebug() << QString("MH8111 checksum calculated: 0x%1").arg(checksum, 8, 16, QLatin1Char('0'));

    if (checksum == target)
    {
        qDebug() << "Subaru Mitsu MH8111 CAN CVT TCU checksum OK";
        return romData;
    }

    uint32_t balance = word32(balance_address) + target - checksum;
    QByteArray balance_value_array;
    balance_value_array.append((char)((balance >> 24) & 0xff));
    balance_value_array.append((char)((balance >> 16) & 0xff));
    balance_value_array.append((char)((balance >> 8) & 0xff));
    balance_value_array.append((char)(balance & 0xff));
    romData.replace(balance_address, balance_value_array.length(), balance_value_array);
    qDebug() << "Subaru Mitsu MH8111 CAN CVT TCU checksum corrected";
    QMessageBox::information(nullptr, QObject::tr("Subaru Mitsubishi MH8111 CAN CVT TCU Checksum"), "Checksums corrected");

    return romData;
}
