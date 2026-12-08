#include "checksum_ecu_subaru_denso_sh7xxx.h"

ChecksumEcuSubaruDensoSH7xxx::ChecksumEcuSubaruDensoSH7xxx()
{

}

ChecksumEcuSubaruDensoSH7xxx::~ChecksumEcuSubaruDensoSH7xxx()
{

}

QByteArray ChecksumEcuSubaruDensoSH7xxx::calculate_checksum(QByteArray romData, uint32_t checksum_area_start, uint32_t checksum_area_length, int32_t offset, bool quiet)
{
    QByteArray checksum_array;

    uint32_t checksum_area_end = checksum_area_start + checksum_area_length;
    uint32_t checksum_dword_addr_lo = 0;
    uint32_t checksum_dword_addr_hi = 0;
    uint32_t checksum = 0;
    uint32_t checksum_temp = 0;
    uint32_t checksum_diff = 0;
    uint32_t checksum_check = 0;
    uint8_t checksum_block = 0;

    bool checksum_ok = true;


    for (uint32_t i = checksum_area_start; i < checksum_area_end; i+=12)
    {
        checksum = 0;
        checksum_temp = 0;
        checksum_dword_addr_lo = 0;
        checksum_dword_addr_hi = 0;
        checksum_diff = 0;

        for (int j = 0; j < 4; j++)
        {
            checksum_dword_addr_lo = (checksum_dword_addr_lo << 8) + (uint8_t)romData.at(i + j);
            checksum_dword_addr_hi = (checksum_dword_addr_hi << 8) + (uint8_t)romData.at(i + 4 + j);
            checksum_diff = (checksum_diff << 8) + (uint8_t)romData.at(i + 8 + j);
        }
        if (checksum_dword_addr_lo == 0 && checksum_dword_addr_hi == 0)
        {
            offset = 0;
        }
        uint32_t checksum_dword_addr_lo_with_offset = checksum_dword_addr_lo + offset;
        uint32_t checksum_dword_addr_hi_with_offset = checksum_dword_addr_hi + offset;
        if (i == checksum_area_start && checksum_dword_addr_lo_with_offset == 0 && checksum_dword_addr_hi_with_offset == 0 && checksum_diff == 0x5aa5a55a)
        {
            qDebug() << "ROM has all checksums disabled";
            QMessageBox::information(nullptr, QObject::tr("32-bit checksum"), "ROM has all checksums disabled");
            return QByteArray();
        }

        if (checksum_dword_addr_lo_with_offset == 0 && checksum_dword_addr_hi_with_offset == 0 && checksum_diff == 0x5aa5a55a)
        {
            //QMessageBox::information(nullptr, QObject::tr("32-bit checksum"), "Checksums disabled");
        }
        if (checksum_dword_addr_lo_with_offset != 0 && checksum_dword_addr_hi_with_offset != 0 && checksum_diff != 0x5aa5a55a)
        {
            for (uint32_t j = checksum_dword_addr_lo_with_offset; j < checksum_dword_addr_hi_with_offset; j+=4)
            {
                for (int k = 0; k < 4; k++)
                {
                    checksum_temp = (checksum_temp << 8) + (uint8_t)(romData.at(j + k));
                }
                checksum += checksum_temp;
            }
        }
        checksum_check = 0x5aa5a55a - checksum;

        if (checksum_diff == checksum_check)
        {
            qDebug() << "Checksum block " + QString::number(checksum_block) + " OK";
        }
        else
        {
            qDebug() << "Checksum block " + QString::number(checksum_block) + " NOK";
            checksum_ok = false;
        }

        checksum_array.append(checksum_dword_addr_lo >> 24);
        checksum_array.append(checksum_dword_addr_lo >> 16);
        checksum_array.append(checksum_dword_addr_lo >> 8);
        checksum_array.append(checksum_dword_addr_lo);
        checksum_array.append(checksum_dword_addr_hi >> 24);
        checksum_array.append(checksum_dword_addr_hi >> 16);
        checksum_array.append(checksum_dword_addr_hi >> 8);
        checksum_array.append(checksum_dword_addr_hi);
        checksum_array.append(checksum_check >> 24);
        checksum_array.append(checksum_check >> 16);
        checksum_array.append(checksum_check >> 8);
        checksum_array.append(checksum_check);

        checksum_block++;
    }

    if (!checksum_ok)
    {
        romData.replace(checksum_area_start, checksum_area_length, checksum_array);
        qDebug() << "Checksums corrected";
        if (!quiet)
            QMessageBox::information(nullptr, QObject::tr("Subaru Denso SH705x Checksum"), "Checksums corrected");
    }
    //else
    //    QMessageBox::information(nullptr, QObject::tr("Subaru Denso SH705x Checksum"), "Checksums OK");

    return romData;
}

/*
 * SH72531 (Denso CAN, 1.25 MB) ROMs carry two checksum tables:
 *   table A at 0x13F500 (17 entries): A0 = 0x8000-0x13F4FF, then sub-blocks inside A0
 *   table B at 0x13F5E8 (2 entries):  B0 = 0x8000-0x13F5E7, B1 = 0x13F600-0x13FEFF
 * B0 covers table A itself. An edit inside one of A's sub-blocks changes two of
 * table A's entries (A0 and the sub-block), so B0 no longer matches once table A
 * is corrected. Table B is corrected after table A for that reason.
 */
QByteArray ChecksumEcuSubaruDensoSH7xxx::calculate_checksum_sh72531(QByteArray romData)
{
    const uint32_t table_a = 0x13F500;
    const uint32_t table_b = 0x13F5E8;

    QByteArray corrected = calculate_checksum(romData, table_a, 17 * 12, 0, true);
    if (corrected.isEmpty())
        return corrected;   // all checksums disabled: already reported, as before

    if (sh72531_table_b_valid(corrected))
        corrected = calculate_checksum(corrected, table_b, 2 * 12, 0, true);
    else
        qDebug() << "SH72531 checksum table B not found at 0x13F5E8, only table A corrected";

    if (corrected != romData)
    {
        qDebug() << "Checksums corrected";
        QMessageBox::information(nullptr, QObject::tr("Subaru Denso SH705x Checksum"), "Checksums corrected");
    }

    return corrected;
}

// Table B is used only when both entries look like the layout above: B0 is a
// real range starting at or before table A and reaching past its end, and B1 is
// either a real range inside the ROM or empty.
bool ChecksumEcuSubaruDensoSH7xxx::sh72531_table_b_valid(const QByteArray &romData)
{
    const uint32_t table_a_end = 0x13F500 + 17 * 12;
    const uint32_t table_b = 0x13F5E8;
    const uint32_t rom_size = romData.size();

    if (rom_size < table_b + 2 * 12)
        return false;

    for (int i = 0; i < 2; i++)
    {
        uint32_t lo = 0, hi = 0;
        for (int j = 0; j < 4; j++)
        {
            lo = (lo << 8) + (uint8_t)romData.at(table_b + i * 12 + j);
            hi = (hi << 8) + (uint8_t)romData.at(table_b + i * 12 + 4 + j);
        }
        if (i == 0 && !(lo != 0 && lo <= 0x13F500 && hi >= table_a_end - 1 && hi < rom_size))
            return false;
        if (i == 1 && !((lo == 0 && hi == 0) || (lo < hi && hi < rom_size)))
            return false;
    }
    return true;
}

