#ifndef FLASH_ECU_SUBARU_HITACHI_RH850_CAN_H
#define FLASH_ECU_SUBARU_HITACHI_RH850_CAN_H

#include <QApplication>
#include <QByteArray>
#include <QCoreApplication>
#include <QDebug>
#include <QMainWindow>
#include <QSerialPort>
#include <QTime>
#include <QTimer>
#include <QWidget>

#include <kernelcomms.h>
#include <kernelmemorymodels.h>
#include <file_actions.h>
#include <ui_ecu_operations.h>

//Forward declaration
class SerialPortActions;

QT_BEGIN_NAMESPACE
namespace Ui { class EcuOperationsWindow; }
QT_END_NAMESPACE

/*
 * Subaru DI (RH850, 2022+) over CAN, UDS-native (no kernel).
 *
 * Reads/writes the application flash of the 2022+ Subaru DIT ECUs (RH850 part,
 * "LHB*" calibrations: WRX VB, Ascent, Legacy/Outback 2.4T). Unlike the SH705x /
 * SH7254x Subaru modules this does NOT upload a kernel; it drives the ECU's own
 * UDS services, the way the factory/Atlas flow does.
 *
 * Protocol facts are all confirmed from stock images + a live flash session
 * (see DIT_Project_FA20_FA24 rh850/docs, 2026-11-18):
 *   - Flash region 0x00010000..0x00400000 (0x3F0000), little-endian.
 *   - Central gateway must be disarmed first: AES SecurityAccess L7 + RoutineControl 0x0200.
 *   - Engine security: AES-128 SecurityAccess (answer = AES128(seed16, key16)).
 *   - Read  = UDS 0x23 ReadMemoryByAddress (ALFID 0x14, <=0x32 bytes/req), plaintext.
 *   - Write = erase RoutineControl 0xFF00, RequestDownload 0x34 (dataFormat 0x04 =
 *             Feistel transport), TransferData 0x36 (<=0xFFE), TransferExit 0x37,
 *             checksum verify RoutineControl 0xFF01.
 */
class FlashEcuSubaruHitachiRH850Can : public QDialog
{
    Q_OBJECT

public:
    explicit FlashEcuSubaruHitachiRH850Can(SerialPortActions *serial, FileActions::EcuCalDefStructure *ecuCalDef, QString cmd_type, QWidget *parent = nullptr);
    ~FlashEcuSubaruHitachiRH850Can();

    void run();

signals:
    void external_logger(QString message);
    void external_logger(int value);
    void LOG_E(QString message, bool timestamp, bool linefeed);
    void LOG_W(QString message, bool timestamp, bool linefeed);
    void LOG_I(QString message, bool timestamp, bool linefeed);
    void LOG_D(QString message, bool timestamp, bool linefeed);

private:
    FileActions::EcuCalDefStructure *ecuCalDef;
    QString cmd_type;

    #define STATUS_SUCCESS  0x00
    #define STATUS_ERROR    0x01

    // --- bus / component arbitration IDs (confirmed on the wire) ---
    const uint32_t CAN_ENGINE_TX   = 0x7A2;  // secure engine (security, read, flash)
    const uint32_t CAN_ENGINE_RX   = 0x7AA;
    const uint32_t CAN_GATEWAY_TX  = 0x763;  // central gateway (disarm)
    const uint32_t CAN_GATEWAY_RX  = 0x76B;
    const uint32_t CAN_OBD_TX      = 0x7E0;  // identify (OBD/DID)
    const uint32_t CAN_OBD_RX      = 0x7E8;

    // --- flash map ---
    const uint32_t FLASH_START = 0x00010000;
    const uint32_t FLASH_END   = 0x00400000;
    const uint32_t READ_CHUNK  = 0x32;       // max bytes per 0x23 request
    const uint32_t WRITE_BLOCK = 0xFF0;      // <= 0xFFE max block from RequestDownload

    // --- security levels ---
    const uint8_t SEC_GATEWAY  = 0x07;       // gateway seed (key = +1)
    const uint8_t SEC_READ     = 0x05;       // engine READ_MEMORY seed
    const uint8_t SEC_WRITE    = 0x01;       // engine FLASH seed (FLASH_ROM)

    /* AES-128 SecurityAccess keys (16 bytes each), all compiled in - no keyfile.
     *
     * Engine read (L5) and flash (L1): recovered from the engine ROM key table
     * (CPU ~0x152C20/0x152C40) and verified against live SecurityAccess answers;
     * constant across 2022-2024 WRX. Independently confirmed byte-for-byte
     * against Atlas's ENGINE_12002_AES_VERSION_1 table.
     *
     * Gateway (L7): NOT in the engine ROM (separate central-gateway module), so
     * it couldn't be recovered the same way. Pulled instead from Atlas's
     * CGW_12265 profile, which carries multiple key versions and we don't yet
     * know which one our gateway runs - so all three are kept here and
     * gateway_disarm() tries them in order until one is accepted. None of
     * these three has been confirmed against a live gateway seed/answer yet. */
    uint8_t aes_read_key[16]    = {0xE8,0xCC,0x52,0xD5,0xD8,0xF2,0x07,0x06,
                                   0x42,0x48,0x13,0x12,0x6F,0xA7,0xAB,0xDD}; // engine read (L5)
    uint8_t aes_write_key[16]   = {0x66,0x7E,0x30,0x78,0x21,0x99,0x76,0xB4,
                                   0xED,0xF3,0xD4,0x3B,0xD1,0xD8,0xFF,0xC9}; // engine flash (L1)

    static const int GATEWAY_KEY_CANDIDATES = 3;
    uint8_t aes_gateway_keys[GATEWAY_KEY_CANDIDATES][16] = {
        {0x1B,0xF6,0x34,0x4A,0xA6,0x25,0x6C,0x70,0xE4,0x5D,0x87,0x54,0xCD,0x65,0x3F,0xB2}, // CGW_12265 v2
        {0x76,0x92,0xE7,0x93,0x2F,0x23,0xA9,0x01,0x56,0x8D,0xDF,0xA5,0xFF,0x58,0x06,0x25}, // CGW_12265 v3
        {0x1B,0x8E,0x5C,0xE1,0xCA,0x38,0xAE,0xB6,0xB4,0xAC,0x07,0xC6,0x2F,0xC8,0xD7,0x69}, // CGW_12265 v4
    };

    /* Feistel flash transport key (validated 2026-11-18 on a 2024 WRX image). */
    uint16_t feistel_enc_key[4] = {0xB740, 0x42DA, 0xA7CA, 0x5FB1};
    uint16_t feistel_dec_key[4] = {0x5FB1, 0xA7CA, 0x42DA, 0xB740};

    bool kill_process = false;
    bool test_write = false;
    int  result;
    int  mcu_type_index;
    QString mcu_type_string;
    QString flash_method;

    uint16_t serial_read_timeout = 2000;
    uint16_t serial_read_short_timeout = 200;
    uint16_t serial_read_extra_long_timeout = 8000;   // erase can take several seconds
    const int pending_max_ms = 60000;                 // how long a run of "response pending" (7F sid 78) is waited out

    QString last_error;   // why the last uds_request gave no answer (no answer, adapter refused the send, cancelled)
    QString cal_id;       // the CAL ID from identify(), empty when the ECU gave none

    uint32_t flashbytescount = 0;
    uint32_t flashbytesindex = 0;

    void closeEvent(QCloseEvent *event);

    bool is_zero_key(const uint8_t *k);

    int  connect_ecu();
    int  identify();
    int  gateway_disarm();
    int  engine_security(uint8_t seed_level, const uint8_t *aes_key);
    int  read_mem(uint32_t start_addr, uint32_t length);
    int  write_mem(bool test_write);
    int  erase_mem(uint32_t start_addr, uint32_t length);

    // UDS helper: send payload on tx_id, take the reply from rx_id only, wait out "response pending" for this service; returns the
    // reply payload (without the 4-byte id), empty on no answer (last_error says why).
    QByteArray uds_request(uint32_t tx_id, uint32_t rx_id, QByteArray payload, int timeout_ms);
    // true when the reply starts with `expected` (the positive service byte and what the ECU echoes); else logs `step: <what came>`
    bool expect(const QByteArray &reply, const QByteArray &expected, const QString &step);
    QString describe(const QByteArray &reply);
    void routine_status(const QByteArray &reply, const QString &step);
    // checks of an image read from the ECU, nothing changed: size, word sum, trailer marker, CAL ID in it; returns what does not hold
    QStringList check_image(const QByteArray &image, const QString &cal_id);

    // crypto (validated standalone against FIPS-197 and the captured 2024 flash)
    QByteArray aes128_answer(const uint8_t key[16], QByteArray seed16);
    QByteArray feistel_encrypt_block(QByteArray plain);   // 4-byte-aligned
    QByteArray feistel_decrypt_block(QByteArray cipher);  // 4-byte-aligned

    QString parse_message_to_hex(QByteArray received);
    void set_progressbar_value(int value);
    void delay(int timeout);

    SerialPortActions *serial;
    Ui::EcuOperationsWindow *ui;
};

#endif // FLASH_ECU_SUBARU_HITACHI_RH850_CAN_H
