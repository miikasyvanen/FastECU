#ifndef FLASH_TCU_MITSU_MH8104_CAN_H
#define FLASH_TCU_MITSU_MH8104_CAN_H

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
namespace Ui
{
    class EcuOperationsWindow;
}
QT_END_NAMESPACE

/* Subaru Mitsubishi MH8104 CVT TCU on CAN (sub_tcu_cvt_mitsu_mh8104_can); the kernel conversation is modules/tcu/melco_cvt_kernel.h. */
class FlashTcuCvtSubaruMitsuMH8104Can : public QDialog
{
    Q_OBJECT

public:
    explicit FlashTcuCvtSubaruMitsuMH8104Can(SerialPortActions *serial, FileActions::EcuCalDefStructure *ecuCalDef, QString cmd_type, QWidget *parent = nullptr);
    ~FlashTcuCvtSubaruMitsuMH8104Can();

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

    #define STATUS_SUCCESS							0x00
    #define STATUS_ERROR							0x01

    bool kill_process = false;
    QString flash_method;

    void closeEvent(QCloseEvent *event);
    void set_progressbar_value(int value);
    void delay(int timeout);

    SerialPortActions *serial;
    Ui::EcuOperationsWindow *ui;
};

#endif // FLASH_TCU_MITSU_MH8104_CAN_H
