#ifndef CHECKSUM_ECU_SUBARU_HITACHI_RH850_H
#define CHECKSUM_ECU_SUBARU_HITACHI_RH850_H

#include <QDebug>
#include <QMessageBox>

class ChecksumEcuSubaruHitachiRh850
{
public:
    ChecksumEcuSubaruHitachiRh850();
    ~ChecksumEcuSubaruHitachiRh850();

    static QByteArray calculate_checksum(QByteArray romData);

private:

};

#endif // CHECKSUM_ECU_SUBARU_HITACHI_RH850_H
