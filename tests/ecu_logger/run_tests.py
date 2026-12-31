#!/usr/bin/env python3
"""Offline logger core and source-integration checks; no ECU or Qt SDK required."""
import argparse
from pathlib import Path
import subprocess
import tempfile
import sys
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--no-sanitizers',action='store_true')
a=p.parse_args()
base=Path(__file__).resolve().parent
root=base.parents[1]
with tempfile.TemporaryDirectory() as d:
    exe=Path(d)/('logger_core.exe' if sys.platform=='win32' else 'logger_core')
    flags=[] if a.no_sanitizers else ['-fsanitize=undefined','-fno-sanitize-recover=all']
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror',*flags,'-I',str(root),str(base/'core_test.cpp'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
# Check the actual integration boundaries. This does not claim native Qt behavior.
main=(root/'mainwindow.cpp').read_text();menu=(root/'menu_actions.cpp').read_text();window=(root/'ecu_logger_window.cpp').read_text();settings=(root/'settings.cpp').read_text();defs=(root/'ecu_logger_definitions.h').read_text()
def extract(s,signature):
    i=s.index(signature);return s[i:s.index('\n}',i)+2]
for s,sig,anchor in [(main,'int MainWindow::start_ecu_operations(','if (warn_logger_busy()) return 0;'),(main,'void MainWindow::check_serial_ports(','if (warn_logger_busy()) return;'),(main,'void MainWindow::log_transport_changed(','logger_owns_transport()'),(main,'void MainWindow::open_serial_port(','logger_owns_transport()'),(main,'void MainWindow::update_vbatt(','logger_owns_transport()'),(menu,'void MainWindow::show_terminal_window(','if (warn_logger_busy()) return;'),(menu,'void MainWindow::show_dtc_window(','if (warn_logger_busy()) return;'),(menu,'void MainWindow::show_subaru_biu_window(','if (warn_logger_busy()) return;')]:
    body=extract(s,sig);assert anchor in body and ('serial->reset_connection' not in body or body.index(anchor)<body.index('serial->reset_connection')),sig
acq=extract(window,'bool EcuLoggerWindow::connectEcu(')
assert acq.index('acquireGuard_')<acq.index('serial_->set_serial_port_list')<acq.index('open_serial_port_checked')
assert acq.index('is_serial_port_open()')<acq.index('serial_->set_serial_port_list')
assert 'reset_connection(' not in window and window.count('release_serial_port_checked()')==1
assert 'release_serial_port_checked()' in extract(window,'void EcuLoggerWindow::disconnectEcu(')
assert 'release_serial_port_checked' not in extract(window,'void EcuLoggerWindow::stopPolling(')
assert 'if(!awaiting_)pollTimer_->stop()' in extract(window,'void EcuLoggerWindow::stopPolling(')
assert 'processEvents' not in extract(window,'void EcuLoggerWindow::pollOne(')
assert 'pending_?5000:1200' in extract(window,'EcuLoggerWindow::Reply EcuLoggerWindow::receiveStep(')
assert 'logger_owns_transport() ||' in extract(main,'bool MainWindow::protocol_change_blocked(')
assert 'romraider_logger_definition_file' in extract(main,'void MainWindow::refresh_logger_source(')
assert 'QFileDialog::getOpenFileName' in extract(settings,'void Settings::set_romraider_logger_file(')
assert 'parseEcuParameter(e,variants)' in defs and 'd.id!="SSM"&&d.id!="OBD"' in defs
assert 'ssmEcuId(init,d->can)' in window and 'savedLoggerSelection(profileFile_,ecuId_,d->id)' in window
assert 'else startPolling();' in acq and 'configValues->logger_file' in extract(main,'void MainWindow::refresh_logger_source(')
folders=extract(settings,'QVBoxLayout *Settings::create_folders_page(')
for name in ['base_config_directory','config_files_directory','definition_files_directory','kernel_files_directory','syslog_files_directory','ecu_cal_dir_lineedit','log_files_dir_lineedit']:
    assert name in folders,name
assert 'openExistingFolder(folder)' in folders and 'getExistingDirectory' not in folders
assert 'ShellExecuteW' in extract(settings,'static bool openExistingFolder(')
print('PASS: source guards, explicit release, XML routing and profile links (static)')

subprocess.run([sys.executable,str(base/'ui_routing_test.py')],check=True)

cmd=[sys.executable,str(base/'lifecycle_test.py')]
if a.no_sanitizers: cmd.append('--no-sanitizers')
subprocess.run(cmd,check=True)

cmd=[sys.executable,str(base/'file_status_test.py')]
if a.no_sanitizers: cmd.append('--no-sanitizers')
subprocess.run(cmd,check=True)

# P0 formula comparison: FastECU-side selftest only. The full FastECU-vs-RomRaider
# comparison runs separately with the definition files and a RomRaider tree;
# see formula_compare/README.md.
subprocess.run([sys.executable,str(base/'formula_compare'/'run_compare.py'),'--selftest'],check=True)
