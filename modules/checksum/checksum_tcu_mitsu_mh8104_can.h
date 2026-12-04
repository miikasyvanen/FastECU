#ifndef CHECKSUM_TCU_MITSU_MH8104_CAN_H
#define CHECKSUM_TCU_MITSU_MH8104_CAN_H

#include <QDebug>
#include <QMessageBox>

class ChecksumTcuMitsuMH8104Can
{
public:
    ChecksumTcuMitsuMH8104Can();
    ~ChecksumTcuMitsuMH8104Can();

    static QByteArray calculate_checksum(QByteArray romData);
    // MH8111 (1.5 MB): the same kernel rule over 0x80000..0x17ffff, balance word 0x8000c
    static QByteArray calculate_checksum_mh8111(QByteArray romData);

private:

};

#endif // CHECKSUM_TCU_MITSU_MH8104_CAN_H
