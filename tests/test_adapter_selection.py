#!/usr/bin/env python3
"""Compile real port selection against narrow Linux test doubles.
Does not execute Qt, Windows loader, or a real adapter.
"""
from pathlib import Path
import subprocess
import tempfile
import sys

root = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]
source = (root / 'mainwindow.cpp').read_text()
start = source.index('static int preferred_serial_port_index(')
end = source.index('const QColor MainWindow::RED_LIGHT_OFF', start)
select = source[start:end]
# Check real startup/refresh/save wiring, separately from the isolated function.
assert 'connect(serial_port_list, QOverload<int>::of(&QComboBox::activated)' in source
assert 'configValues->serial_port = selected;\n                fileActions->save_config_file(configValues);' in source
refresh = source[source.index('void MainWindow::check_serial_ports()'):source.index('void MainWindow::open_serial_port()')]
assert refresh.index('preferred_serial_port_index(serial_ports, configValues->serial_port)') < refresh.index('preferred_serial_port_index(serial_ports, prev_serial_port)')
assert 'configValues->serial_port =' not in refresh
assert 'if (configValues->serial_port.isEmpty())' in refresh
assert 'if (index >= 0 || !configValues->serial_port.isEmpty())' in refresh
assert 'serial_port_list->setCurrentIndex(saved_port_index)' in source
open_port=source[source.index('void MainWindow::open_serial_port()'):source.index('int MainWindow::can_listener()')]
assert open_port.index('index < 0 || index >= serial_ports.size()') < open_port.index('serial_ports.at(index)')
dtc=(root/'menu_actions.cpp').read_text().split('void MainWindow::show_dtc_window()',1)[1].split('void MainWindow::',1)[0]
assert dtc.index('index < 0 || index >= serial_ports.size()') < dtc.index('serial_ports.at(index)')
assert 'saved_port_index = preferred_serial_port_index(serial_ports, configValues->serial_port)' in source

port_cpp = r'''
#include <cassert>
#include <string>
#include <vector>
#include <iostream>
struct QString {
    std::string value;
    QString(const char* s) : value(s) {}
    QString(std::string s) : value(s) {}
    bool isEmpty() const { return value.empty(); }
    bool contains(const char* s) const { return value.find(s) != std::string::npos; }
    bool startsWith(const QString& s) const { return value.rfind(s.value, 0) == 0; }
    QString operator+(const char* s) const { return value + s; }
};
struct QStringList : std::vector<QString> {
    using std::vector<QString>::vector;
    int size() const { return static_cast<int>(std::vector<QString>::size()); }
    int indexOf(const QString& s) const {
        for (int i=0; i<size(); ++i) if (at(i).value==s.value) return i;
        return -1;
    }
};
''' + select + r'''
int main() {
    const QString tactrix = "Tactrix Inc. - OpenPort 2.0 J2534 ISO/CAN/VPW/PWM";
    const QString denso = "DENSO CORPORATION - DST-i";
    const QStringList ports = {"COM3 - Serial device", denso, tactrix};
    assert(preferred_serial_port_index(ports, tactrix)==2);
    assert(preferred_serial_port_index(ports, denso)==1);
    assert(preferred_serial_port_index({tactrix,denso}, tactrix)==0);
    assert(preferred_serial_port_index(ports, "COM3")==0);
    assert(preferred_serial_port_index(ports, "COM3 - Serial device")==0);
    assert(preferred_serial_port_index({"ttyACM0 - OpenPort 2.0"}, "ttyACM0")==0);
    assert(preferred_serial_port_index(ports, "COM")==-1);
    assert(preferred_serial_port_index({"COM3 - A", "COM3 - B"}, "COM3")==-1);
    assert(preferred_serial_port_index(ports, "Tactrix Inc. - another interface")==-1);
    assert(preferred_serial_port_index({denso}, tactrix)==-1);
    assert(preferred_serial_port_index({}, tactrix)==-1);
    assert(preferred_serial_port_index(ports, "")==-1);
    assert(preferred_serial_port_index({tactrix, QString(tactrix.value+" [x86]")}, QString(tactrix.value+" [x86]"))==1);
    std::cout << "PASS: 13 isolated selection cases\n";
}
'''

with tempfile.TemporaryDirectory() as tmp:
    tmp=Path(tmp)
    cpp=tmp/'port.cpp';exe=tmp/'port';cpp.write_text(port_cpp)
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=undefined',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PASS: startup, refresh, explicit activation and invalid-index wiring (static); native Qt NOT_RUN')
