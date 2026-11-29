#include "checksum_tcu_subaru_denso_sh7054.h"

ChecksumTcuSubaruDensoSH7054::ChecksumTcuSubaruDensoSH7054()
{

}

ChecksumTcuSubaruDensoSH7054::~ChecksumTcuSubaruDensoSH7054()
{

}

QByteArray ChecksumTcuSubaruDensoSH7054::calculate_checksum(QByteArray romData)
{
    /*******************
     *
     * Checksum is calculated by adding 16bit values from each area (start address, 16bit word count),
     * as the TCU's own check routine does; the sum must be 0x5aa5.
     *
     ******************/

    const unsigned int checksum_areas[][2] = { { 0x00000, 0x01000 },
                                               { 0x03000, 0x0003a },
                                               { 0x03080, 0x167c0 },
                                               { 0x30000, 0x18000 } };
    const uint32_t balance_value_array_start = 0x5fff4;
    QString msg;
    uint16_t checksum = 0;

    if (romData.length() != 0x60000)
    {
        qDebug() << "Subaru Denso SH7054 TCU checksum: ROM is not 384 kB, not corrected";
        return romData;
    }

    for (unsigned int i = 0; i < sizeof(checksum_areas) / sizeof(checksum_areas[0]); i++)
    {
        unsigned int area_start = checksum_areas[i][0];
        unsigned int area_end = area_start + 2 * checksum_areas[i][1];

        msg.clear();
        msg.append(QString("%1: ").arg(i,2,10,QLatin1Char('0')).toUtf8());
        msg.append(QString("Read from 0x%1 to 0x%2").arg(area_start,8,16,QLatin1Char('0')).arg(area_end,8,16,QLatin1Char('0')).toUtf8());
        qDebug() << msg;

        for (unsigned int j = area_start; j < area_end; j += 2)
        {
            checksum += ((uint8_t)romData.at(j) << 8) + ((uint8_t)romData.at(j + 1));
        }
    }

    msg.clear();
    msg.append(QString("0x%1").arg(checksum,4,16,QLatin1Char('0')).toUtf8());
    qDebug() << "Checksum =" << msg;

    if (checksum != 0x5aa5)
    {
        qDebug() << "Checksum mismatch!";

        QByteArray balance_value_array;
        uint16_t balance_value = ((uint8_t)romData.at(balance_value_array_start) << 8) + ((uint8_t)romData.at(balance_value_array_start + 1));

        msg.clear();
        msg.append(QString("Balance value before: 0x%1").arg(balance_value,4,16,QLatin1Char('0')).toUtf8());
        qDebug() << msg;

        balance_value += 0x5aa5 - checksum;

        msg.clear();
        msg.append(QString("Balance value after: 0x%1").arg(balance_value,4,16,QLatin1Char('0')).toUtf8());
        qDebug() << msg;

        balance_value_array.append((uint8_t)((balance_value >> 8) & 0xff));
        balance_value_array.append((uint8_t)(balance_value & 0xff));
        romData.replace(balance_value_array_start, balance_value_array.length(), balance_value_array);

        qDebug() << "Checksums corrected";
        QMessageBox::information(nullptr, QObject::tr("Subaru Denso SH7054 TCU Checksum"), "Checksums corrected");
    }

    return romData;
}
