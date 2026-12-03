#ifndef DATATERMINAL_H
#define DATATERMINAL_H

#include <QByteArray>
#include <QDialog>
#include <QMessageBox>
#include <QTextEdit>
#include <QSerialPort>
#include <QList>
#include <QString>
#include <QTimer>
#include <cstdint>
#include "serial_port/terminal_protocol.h"

class SerialPortActions;
class QCloseEvent;
namespace Ui { class DataTerminalWindow; }

class DataTerminal : public QDialog
{
    Q_OBJECT
signals:
    void LOG_E(QString message, bool timestamp, bool linefeed);
    void LOG_W(QString message, bool timestamp, bool linefeed);
    void LOG_I(QString message, bool timestamp, bool linefeed);
    void LOG_D(QString message, bool timestamp, bool linefeed);

public:
    explicit DataTerminal(SerialPortActions *serial, QWidget *parent = nullptr);
    ~DataTerminal() override;
    void reject() override;

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    using Mode = terminal_protocol::Mode;
    struct Step {
        Step(const QByteArray &value, int delay = -1) : bytes(value), delayMs(delay) {}
        QByteArray bytes;
        int delayMs;
    };
    // Terminal temporarily owns the shared channel and restores its settings on exit.
    struct SavedSettings {
        bool can, iso, kwp, extended, ssmHeader, iso9141Header, kwpHeader, readBattery;
        QString canSpeed, baud;
        std::uint32_t canTx, canRx, isoTx, isoRx;
        std::uint8_t start, tester, target, parity;
    };
    SerialPortActions *serial;
    Ui::DataTerminalWindow *ui;
    SavedSettings saved;
    QTimer listenTimer;
    Mode mode = Mode::Iso15765;
    std::uint32_t tester = 0x7e0, target = 0x7e8;
    bool connected = false, busy = false, cancelled = false, closeRequested = false;
    bool checkedTransport = false, settingsRestored = false;
    bool streamTransport = false, releaseFailed = false;
    std::string streamBuffer;
    bool previousIncomplete = false;

    void modeChanged();
    void updateControls();
    void connectInterface();
    void disconnectInterface();
    void listenChanged(bool enabled);
    void listenOnce();
    void submit();
    void sendFile();
    void runSteps(const QList<Step> &steps);
    bool exchange(const QByteArray &bytes);
    bool readFrame(int timeout, QByteArray &frame);
    bool parseInput(const QString &text, QByteArray &bytes) const;
    void presetChanged(int index);
    void saveLog();
    void appendLog(const QString &message, char level = 'I');
    void refreshBattery();
    void finishBusy();
    void restoreSettings();
    void closeTransport();
};
#endif
