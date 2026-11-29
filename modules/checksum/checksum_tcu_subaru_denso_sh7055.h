#ifndef CHECKSUM_TCU_SUBARU_DENSO_SH7055_H
#define CHECKSUM_TCU_SUBARU_DENSO_SH7055_H

#include <QDebug>
#include <QMessageBox>

class ChecksumTcuSubaruDensoSH7055
{
public:
    ChecksumTcuSubaruDensoSH7055();
    ~ChecksumTcuSubaruDensoSH7055();

    // kline = true for the K-line 4EAT TCUs (sub_tcu_denso_sh7055_kline): their own check table counts 0x8176 words from 0x6F814 instead of the
    // CAN TCUs' 0x8174 (FastECU-RE RE_FINDINGS_92FE706100.md cont. 15)
    static QByteArray calculate_checksum(QByteArray romData, bool kline = false);

private:

};

#endif // CHECKSUM_TCU_SUBARU_DENSO_SH7055_H
