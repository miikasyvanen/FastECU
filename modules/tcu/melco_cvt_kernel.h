#ifndef MELCO_CVT_KERNEL_H
#define MELCO_CVT_KERNEL_H

#include <QByteArray>
#include <QElapsedTimer>
#include <QString>
#include <functional>
#include <initializer_list>

#include "serial_port_actions.h"
#include "../page_write_retry.h"

/*
 * The conversation with the on-board kernel of the Mitsubishi Electric (Melco) CVT TCUs on CAN: the MH8104 (M32R, 512 kB,
 * sub_tcu_cvt_mitsu_mh8104_can) and the MH8111 (PowerPC VLE / MPC56xx, 1.5 MB, sub_tcu_cvt_mitsu_mh8111_can). ISO15765 500 kbit/s, 0x7E1 -> 0x7E9.
 * The two kernels are the same program; only the flash range differs. Everything here was read from the TCUs' own code (FastECU-RE
 * RE_FINDINGS_B2B3E16000.md 2026-12-04 cont. 1 for the MH8104, RE_FINDINGS_CAD9006000.md 2026-12-04 cont. 2 for the MH8111), and is the same flow as
 * FastECU-v2's core/ecu/melcoCvtKernel.ts:
 *
 *  - The kernel serves 31 / 34 / 35 / 37 / B6 / B7 only, and only [flash_start, rom_size); the boot block below is never read, written or erased.
 *    Any other service gets no answer.
 *  - 34 04 33 addr3 len3 (write window) / 35 (read window, must equal the last 34): a start below flash_start is moved up to it. In the application
 *    34 is refused (7F 34 22), so 74 20 01 04 means "the kernel runs".
 *  - B6 addr3 data (1..0x100 bytes) / B7 addr3 (0x100 back), encrypted per 4 bytes: both set the transfer progress to (address - window start) + 0x100,
 *    and 37 answers 77 only when that equals the window length, then clears the window. So pages are 0x100 bytes - the old 0x80-byte pieces left the
 *    progress 0x80 past the end and 37 was refused after every complete write (it used to be ignored) - and a 37 sent again after a lost 77 is refused.
 *  - 31 01 02 01 xx xx xx xx: erase; 7F 31 78 each time its time budget (about 2.5 s) runs out, then 71 01 02 01. Every SECOND erase request in one
 *    kernel session is answered positive WITHOUT erasing (a flag set by a real erase, cleared by the skipped one), so the erase is checked by reading
 *    pages back.
 *  - 31 01 02 02 01: BE32 sum of [flash_start, rom_size) minus the u16 at 0x3FFCE and the five u32 at 0x3FFD0..0x3FFE3, + 0xFFFF - 5, must be
 *    0x5AA55AA5 -> 71 01 02 02, else 7F 31 22.
 *  - Startup runs the application only with 5A A5 at flash_start and A5 5A at rom_size - 2; otherwise the boot code starts the kernel already unlocked,
 *    so an erased or half-written TCU can always be written again.
 *  - Application: 10 43, 27 01 / 27 02 (a wrong key: 7F 27 35 and a delay during which 27 01 gets 7F 27 37), 10 42, then it calls the kernel.
 *
 * Header only (no FastECU.pro change); C++11.
 */
class MelcoCvtKernel
{
public:
    struct Layout
    {
        const char *name;
        uint32_t rom_size;
        uint32_t flash_start;
    };
    static Layout mh8104() { Layout l = { "MH8104", 0x80000, 0x8000 }; return l; }
    static Layout mh8111() { Layout l = { "MH8111", 0x180000, 0x80000 }; return l; }

    struct Hooks
    {
        std::function<void(const QString &)> info;
        std::function<void(const QString &)> warning;
        std::function<void(const QString &)> error;
        std::function<void(const QString &)> debug;
        std::function<void(int)> progress;
        std::function<void(int)> delay;
        std::function<bool()> killed;
    };

    enum { OK = 0, FAIL = 1 };
    static const uint32_t CHECKSUM_TARGET = 0x5aa55aa5;

    MelcoCvtKernel(SerialPortActions *serial, const Layout &layout, const Hooks &hooks) : serial(serial), layout(layout), hooks(hooks) {}

    QString tcu_id;
    QString cal_id;
    bool kernel_was_running = false;

    // ---- crypto (seed key: the inverse of the application's seed transform; payload: what the kernel's B6 decode / B7 encode expect) ------------

    static uint32_t feistel(uint32_t value, const uint16_t *keys, int count, bool reverse)
    {
        static const uint8_t index_transform[32] = {
            0x5, 0x6, 0x7, 0x1, 0x9, 0xc, 0xd, 0x8, 0xa, 0xd, 0x2, 0xb, 0xf, 0x4, 0x0, 0x3,
            0xb, 0x4, 0x6, 0x0, 0xf, 0x2, 0xd, 0x9, 0x5, 0xc, 0x1, 0xa, 0x3, 0xd, 0xe, 0x8 };
        uint32_t v = value;
        for (int r = 0; r < count; r++)
        {
            uint16_t key = keys[reverse ? count - 1 - r : r];
            uint16_t low = v & 0xffff;
            uint16_t high = (v >> 16) & 0xffff;
            uint32_t index = (uint16_t)(low ^ key);
            index = index + (index << 16);
            uint16_t ek = 0;
            for (int n = 0; n < 4; n++)
                ek = (uint16_t)(ek + (index_transform[(index >> (n * 4)) & 0x1f] << (n * 4)));
            ek = (uint16_t)((ek >> 3) + (ek << 13));
            v = (uint32_t)(uint16_t)(ek ^ high) + ((uint32_t)low << 16);
        }
        return ((v >> 16) & 0xffff) + (v << 16);
    }

    static QByteArray seed_key(const QByteArray &seed)
    {
        static const uint16_t table[16] = { 0x9e99, 0x685c, 0x874d, 0xf11e, 0x27d4, 0xa967, 0xb63b, 0x7a37,
                                            0xe23b, 0xa8d0, 0x9b82, 0xac43, 0xe874, 0x7fc5, 0x7141, 0x8b44 };
        uint32_t k = feistel(be32(seed, 0), table, 16, true);
        QByteArray out;
        append32(out, k);
        return out;
    }

    static QByteArray transform(const QByteArray &data, bool decrypt)
    {
        static const uint16_t keys[4] = { 0x7bf2, 0xa8b4, 0x4492, 0x6587 };
        QByteArray out;
        out.reserve(data.length());
        for (int o = 0; o + 4 <= data.length(); o += 4)
            append32(out, feistel(be32(data, o), keys, 4, decrypt));
        return out;
    }
    static QByteArray encrypt(const QByteArray &data) { return transform(data, false); }
    static QByteArray decrypt(const QByteArray &data) { return transform(data, true); }

    // ---- the kernel's checksum -----------------------------------------------------------------------------------------------------------------

    static uint32_t kernel_sum(const QByteArray &rom, const Layout &l)
    {
        uint32_t sum = 0;
        for (uint32_t i = l.flash_start; i + 3 < l.rom_size; i += 4)
            sum += be32(rom, i);
        sum -= ((uint8_t)rom.at(0x3ffce) << 8) | (uint8_t)rom.at(0x3ffcf);
        for (int j = 0x3ffd0; j < 0x3ffe4; j += 4)
            sum -= be32(rom, j);
        return sum + 0xffff - 5;
    }

    static bool has_markers(const QByteArray &rom, const Layout &l)
    {
        return (uint8_t)rom.at(l.flash_start) == 0x5a && (uint8_t)rom.at(l.flash_start + 1) == 0xa5
            && (uint8_t)rom.at(l.rom_size - 2) == 0xa5 && (uint8_t)rom.at(l.rom_size - 1) == 0x5a;
    }

    // ---- connect -------------------------------------------------------------------------------------------------------------------------------

    /* Brings the kernel up (or finds it running) and identifies the TCU. A refused session, seed or key is fatal; the identification reads are logged. */
    int connect()
    {
        if (!serial->is_serial_port_open())
            return fail("Serial port is not open.");

        info("Checking if kernel is already running...");
        QByteArray probe = request(window_request(0x34));
        debug("Response: " + hex(probe));
        if (is_window_set(probe))
        {
            info("Kernel already running");
            kernel_was_running = true;
            return OK;
        }
        drain();

        info("Requesting TCU ID");
        QByteArray r = request(bytes({ 0xAA }));
        if (r.length() >= 13 && (uint8_t)r.at(4) == 0xEA)
        {
            for (int i = 8; i < 13; i++)
                tcu_id.append(QString("%1").arg((uint8_t)r.at(i), 2, 16, QLatin1Char('0')).toUpper());
            info("TCU ID: " + tcu_id);
        }
        else
            warning(r.length() > 4 ? "Wrong response from TCU to the TCU ID request: " + payload_hex(r) : QString("No response from TCU to the TCU ID request"));

        info("Requesting CAL ID");
        r = request(bytes({ 0x09, 0x04 }));
        if (r.length() > 7 && (uint8_t)r.at(4) == 0x49 && (uint8_t)r.at(5) == 0x04)
        {
            cal_id = QString::fromLatin1(r.mid(7)).remove(QChar('\0'));
            info("CAL ID: " + cal_id);
        }
        else
            warning(r.length() > 4 ? "Wrong response from TCU to the CAL ID request: " + payload_hex(r) : QString("No response from TCU to the CAL ID request"));

        info("Initializing bootloader...");
        r = request(bytes({ 0x10, 0x43 }));
        if (r.length() < 6 || (uint8_t)r.at(4) != 0x50 || (uint8_t)r.at(5) != 0x43)
            return fail(answer_error(r, "the session request"));

        info("Requesting seed");
        for (int attempt = 1; attempt <= 3; attempt++)
        {
            r = request(bytes({ 0x27, 0x01 }));
            if (!is_negative(r, 0x27, 0x37))
                break;
            // A wrong key (this or an earlier session) started the application's delay: 27 01 is refused until it runs out.
            info("The TCU asks to wait before the next security access (an earlier key was wrong); waiting...");
            wait(11000);
            if (killed())
                return fail("Operation cancelled");
        }
        if (r.length() < 10 || (uint8_t)r.at(4) != 0x67 || (uint8_t)r.at(5) != 0x01)
            return fail(answer_error(r, "the seed request"));
        QByteArray key = seed_key(r.mid(6, 4));
        info("Sending seed key " + hex(key));
        QByteArray key_request = bytes({ 0x27, 0x02 });
        key_request.append(key);
        r = request(key_request);
        if (is_negative(r, 0x27, 0x35))
            return fail("The TCU refused the security key (7f 27 35). Switch the ignition off and on, wait 15 s and connect again.");
        if (r.length() < 6 || (uint8_t)r.at(4) != 0x67 || (uint8_t)r.at(5) != 0x02)
            return fail(answer_error(r, "the seed key"));
        info("Seed key ok");

        info("Jumping to onboard kernel...");
        r = request(bytes({ 0x10, 0x42 }));
        // The application answers 50 42 and then calls the kernel; the window request below is what proves the kernel runs.
        if (r.length() < 6 || (uint8_t)r.at(4) != 0x50 || (uint8_t)r.at(5) != 0x42)
            warning("Unexpected response to the kernel jump: " + (r.length() > 4 ? payload_hex(r) : QString("none")));

        info("Checking if jump successful and kernel alive...");
        QByteArray alive;
        for (int attempt = 1; attempt <= 5; attempt++)
        {
            if (attempt > 1)
            {
                wait(500);
                drain();
            }
            alive = request(window_request(0x34));
            if (is_window_set(alive))
            {
                info("Kernel verified to be running");
                return OK;
            }
        }
        // Nothing is erased without a kernel that answers.
        return fail("Kernel not verified to be running" + (alive.length() > 4 ? ": " + payload_hex(alive) : QString(" (no answer)")));
    }

    // ---- read ----------------------------------------------------------------------------------------------------------------------------------

    /*
     * Reads [flash_start, rom_size) (B7, encrypted) into an image of rom_size with 0xFF below flash_start. Then asks the kernel to check its flash and
     * checks the image by the same rule: a valid TCU flash with an invalid image fails the read on the MH8104 (whose checked words are all read).
     */
    int read(QByteArray *rom)
    {
        const uint32_t span = layout.rom_size - layout.flash_start;
        info(QString("Setting the read window 0x%1..0x%2...").arg(layout.flash_start, 0, 16).arg(layout.rom_size, 0, 16));
        // 35 must repeat the last 34 exactly: send both.
        if (set_window(0x34) != OK || set_window(0x35) != OK)
            return FAIL;

        info("Start reading ROM, please wait...");
        QByteArray image(layout.rom_size, (char)0xff);
        for (uint32_t address = layout.flash_start; address < layout.rom_size; address += PAGE)
        {
            if (killed())
                return fail("Operation cancelled");
            QByteArray page;
            if (read_page(address, &page) != OK)
                return FAIL;
            image.replace(address, PAGE, decrypt(page));
            if (((address - layout.flash_start) / PAGE) % 64 == 0)
            {
                debug(QString("Kernel read addr: 0x%1 length: 0x100").arg(address, 8, 16, QLatin1Char('0')));
                progress((int)((uint64_t)(address - layout.flash_start) * 100 / span));
            }
        }
        progress(100);
        info("ROM read complete");

        // 37 closes the transfer; the kernel checks its write window first, which the 34 above opened, so a refusal here means nothing for the read.
        QByteArray stop = request(bytes({ 0x37 }));
        debug("37: " + (stop.length() > 4 ? payload_hex(stop) : QString("no answer")));

        int tcu_valid = kernel_checksum_ok();
        bool image_valid = kernel_sum(image, layout) == CHECKSUM_TARGET;
        bool id_area_read = layout.flash_start <= 0x3ffce;
        if (tcu_valid == 1 && image_valid)
            info("Checksum ok: the image passes the TCU's own check, as does the TCU's flash");
        else if (tcu_valid == 1 && id_area_read)
            return fail("The image read does not pass the checksum the TCU's flash passes: the read is wrong. Read again.");
        else if (tcu_valid == 1)
            warning("The image does not pass the TCU's checksum although the TCU's flash does: the boot block words at 0x3FFCE..0x3FFE3 (not readable) "
                    "are not 0xFF on this TCU, or the read is wrong.");
        else if (tcu_valid == 0)
            warning(QString("The TCU's flash does not pass its own checksum: it holds a damaged or half-written ROM") + (has_markers(image, layout) ? "." : " (and the TCU will stay in the kernel)."));
        else
            warning("The TCU did not answer its checksum check; the image is not verified.");
        *rom = image;
        return OK;
    }

    // ---- write ---------------------------------------------------------------------------------------------------------------------------------

    /*
     * Writes [flash_start, rom_size) of the image. Before anything is erased the image must carry the markers and pass the kernel's checksum. Then:
     * erase (checked to have happened), window, 0x100-byte B6 pages (each acknowledged or sent again; three failures in a row stop), 37, and the
     * kernel's checksum, which decides.
     */
    int write(const QByteArray &rom)
    {
        if ((uint32_t)rom.length() != layout.rom_size)
            return fail(QString("The ROM is %1 bytes, expected exactly %2.").arg(rom.length()).arg(layout.rom_size));
        if (!has_markers(rom, layout))
            return fail(QString("The ROM has no 5A A5 at 0x%1 and A5 5A at 0x%2: the TCU would not start it. Nothing was written.")
                            .arg(layout.flash_start, 0, 16).arg(layout.rom_size - 2, 0, 16));
        uint32_t sum = kernel_sum(rom, layout);
        if (sum != CHECKSUM_TARGET)
            return fail(QString("The ROM does not pass the TCU's checksum (0x%1, needs 0x5aa55aa5): correct the checksum first. Nothing was written.")
                            .arg(sum, 8, 16, QLatin1Char('0')));
        const QByteArray payload = encrypt(rom);
        const uint32_t span = layout.rom_size - layout.flash_start;

        info("--- Erasing TCU flash memory ---");
        if (erase() != OK)
            return FAIL;
        // Every second erase request in one kernel session is answered without erasing: a page that is not blank means this was one of them.
        bool blank = false;
        if (set_window(0x34) != OK || sample_is_blank(&blank) != OK)
            return FAIL;
        if (!blank)
        {
            warning("The TCU answered the erase without erasing (an earlier write in this kernel session); erasing again...");
            if (erase() != OK || set_window(0x34) != OK || sample_is_blank(&blank) != OK)
                return FAIL;
            if (!blank)
                return fail("The flash is not blank after two erases. Nothing was written; switch the ignition off and on and try again.");
        }
        info("Flash is blank. Starting flash write, do not power off!");

        info(QString("Flash block addr: 0x%1 len: 0x%2").arg(layout.flash_start, 8, 16, QLatin1Char('0')).arg(span, 8, 16, QLatin1Char('0')));
        if (set_window(0x34) != OK)
            return FAIL;
        const uint32_t pages = span / PAGE;
        // No cancel here: writes have no Stop (a write stopped midway leaves the flash half-written).
        for (uint32_t n = 0; n < pages; n++)
        {
            const uint32_t address = layout.flash_start + n * PAGE;
            QByteArray frame = bytes({ 0xB6, (int)((address >> 16) & 0xff), (int)((address >> 8) & 0xff), (int)(address & 0xff) });
            frame.append(payload.mid(address, PAGE));
            PageWriteRetry::Options o;
            o.sid = 0xB6;
            o.address = address;
            o.answer_ms = T_ANSWER;
            o.unit = "TCU";
            QString err = PageWriteRetry::write_page(
                [&]() { send(frame); },
                [&](int ms) { return serial->read_serial_data((uint16_t)ms); },
                o, [&](const QString &line) { warning(line); });
            if (!err.isEmpty())
                return fail(err + " Do not switch the ignition off: connect again and write again.");
            if (n % 64 == 0)
            {
                debug(QString("Kernel write addr: 0x%1 length: 0x100").arg(address, 8, 16, QLatin1Char('0')));
                progress((int)((uint64_t)n * 100 / pages));
            }
        }
        progress(100);

        info("Closing out Flashing of this block...");
        bool closed = false;
        bool unanswered = false;
        for (int attempt = 1; attempt <= ATTEMPTS && !closed; attempt++)
        {
            if (attempt > 1)
                drain();
            QByteArray r = request(bytes({ 0x37 }));
            if (r.length() > 4 && (uint8_t)r.at(4) == 0x77)
                closed = true;
            else if (r.isEmpty())
                unanswered = true;
            else if (is_negative(r, 0x37, -1) && unanswered)
                closed = true; // 37 clears the window it closes: refused after an unanswered try means that try closed it
            else
                break;
        }
        // 37 only ends the kernel's bookkeeping; the checksum below is what decides.
        if (!closed)
            warning("The TCU did not confirm the end of the transfer; checking the flash anyway");

        info("Verifying checksum...");
        int ok = kernel_checksum_ok();
        if (ok == 0)
            return fail("The TCU reports a checksum error on the written flash. Do not switch the ignition off: connect again and write again.");
        if (ok < 0)
            return fail("The TCU did not answer the checksum check. Do not switch the ignition off: connect again and read or write again.");
        info("Checksum verified by the TCU. Switch the ignition off for 10 s to start the new ROM.");
        return OK;
    }

private:
    SerialPortActions *serial;
    Layout layout;
    Hooks hooks;

    static const uint32_t PAGE = 0x100;
    static const int T_ANSWER = 2000;
    static const int T_PAGE = 1000;
    static const int ERASE_FRAME_MS = 10000;
    static const int ERASE_MAX_MS = 180000;
    static const int ATTEMPTS = 3;

    static uint32_t be32(const QByteArray &d, int o)
    {
        return ((uint32_t)(uint8_t)d.at(o) << 24) | ((uint32_t)(uint8_t)d.at(o + 1) << 16) | ((uint32_t)(uint8_t)d.at(o + 2) << 8) | (uint8_t)d.at(o + 3);
    }
    static void append32(QByteArray &out, uint32_t v)
    {
        out.append((char)((v >> 24) & 0xff));
        out.append((char)((v >> 16) & 0xff));
        out.append((char)((v >> 8) & 0xff));
        out.append((char)(v & 0xff));
    }
    static QByteArray bytes(std::initializer_list<int> list)
    {
        QByteArray out;
        for (int b : list)
            out.append((char)(b & 0xff));
        return out;
    }
    static QString hex(const QByteArray &d)
    {
        QString s;
        for (int i = 0; i < d.length(); i++)
            s += QString("%1%2").arg(i ? " " : "").arg((uint8_t)d.at(i), 2, 16, QLatin1Char('0'));
        return s;
    }
    static QString payload_hex(const QByteArray &r) { return hex(r.mid(4)); }
    static bool is_negative(const QByteArray &r, int sid, int code)
    {
        return r.length() > 6 && (uint8_t)r.at(4) == 0x7f && (uint8_t)r.at(5) == sid && (code < 0 || (uint8_t)r.at(6) == code);
    }
    static QString answer_error(const QByteArray &r, const QString &step)
    {
        return r.length() > 4 ? "Wrong response from TCU to " + step + ": " + payload_hex(r) : "No valid response from TCU to " + step;
    }

    void info(const QString &s) { if (hooks.info) hooks.info(s); }
    void warning(const QString &s) { if (hooks.warning) hooks.warning(s); }
    void debug(const QString &s) { if (hooks.debug) hooks.debug(s); }
    void progress(int p) { if (hooks.progress) hooks.progress(p); }
    void wait(int ms) { if (hooks.delay) hooks.delay(ms); }
    bool killed() { return hooks.killed && hooks.killed(); }
    int fail(const QString &s)
    {
        if (hooks.error)
            hooks.error(s);
        return FAIL;
    }

    QByteArray window_request(int sid) const
    {
        const uint32_t span = layout.rom_size - layout.flash_start;
        return bytes({ sid, 0x04, 0x33, (int)((layout.flash_start >> 16) & 0xff), (int)((layout.flash_start >> 8) & 0xff), (int)(layout.flash_start & 0xff),
                       (int)((span >> 16) & 0xff), (int)((span >> 8) & 0xff), (int)(span & 0xff) });
    }
    static bool is_window_set(const QByteArray &r)
    {
        return r.length() > 7 && (uint8_t)r.at(4) == 0x74 && (uint8_t)r.at(5) == 0x20 && (uint8_t)r.at(6) == 0x01 && (uint8_t)r.at(7) == 0x04;
    }
    static bool is_read_window_set(const QByteArray &r)
    {
        return r.length() > 7 && (uint8_t)r.at(4) == 0x75 && (uint8_t)r.at(5) == 0x20 && (uint8_t)r.at(6) == 0x01 && (uint8_t)r.at(7) == 0x01;
    }

    void send(const QByteArray &payload)
    {
        QByteArray out = bytes({ 0x00, 0x00, 0x07, 0xE1 });
        out.append(payload);
        serial->write_serial_data_echo_check(out);
    }

    /* One request and its answer. The J2534 read already waits past "response pending" (5 s per frame, 10 s in all); this goes on past it if needed. */
    QByteArray request(const QByteArray &payload, int timeout_ms = T_ANSWER)
    {
        send(payload);
        wait(20);
        QByteArray r = serial->read_serial_data((uint16_t)timeout_ms);
        QElapsedTimer timer;
        timer.start();
        while (is_negative(r, (uint8_t)payload.at(0), 0x78) && timer.elapsed() < 10000)
            r = serial->read_serial_data(5000);
        return r;
    }

    /* Drops what is still on the line (a late answer must not be taken for the next request's). */
    void drain()
    {
        for (int i = 0; i < 16; i++)
            if (serial->read_serial_data(50).isEmpty())
                return;
    }

    int set_window(int sid)
    {
        QByteArray last;
        for (int attempt = 1; attempt <= ATTEMPTS; attempt++)
        {
            if (attempt > 1)
                drain();
            last = request(window_request(sid));
            if (sid == 0x34 ? is_window_set(last) : is_read_window_set(last))
                return OK;
        }
        return fail(QString("The TCU did not accept the %1 0x%2..0x%3%4").arg(sid == 0x34 ? "transfer window" : "read window")
                        .arg(layout.flash_start, 0, 16).arg(layout.rom_size, 0, 16).arg(last.length() > 4 ? ": " + payload_hex(last) : QString(" (no answer)")));
    }

    int read_page(uint32_t address, QByteArray *page)
    {
        QString reason;
        for (int attempt = 1; attempt <= ATTEMPTS; attempt++)
        {
            if (attempt > 1)
                drain();
            QByteArray r = request(bytes({ 0xB7, (int)((address >> 16) & 0xff), (int)((address >> 8) & 0xff), (int)(address & 0xff) }), T_PAGE);
            if (r.length() == (int)(5 + PAGE) && (uint8_t)r.at(4) == 0xF7)
            {
                *page = r.mid(5);
                return OK;
            }
            // The kernel refuses a page only when its read window is gone (the TCU restarted) or the address is outside it: asking again does not help.
            if (is_negative(r, 0xB7, -1))
                return fail(QString("Reading 0x%1: the TCU refused the page: %2").arg(address, 0, 16).arg(payload_hex(r)));
            reason = r.isEmpty() ? QString("no answer") : QString("bad answer (%1 bytes)").arg(r.length() - 4);
            debug(QString("Page 0x%1: %2 (attempt %3)").arg(address, 0, 16).arg(reason).arg(attempt));
        }
        return fail(QString("Reading 0x%1: %2 from TCU after %3 tries").arg(address, 0, 16).arg(reason).arg(ATTEMPTS));
    }

    /* 31 01 02 02 01: 1 = the TCU's flash passes the kernel's checksum, 0 = it does not, -1 = no clear answer. */
    int kernel_checksum_ok()
    {
        for (int attempt = 1; attempt <= ATTEMPTS; attempt++)
        {
            if (attempt > 1)
                drain();
            QByteArray r = request(bytes({ 0x31, 0x01, 0x02, 0x02, 0x01 }), 5000);
            if (r.length() > 7 && (uint8_t)r.at(4) == 0x71 && (uint8_t)r.at(5) == 0x01 && (uint8_t)r.at(6) == 0x02 && (uint8_t)r.at(7) == 0x02)
                return 1;
            if (is_negative(r, 0x31, 0x22))
                return 0;
        }
        return -1;
    }

    /* Sends the erase and waits for its end, past every "response pending". */
    int erase()
    {
        drain();
        send(bytes({ 0x31, 0x01, 0x02, 0x01, 0x0F, 0xFF, 0xFF, 0xFF }));
        QElapsedTimer timer;
        timer.start();
        int pending = 0;
        for (;;)
        {
            QByteArray f = serial->read_serial_data((uint16_t)ERASE_FRAME_MS);
            if (f.isEmpty())
                return fail(QString("Flash erase: no answer from the TCU for %1 s%2. The TCU stays in the kernel: connect again and write again.")
                                .arg(ERASE_FRAME_MS / 1000).arg(pending ? QString(" (after %1 \"busy\" answers)").arg(pending) : QString()));
            if (f.length() > 7 && (uint8_t)f.at(4) == 0x71 && (uint8_t)f.at(5) == 0x01 && (uint8_t)f.at(6) == 0x02 && (uint8_t)f.at(7) == 0x01)
            {
                info(QString("Flash erased (%1 s)").arg(timer.elapsed() / 1000.0, 0, 'f', 1));
                return OK;
            }
            if (is_negative(f, 0x31, 0x78))
            {
                pending++;
                if (timer.elapsed() > ERASE_MAX_MS)
                    return fail(QString("Flash erase: the TCU is still busy after %1 s.").arg(ERASE_MAX_MS / 1000));
                continue;
            }
            if (is_negative(f, 0x31, -1))
                return fail("Flash erase failed: " + payload_hex(f) + ". The TCU stays in the kernel: connect again and write again.");
            debug("Ignored during the erase: " + payload_hex(f));
        }
    }

    /* Reads the first page (the start marker, written first), four inside and the last; *blank = all 0xFF. */
    int sample_is_blank(bool *blank)
    {
        *blank = false;
        if (set_window(0x35) != OK)
            return FAIL;
        const uint32_t pages = (layout.rom_size - layout.flash_start) / PAGE;
        const uint32_t samples[5] = { layout.flash_start, layout.flash_start + (pages / 4) * PAGE, layout.flash_start + (pages / 2) * PAGE,
                                      layout.flash_start + (pages * 3 / 4) * PAGE, layout.rom_size - PAGE };
        for (int i = 0; i < 5; i++)
        {
            QByteArray page;
            if (read_page(samples[i], &page) != OK)
                return FAIL;
            QByteArray plain = decrypt(page);
            for (int b = 0; b < plain.length(); b++)
                if ((uint8_t)plain.at(b) != 0xff)
                {
                    debug(QString("Page 0x%1 is not blank").arg(samples[i], 0, 16));
                    return OK;
                }
        }
        *blank = true;
        return OK;
    }
};

#endif // MELCO_CVT_KERNEL_H
