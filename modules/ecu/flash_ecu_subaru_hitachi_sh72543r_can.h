#ifndef FLASH_ecu_HITACHI_CAN_H
#define FLASH_ecu_HITACHI_CAN_H

#include <QApplication>
#include <QByteArray>
#include <QCoreApplication>
#include <QDebug>
#include <QMainWindow>
#include <QSerialPort>
#include <QTime>
#include <QTimer>
#include <QWidget>
#include <QtCharts/QChartView>
#include <QLineSeries>
#include <initializer_list>
#include "hitachi_sh7254r_reply.h"

#include <kernelcomms.h>
#include <kernelmemorymodels.h>
#include <file_actions.h>
#include <ui_ecu_operations.h>

//Forward declaration
class SerialPortActions;
class QPushButton;

QT_BEGIN_NAMESPACE
namespace Ui
{
    class EcuOperationsWindow;
}
QT_END_NAMESPACE

class FlashEcuSubaruHitachiSH72543rCan : public QDialog
{
    Q_OBJECT

public:
    explicit FlashEcuSubaruHitachiSH72543rCan(SerialPortActions *serial, FileActions::EcuCalDefStructure *ecuCalDef, QString cmd_type, QWidget *parent = nullptr);
    ~FlashEcuSubaruHitachiSH72543rCan();

    void run();
    void request_stop();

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

    #define STATUS_SUCCESS							0x00
    #define STATUS_ERROR							0x01

    bool kill_process = false;
    bool kernel_alive = false;
    bool read_cleanup_ok = true;
    bool write_in_progress = false;
    bool operation_active = false;
    bool transport_unusable = false;
    bool diagnostic_unresolved = false;
    bool car_quieted = false;
    bool stopped_before_erase = false;
    bool erase_started = false;
    QString entry_way;
    int programming_mode = -1;
    bool prewrite_engine_running = false;
    bool sh7059_identity_confirmed = false;
    bool sh7059_geometry_confirmed = false;
    QByteArray sh7059_cal_id;
    int read_timeout_ms = 2000;
    int read_pending_ms = 10000;
    bool request_denso_kernel_init = false;
    bool request_denso_kernel_id = false;

    int result;
    int mcu_type_index;
    int bootloader_start_countdown = 3;

    uint8_t tester_id;
    uint8_t target_id;

    uint16_t receive_timeout = 500;
    uint16_t serial_read_timeout = 2000;
    uint16_t serial_read_extra_short_timeout = 50;
    uint16_t serial_read_short_timeout = 200;
    uint16_t serial_read_medium_timeout = 500;
    uint16_t serial_read_long_timeout = 800;
    uint16_t serial_read_extra_long_timeout = 3000;

    uint32_t flashbytescount = 0;
    uint32_t flashbytesindex = 0;

    QString mcu_type_string;
    QString flash_method;
    QString kernel;

    void closeEvent(QCloseEvent *event) override;
    void reject() override;
    bool open_connection();
    void close_connection();
    void set_operation_busy(bool busy);
    void run_action(bool identify);
    bool prewrite_conditions();
    void log_adapter_voltage();
    bool read_identifiers(bool forOperation = false);
    void execute_operation(int ret);

    int connect_bootloader();
    int read_mem(uint32_t start_addr, uint32_t length);
    int read_image(uint32_t length, QByteArray &image);
    bool begin_read_session();
    bool confirm_sh7059_geometry();
    bool send_checked_frame(const QByteArray &request, bool cleanup = false);
    bool read_exchange(const QByteArray &request, QByteArray &response, uint8_t service,
                       std::initializer_list<uint8_t> positive, int exactSize = 0,
                       int settleMs = 0, bool cleanup = false, bool rangeBoundary = false);
    bool finish_read_session();
    HitachiSh7254rReply::Result programming_exchange(const QByteArray &request, QByteArray &response,
                       uint8_t service, std::initializer_list<uint8_t> positive,
                       int completionMs = 0, int settleMs = 0);
    int write_mem();
    int reflash_block(const uint8_t *newdata, const struct flashdev_t *fdt, unsigned blockno);
    int erase_mem();
    int enter_kernel_session();
    QByteArray uds_request(uint16_t id, const QByteArray &payload, int settle_ms = 200);
    bool broadcast_frames(bool wake);
    QByteArray request_download_message(uint32_t length_override = 0);

    QByteArray generate_can_seed_key(QByteArray requested_seed);
    QByteArray calculate_seed_key(QByteArray requested_seed, const uint16_t *keytogenerateindex, const uint8_t *indextransformation);
    QByteArray encrypt_payload(QByteArray buf, uint32_t len);
    QByteArray decrypt_payload(QByteArray buf, uint32_t len);
    QByteArray calculate_payload(QByteArray buf, uint32_t len, const uint16_t *keytogenerateindex, const uint8_t *indextransformation);

    uint8_t calculate_checksum(QByteArray output, bool dec_0x100);

    QString parse_message_to_hex(QByteArray received);
    void set_progressbar_value(int value);
    void delay(int timeout);

    SerialPortActions *serial;
    Ui::EcuOperationsWindow *ui;
    QPushButton *read_button = nullptr;
    QPushButton *ident_button = nullptr;
    QPushButton *close_button = nullptr;

};

#endif // FLASH_ecu_HITACHI_CAN_H
