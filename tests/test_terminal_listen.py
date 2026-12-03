#!/usr/bin/env python3
"""Exercise production Listen state transitions with deterministic UI/transport doubles.
No Qt rendering, Windows driver or physical ECU is exercised.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'dataterminal.cpp').read_text()


def extract(signature):
    start = source.index(signature)
    return source[start:source.index('\n}\n', start) + 3]


stub = r'''
#include <cassert>
#include <cstdint>
#include <functional>
#include <iostream>
#include <string>
#include <vector>
#include <algorithm>
#include "terminal_protocol.h"
using QString = std::string;
struct QByteArray {
    std::string data;
    bool isEmpty() const { return data.empty(); }
    void clear() {data.clear();}
    std::string toStdString() const {return data;}
    static QByteArray fromStdString(const std::string &s) {return {s};}
};
static QString hexDisplay(const QByteArray &b) { return b.data; }
struct QEventLoop {enum {AllEvents};};
struct QCoreApplication {static void processEvents(int,int) {}};
struct Widget {
    static int writes;
    bool enabled = true, checked = false;
    QString text;
    std::function<void(bool)> toggled;
    void setEnabled(bool value) { ++writes; enabled = value; }
    void setText(const QString &value) { ++writes; text = value; }
    bool isChecked() const { return checked; }
    void setChecked(bool value) {
        if (value == checked) return;
        checked = value;
        if (toggled) toggled(value);
    }
    void click() { assert(enabled); setChecked(!checked); }
};
int Widget::writes = 0;
struct Ui {
#define W(name) Widget name##_widget; Widget *name = &name##_widget;
    W(settings) W(connectButton) W(disconnectButton) W(listenButton)
    W(known) W(correlate) W(command) W(sendButton) W(fileButton)
    W(cancelButton) W(clearButton) W(saveButton) W(connectionStatus) W(vBattLabel)
#undef W
};
struct QTimer {
    bool active = false;
    int interval = -1;
    void stop() { active = false; }
    void start(int ms) { active = true; interval = ms; }
};
struct QDialog {
    bool rejected = false;
    void reject() { rejected = true; }
};
struct SerialPortActions {
    bool open = true, reading = false, failed = false;
    int reads = 0, resets = 0, lastTimeout = -1;
    std::string nextFrame;
    std::function<void()> duringRead;
    struct ResponsiveJ2534Wait {
        ResponsiveJ2534Wait(SerialPortActions &, bool, const bool *) {}
    };
    bool read_terminal_frame(uint16_t timeout, QByteArray &frame) {
        assert(open && !reading);
        reading = true;
        ++reads;
        lastTimeout = timeout;
        if (duringRead) duringRead();
        frame.data = nextFrame;
        nextFrame.clear();
        reading = false;
        return !failed;
    }
    bool is_serial_port_open() const { return open; }
    bool terminal_transport_valid() const { return true; }
    bool release_terminal_port() { assert(!reading); ++resets; open = false; return true; }
    void set_comm_busy(bool) {}
    void set_read_vbatt(bool) {}
};
struct DataTerminal : QDialog {
    using Mode = terminal_protocol::Mode;
    Ui widgets;
    Ui *ui = &widgets;
    SerialPortActions transport;
    SerialPortActions *serial = &transport;
    QTimer listenTimer;
    Mode mode = Mode::Iso15765;
    bool connected = true, busy = false, cancelled = false, closeRequested = false;
    bool checkedTransport = true, settingsRestored = false, previousIncomplete = false;
    bool streamTransport=false, releaseFailed=false; std::string streamBuffer;
    std::vector<QString> log;
    DataTerminal() {
        ui->listenButton->toggled = [this](bool enabled) { listenChanged(enabled); };
        updateControls();
    }
    static QString tr(const char *text) { return text; }
    void appendLog(const QString &msg, char = 'I') { log.push_back(msg); }
    void restoreSettings() { assert(!serial->reading); settingsRestored = true; }
    void updateControls();
    void listenChanged(bool);
    void listenOnce();
    bool readFrame(int, QByteArray &);
    void finishBusy();
    void closeTransport();
    void disconnectInterface();
    void reject();
    void tick() {
        assert(listenTimer.active);
        listenTimer.active = false;
        listenOnce();
    }
    int count(const QString &text) const {
        return std::count_if(log.begin(), log.end(), [&](const QString &s) { return s.find(text) != QString::npos; });
    }
    void assertListening() const {
        assert(ui->listenButton->checked && ui->listenButton->enabled);
        assert(ui->listenButton->text == "Stop listening");
        assert(ui->connectionStatus->text == "Listening");
        assert(!ui->disconnectButton->enabled && !ui->cancelButton->enabled);
        assert(!ui->saveButton->enabled && !ui->clearButton->enabled);
        assert(!ui->sendButton->enabled && !ui->fileButton->enabled && !ui->command->enabled);
    }
    void assertIdle() const {
        assert(connected && !busy && !listenTimer.active && !ui->listenButton->checked);
        assert(ui->connectionStatus->text == "Connected" && ui->listenButton->text == "Listen");
        assert(ui->disconnectButton->enabled && ui->sendButton->enabled && ui->saveButton->enabled);
        assert(!ui->cancelButton->enabled);
    }
};
'''

cases = r'''
int main() {
    int count = 0;
    auto test = [&](const char *name, auto fn) {
        DataTerminal t; fn(t); ++count; std::cout << name << " PASS\n";
    };
    test("continuous idle polling does not change any controls", [](DataTerminal &t) {
        t.ui->listenButton->click(); t.assertListening();
        const int before = Widget::writes;
        t.transport.duringRead = [&] { assert(t.busy); t.assertListening(); };
        for (int i = 0; i < 1000; ++i) {
            t.tick(); t.assertListening();
            assert(!t.busy && t.listenTimer.interval == 10);
        }
        assert(Widget::writes == before && t.transport.reads == 1000);
        assert(t.log.size() == 1 && t.transport.lastTimeout == 50);
    });
    test("received frames logged without UI state changes", [](DataTerminal &t) {
        t.ui->listenButton->click(); const int before = Widget::writes;
        for (int i = 0; i < 100; ++i) { t.transport.nextFrame = "00 00 07 E8 50 01"; t.tick(); }
        assert(Widget::writes == before && t.count("Response received: 00 00 07 E8 50 01") == 100);
        t.assertListening();
    });
    test("stop between reads and restart", [](DataTerminal &t) {
        t.ui->listenButton->click(); t.tick(); t.ui->listenButton->click();
        t.assertIdle(); assert(t.count("Listening stopped.") == 1);
        t.listenOnce(); assert(t.transport.reads == 1);
        t.ui->listenButton->click(); t.tick(); t.assertListening(); assert(t.transport.reads == 2);
    });
    test("stop during responsive read completes safely", [](DataTerminal &t) {
        t.ui->listenButton->click(); t.transport.nextFrame = "late";
        t.transport.duringRead = [&] { t.ui->listenButton->click(); assert(t.cancelled && t.busy); };
        t.tick(); t.assertIdle();
        assert(t.count("Listening stopped.") == 1 && t.count("Response received:") == 0);
        assert(t.transport.resets == 0);
    });
    test("close during responsive read deferred until read returns", [](DataTerminal &t) {
        t.ui->listenButton->click();
        t.transport.duringRead = [&] { t.reject(); assert(t.closeRequested && t.cancelled && !t.rejected && t.transport.open); };
        t.tick();
        assert(t.rejected && t.settingsRestored && !t.connected && !t.busy && !t.listenTimer.active);
        assert(t.transport.resets == 1);
    });
    test("receive failure closes transport and stops polling", [](DataTerminal &t) {
        t.ui->listenButton->click(); t.transport.failed = true; t.tick();
        assert(!t.connected && !t.busy && !t.listenTimer.active && !t.ui->listenButton->checked);
        assert(t.ui->connectionStatus->text == "Disconnected" && t.ui->connectButton->enabled);
        assert(t.transport.resets == 1 && t.count("Transport receive failed") == 1);
    });
    test("reentrant timer callback cannot start another receive", [](DataTerminal &t) {
        t.ui->listenButton->click();
        t.transport.duringRead = [&] { t.listenOnce(); t.disconnectInterface(); };
        t.tick(); t.assertListening(); assert(t.transport.reads == 1 && t.transport.resets == 0);
    });
    test("K-Line uses the same bounded polling interval", [](DataTerminal &t) {
        t.mode = DataTerminal::Mode::Ssm; t.ui->listenButton->click(); const int before = Widget::writes;
        t.tick(); t.assertListening();
        assert(Widget::writes == before && t.transport.lastTimeout == 50);
    });
    test("disconnect after stopping remains available", [](DataTerminal &t) {
        t.ui->listenButton->click(); t.tick(); t.ui->listenButton->click(); t.assertIdle();
        t.disconnectInterface(); assert(!t.connected && !t.busy && t.transport.resets == 1);
        assert(t.ui->connectionStatus->text == "Disconnected");
    });
    test("close between reads cancels scheduled poll", [](DataTerminal &t) {
        t.ui->listenButton->click(); t.tick(); t.reject();
        assert(t.rejected && !t.listenTimer.active && t.settingsRestored && t.transport.resets == 1);
    });
    std::cout << count << "/" << count << " Listen state scenarios PASS\n";
}
'''

signatures = ('void DataTerminal::updateControls()', 'void DataTerminal::listenChanged(',
              'void DataTerminal::listenOnce()', 'bool DataTerminal::readFrame(',
              'void DataTerminal::finishBusy()', 'void DataTerminal::closeTransport()',
              'void DataTerminal::disconnectInterface()', 'void DataTerminal::reject()')
with tempfile.TemporaryDirectory() as directory:
    src = Path(directory) / 'listen.cpp'
    exe = Path(directory) / 'listen'
    src.write_text(stub + '\n'.join(extract(s) for s in signatures) + cases)
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined',
                    '-fno-sanitize-recover=all', '-I'+str(root/'serial_port'), str(src), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
