#ifndef READ_PAGE_CHECK_H
#define READ_PAGE_CHECK_H

#include <functional>
#include <QByteArray>
#include <QElapsedTimer>
#include <QString>

/*
 * Checks of one page answer of a ROM read, shared by the flash modules' read loops:
 *
 *  - "response pending" (7F sid 78 after the 4-byte CAN id or the SSM / kernel header) is not the answer: the unit is still busy, so
 *    the next frame is waited for (past_pending);
 *  - the answer must be exactly as long as asked for (header + service byte + page + checksum byte, if any): a short or a long page
 *    used to be appended as it came, which shifts every byte after it in the image (page_length_error);
 *  - an SSM frame's last byte is the sum of the others (ssm_sum_ok).
 *
 * The same rules as FastECU-v2's read loops (core/ecu/canTransport.ts readPastPending, the exact length checks in each module).
 */
namespace ReadPageCheck
{
    // read: one frame, empty after the timeout (ms)
    inline QByteArray past_pending(std::function<QByteArray(int)> read, QByteArray frame, int timeout_ms, int pending_ms = 5000)
    {
        QElapsedTimer timer;
        timer.start();
        while (frame.length() > 6 && (uint8_t)frame.at(4) == 0x7F && (uint8_t)frame.at(6) == 0x78 && timer.elapsed() < pending_ms)
            frame = read(timeout_ms);
        return frame;
    }

    // empty when the frame is `expected_length` bytes long, else the error line (with the page address)
    inline QString page_length_error(const QByteArray &frame, int expected_length, uint32_t address)
    {
        if (frame.length() == expected_length)
            return QString();
        return QString("Reading 0x%1: the answer is %2 bytes, %3 were expected (a short or long page would shift the rest of the ROM)")
            .arg(address, 0, 16).arg(frame.length()).arg(expected_length);
    }

    inline bool ssm_sum_ok(const QByteArray &frame)
    {
        if (frame.length() < 5)
            return false;
        uint8_t sum = 0;
        for (int i = 0; i < frame.length() - 1; i++)
            sum += (uint8_t)frame.at(i);
        return sum == (uint8_t)frame.at(frame.length() - 1);
    }
}

#endif // READ_PAGE_CHECK_H
