#ifndef CHECKSUM_ECU_SUBARU_DENSO_SH7XXX_H
#define CHECKSUM_ECU_SUBARU_DENSO_SH7XXX_H

#include <QDebug>
#include <QMessageBox>

class ChecksumEcuSubaruDensoSH7xxx
{
public:
    ChecksumEcuSubaruDensoSH7xxx();
    ~ChecksumEcuSubaruDensoSH7xxx();

    //Note that offset is added to all addresses
    //quiet: no "Checksums corrected" message (the caller reports the result)
    static QByteArray calculate_checksum(QByteArray romData, uint32_t checksum_area_start, uint32_t checksum_area_length, int32_t offset = 0, bool quiet = false);

    //SH72531: table A at 0x13F500, then table B at 0x13F5E8, which covers table A
    static QByteArray calculate_checksum_sh72531(QByteArray romData);

private:
    static bool sh72531_table_b_valid(const QByteArray &romData);

};

#endif // CHECKSUM_ECU_SUBARU_DENSO_SH7XXX_H
