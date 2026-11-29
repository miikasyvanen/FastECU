#ifndef CHECKSUM_TCU_SUBARU_DENSO_SH7054_H
#define CHECKSUM_TCU_SUBARU_DENSO_SH7054_H

#include <QDebug>
#include <QMessageBox>

/*
 * Denso SH7054F 4EAT TCUs (384 kB, sub_tcu_denso_sh7054_kline; 88D1DH04 / 88D1AH04 / 88D12WA0): the 16-bit big-endian words of
 * 0x0-0x1FFF, 0x3000-0x3073, 0x3080-0x2FFFF and 0x30000-0x5FFFF add up to 0x5AA5; balance word at 0x5FFF4. Read from the TCU's own
 * check routine (FastECU-RE RE_FINDINGS_92FE706100.md cont. 15; 88D1DH04 fn 0x80B0, pool 0x81B6).
 */
class ChecksumTcuSubaruDensoSH7054
{
public:
    ChecksumTcuSubaruDensoSH7054();
    ~ChecksumTcuSubaruDensoSH7054();

    static QByteArray calculate_checksum(QByteArray romData);

private:

};

#endif // CHECKSUM_TCU_SUBARU_DENSO_SH7054_H
