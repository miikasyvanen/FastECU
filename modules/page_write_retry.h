#ifndef PAGE_WRITE_RETRY_H
#define PAGE_WRITE_RETRY_H

#include <functional>
#include <cstdint>
#include <QByteArray>
#include <QElapsedTimer>
#include <QString>

/*
 * One page (block) of a ROM write through an ECU's / TCU's own on-board kernel (B6 addr data on CAN,
 * 36 addr data on K-line), sent until the kernel acknowledges it:
 *
 *  - "response pending" (7F <sid> 78) is not an answer: the kernel is still programming, so the next frame
 *    is waited for (up to pending_ms in all for one try);
 *  - the positive answer (sid + 0x40) ends the page;
 *  - silence, a refusal or any other answer is a failed try: the line is drained (a late answer must not be
 *    taken for the next page's) and the same page is sent again; after `attempts` (3) failed tries in a row
 *    the write stops.
 *
 * Sending a page again writes the same bytes to the same address, which leaves flash bits as they are if the
 * first try did program it and only its answer was lost.
 *
 * The same rule as FastECU-v2 core/ecu/pageWriteRetry.ts.
 */
namespace PageWriteRetry
{
    struct Options
    {
        uint8_t sid = 0xB6;
        uint32_t address = 0;
        int answer_ms = 2000;
        int pending_ms = 5000;
        int attempts = 3;
        // where the service byte sits in an answer (4: the CAN id on ISO15765, the SSM header on K-line)
        int service_offset = 4;
        QString unit = "ECU";
        // frames for which this is true are not this unit's answer (e.g. another CAN id) and are skipped
        std::function<bool(const QByteArray &)> ignore = nullptr;
        // Optional checked-send result. Abort immediately on a refused or
        // uncertain send instead of retransmitting it automatically.
        std::function<bool()> sendFailed = nullptr;
        std::function<bool()> receiveFailed = nullptr;
    };

    inline QString hex_bytes(const QByteArray &data)
    {
        QString out;
        for (int i = 0; i < data.length(); i++)
            out += QString("%1 ").arg((uint8_t)data.at(i), 2, 16, QLatin1Char('0'));
        return out.trimmed();
    }

    /*
     * send: sends the page request (the whole frame); read: one answer frame, empty after the timeout (ms);
     * on_retry: gets a line for the log before each new try.
     *
     * @return an empty string when the page was acknowledged, else the error message (the write must stop)
     */
    inline QString write_page(std::function<void()> send, std::function<QByteArray(int)> read, const Options &o, std::function<void(const QString &)> on_retry)
    {
        const int at = o.service_offset;
        const QString where = "0x" + QString("%1").arg(o.address, 0, 16);
        QString reason;
        if (o.receiveFailed)
        {
            for (int attempt = 1; attempt <= o.attempts; ++attempt)
            {
                if (attempt > 1)
                {
                    if (on_retry) on_retry("Writing " + where + ": " + reason + "; retrying same page.");
                    for (int i = 0; i < 16; ++i)
                    {
                        const QByteArray stale = read(50);
                        if (o.receiveFailed()) return "Writing " + where + ": Receive/transport error during drain; write stopped.";
                        if (stale.isEmpty()) break;
                    }
                }
                reason = QString();
                send();
                if (o.sendFailed && o.sendFailed())
                    return "Writing " + where + ": transport did not confirm the send; write stopped.";
                QElapsedTimer timer;
                timer.start();
                int64_t deadline = o.answer_ms;
                bool pending = false;
                for (;;)
                {
                    const auto remaining = deadline - timer.elapsed();
                    if (remaining <= 0) break;
                    const QByteArray frame = read(static_cast<int>(remaining < o.answer_ms ? remaining : o.answer_ms));
                    if (o.receiveFailed()) return "Writing " + where + ": Receive/transport error; write stopped.";
                    if (frame.isEmpty())
                    {
                        if (pending) continue;
                        break;
                    }
                    if (o.ignore && o.ignore(frame)) continue;
                    if (frame.length() > at + 2 && uint8_t(frame.at(at)) == 0x7F &&
                        uint8_t(frame.at(at + 1)) == o.sid && uint8_t(frame.at(at + 2)) == 0x78)
                    {
                        if (!pending) { pending = true; deadline = timer.elapsed() + o.pending_ms; }
                        continue;
                    }
                    if (frame.length() > at && uint8_t(frame.at(at)) == uint8_t(o.sid + 0x40))
                        return QString();
                    if (frame.length() > at + 2 && uint8_t(frame.at(at)) == 0x7F && uint8_t(frame.at(at + 1)) == o.sid)
                    {
                        reason = "negative ECU response: " + hex_bytes(frame.mid(at, 3));
                        // A matching final NRC resolves the pending request.
                        pending = false;
                        break;
                    }
                    // An unrelated/malformed response does not resolve a pending write.
                    if (pending) return "Writing " + where + ": invalid response while pending; write stopped.";
                    reason = "invalid ECU response: " + hex_bytes(frame.mid(at));
                    break;
                }
                if (pending) return "Writing " + where + ": Response Pending deadline expired; write stopped without replay.";
                if (reason.isEmpty()) reason = "no ECU response (timeout)";
            }
            return "Writing " + where + " failed " + QString::number(o.attempts) + " times (" + reason + "). Write stopped.";
        }
        for (int attempt = 1; attempt <= o.attempts; attempt++)
        {
            if (attempt > 1)
            {
                if (on_retry)
                    on_retry("Writing " + where + ": " + reason + "; sending the page again (try " + QString::number(attempt) + " of " + QString::number(o.attempts) + ")");
                for (int i = 0; i < 16; i++)
                    if (read(50).isEmpty())
                        break;
            }
            send();
            if (o.sendFailed && o.sendFailed())
                return "Writing " + where + ": transport did not confirm the send; write stopped.";
            QElapsedTimer pending;
            pending.start();
            auto next = [&]() -> QByteArray {
                QByteArray frame = read(o.answer_ms);
                while (!frame.isEmpty() && o.ignore && o.ignore(frame) && pending.elapsed() < o.pending_ms)
                    frame = read(o.answer_ms);
                // The last foreign frame at the deadline is still foreign.
                if (!frame.isEmpty() && o.ignore && o.ignore(frame))
                    return QByteArray();
                return frame;
            };
            QByteArray reply = next();
            while (reply.length() > at + 2 && (uint8_t)reply.at(at) == 0x7F && (uint8_t)reply.at(at + 1) == o.sid && (uint8_t)reply.at(at + 2) == 0x78 && pending.elapsed() < o.pending_ms)
                reply = next();
            if (reply.length() > at && (uint8_t)reply.at(at) == (uint8_t)(o.sid + 0x40))
                return QString();
            if (reply.length() <= at)
                reason = "no answer from the " + o.unit;
            else if ((uint8_t)reply.at(at) == 0x7F && reply.length() > at + 2 && (uint8_t)reply.at(at + 2) == 0x78)
                reason = "the " + o.unit + " stayed busy (response pending) too long";
            else if ((uint8_t)reply.at(at) == 0x7F)
                reason = "refused by the " + o.unit + ": " + hex_bytes(reply.mid(at, 3));
            else
                reason = "wrong answer from the " + o.unit + ": " + hex_bytes(reply.mid(at));
        }
        return "Writing " + where + " failed " + QString::number(o.attempts) + " times in a row (" + reason + "). The write stopped.";
    }
}

#endif // PAGE_WRITE_RETRY_H
