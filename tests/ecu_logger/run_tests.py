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
assert 'acquireGuard_' in acq and 'is_serial_port_open()' in acq and 'openAndInitialize(error)' in acq
openi=extract(window,'bool EcuLoggerWindow::openAndInitialize(')
assert openi.index('serial_->set_serial_port_list')<openi.index('open_serial_port_checked')
assert 'reset_connection(' not in window and window.count('release_serial_port_checked()')==2
assert 'release_serial_port_checked()' in extract(window,'void EcuLoggerWindow::disconnectEcu(')
assert 'release_serial_port_checked()' in extract(window,'void EcuLoggerWindow::attemptReconnect(')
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
# P0: debug log and batch polling wiring.
menusrc=(root/'ecu_logger_menus.cpp').read_text()
assert 'void EcuLoggerWindow::debugLog(' in window and 'void EcuLoggerWindow::openDebugLog(' in window
assert 'debugLog("event",message)' in extract(window,'void EcuLoggerWindow::logEvent(')
assert 'batchPolling_&&!request.empty()' in extract(window,'void EcuLoggerWindow::pollOne(')
# M14 withdrawn: the definition's fastpoll attribute must not gate batching.
assert 'fastpoll' not in defs and 'fastPoll' not in defs
assert 'debugCycles_=0;' in extract(window,'void EcuLoggerWindow::startPolling(')
assert 'closeDebugLog();' in extract(window,'void EcuLoggerWindow::closeEvent(')
assert 'closeDebugLog();' in extract(window,'void EcuLoggerWindow::reject()')
assert 'openDebugLog();' in extract(window,'void EcuLoggerWindow::setSource(')
assert 'Batch Polling' in menusrc and 'setValue("batchPolling",on)' in menusrc
assert 'Debug log' in menusrc and 'setValue("debugLog",debug->isChecked())' in menusrc
ro=extract(menusrc,'void EcuLoggerWindow::restoreOptions(')
assert 'contains("batchPolling")' in ro and 'value("fastPoll",true)' in ro
assert 'value("debugLog",false)' in extract(menusrc,'void EcuLoggerWindow::restoreOptions(')
assert 'debugLog_.isOpen()' in extract(menusrc,'void EcuLoggerWindow::editOptions()')
# P0: partial (.csv.part) recovery wiring.
assert 'Recover partial logs...' in menusrc and 'recoverPartialLogs();' in menusrc
assert 'QFile::rename' in extract(menusrc,'void EcuLoggerWindow::recoverPartialLogs(')
assert 'QFile::remove' in extract(menusrc,'void EcuLoggerWindow::recoverPartialLogs(')
# Review H10: recovery validates/cleans the CSV and preserves the original.
recov=extract(menusrc,'void EcuLoggerWindow::recoverPartialLogs(')
assert 'sanitizePartialCsv' in recov and 'QSaveFile' in recov
# H10: an existing .recovered backup is never removed or overwritten, and
# malformed interior rows are reported explicitly.
assert 'uniqueBackupName' in recov and 'malformedRows' in recov
assert 'QFile::remove(backup)' not in recov
partfiles=(root/'ecu_logger_partfiles.h').read_text()
assert 'bool sanitizePartialCsv' in partfiles and 'uniqueBackupName' in partfiles and 'csvQuotesBalanced' in partfiles
assert 'partialRecoveryName' in extract(menusrc,'QString EcuLoggerWindow::partialRecoveryName(')
assert 'partialScanDone_' in extract(window,'void EcuLoggerWindow::showEvent(')
# Review C3: the file being recorded right now is never offered for recovery.
assert 'recording()?QFileInfo(csv_.fileName()).absoluteFilePath()' in extract(menusrc,'void EcuLoggerWindow::recoverPartialLogs(')
# Review M12: a new polling session restarts the 10-second statistics window.
assert 'debugStatsClock_.invalidate();' in extract(window,'void EcuLoggerWindow::startPolling(')
# Review P1-5: recordings are associated with the exact definition (id, XML
# path, SHA-256) and the verification trail walks hidden calculated deps.
assert 'QString EcuLoggerWindow::definitionXmlSha() const' in window
assert 'start: %1 | definition: %2 | XML: %3 | SHA-256: %4' in window
vrow=extract(window,'void EcuLoggerWindow::logCsvVerifyRow(')
assert 'dep=' in vrow and 'logged.contains(ref)' in vrow and 'walk(ref.first,ref.second)' in vrow
# Review R10: dependency values are recomputed with the referenced conversion
# unit, never the displayed sample.
assert 'convertValueAt(row,unit,raw,value,depError)' in vrow
cva=extract(window,'int EcuLoggerWindow::convertValueAt(')
assert 'unit<0||unit>=p.conversions.size()' in cva
assert 'return convertValueAt(row,units_[row],response,value,error);' in extract(window,'int EcuLoggerWindow::convertValue(')
# P0: bounded auto-reconnect after transport faults (review C1,C2,H4,H5,H6);
# P0-2 cancellable timer + cancellation before the ownership check;
# P0-3 session identity preserved across attempts; P1-4 successful cycles only.
poll=extract(window,'void EcuLoggerWindow::pollOne(')
assert 'const bool transportFault=result==Reply::Fault;' in poll
assert 'else if(transportFault){recordingBeforeFault_=wasRecording;scheduleReconnect();}' in poll
assert 'if(reconnectStabilizing_){' in poll and 'errors_==cycleStartErrors_' in poll
assert '++reconnectStableCycles_>=reconnectStableNeeded_' in poll
assert 'cycleStartErrors_=errors_;' in poll
sched=extract(window,'void EcuLoggerWindow::scheduleReconnect(')
assert 'reconnectTimer_.start(reconnectBackoffMs_);' in sched and 'QTimer::singleShot' not in sched
reconn=extract(window,'void EcuLoggerWindow::attemptReconnect(')
assert 'if(!reconnectPending_)return;' in reconn
assert 'reconnectPending_=false;' in reconn
assert 'acquireGuard_' in reconn and 'is_serial_port_open()' in reconn and 'get_is_comm_busy()' in reconn
assert 'autoReconnectMax_' in reconn and '++autoReconnectAttempts_;' in reconn
assert 'reconnectStabilizing_=true;reconnectStableCycles_=0;' in reconn
assert 'autoReconnectAttempts_=0;' not in reconn
assert 'revision_!=prevRevision||port_!=prevPort' in reconn
assert 'if(autoReconnectAttempts_==0){' in reconn
assert 'reconnectEcuId_=ecuId_;reconnectCalId_=calId_;reconnectCvn_=cvn_;reconnectVin_=vin_;' in reconn
assert 'ecuId_!=reconnectEcuId_' in reconn
# Review R11: an identity change other than the ECU ID warns and continues.
assert 'identityChanged(tr("CAL ID"),reconnectCalId_,calId_);' in reconn
assert 'identityChanged(tr("CVN"),reconnectCvn_,cvn_);' in reconn
assert 'identityChanged(tr("VIN"),reconnectVin_,vin_);' in reconn
assert 'Auto-reconnect warning: the %1 changed' in reconn
assert 'calId_!=reconnectCalId_' not in reconn and 'cvn_!=reconnectCvn_' not in reconn and 'vin_!=reconnectVin_' not in reconn
assert 'recordingBeforeFault_&&!recording()' in reconn
# Review R12: exhausted auto-reconnect releases the adapter through the
# normal disconnect path instead of leaving it held.
assert 'if(held)disconnectEcu();' in reconn
# Review F1: an emptied wire_ stops polling cleanly instead of erroring forever.
assert 'if(polling_&&wire_.isEmpty()){' in poll and 'stopPolling();' in poll
assert 'No readable parameters remain' in poll
# Review R09: one stamp per cycle, shared by the CSV row and the RAW trace row;
# the detailed record is anchored when RAW capture starts during a recording.
assert 'const QString cycleStamp=recording()?csvTime():QString();' in poll
assert 'captureSession(cycleStamp);' in poll and 'appendCsvRow(cycleStamp);' in poll
assert 'void EcuLoggerWindow::captureSession(const QString &csvStamp)' in window
assert 'void EcuLoggerWindow::appendCsvRow(const QString &time)' in window
odb=extract(window,'void EcuLoggerWindow::openDebugLog(')
assert 'if(recording()&&trace_.isOpen())' in odb and 'logCsvVerifyRow(rd,csvTime());' in odb
# Review R14: the RAW trace keeps a named 64 MiB reserve, checked at open and
# every 64 rows.
assert 'constexpr qint64 traceMinFreeBytes=64*1024*1024;' in window
trw=extract(window,'void EcuLoggerWindow::traceRow(')
assert 'sessionCycle_%64==0' in trw and 'traceMinFreeBytes' in trw
assert 'freeBytes<traceMinFreeBytes' in odb
# Review R16: the metrics label shows the rate of the data requests sent.
assert 'reqs_=0;' in extract(window,'void EcuLoggerWindow::startPolling(')
assert '%1 Hz | %2 ms/cycle | Errors: %3 | >100 ms: %4' in window
assert '0.0 Hz | -- ms/cycle | Errors: %1 | >100 ms: %2' in window
assert 'reqs_*1000.0/ms' in extract(window,'void EcuLoggerWindow::updateStats(')
# Review tail: the ring/trace failure separation and the rotation banner.
dbg=extract(window,'void EcuLoggerWindow::debugLog(')
assert '!debugLog_.isOpen()&&!trace_.isOpen()' in dbg
assert 'rotations()!=rotationsBefore' in dbg and 'logBuildBanner();' in dbg
assert 'ringFailedReported_' in dbg and 'ringDroppedReported_' in dbg
assert 'void EcuLoggerWindow::logBuildBanner()' in window
assert 'Session: %1' in extract(window,'void EcuLoggerWindow::logBuildBanner(')
inits=extract(window,'bool EcuLoggerWindow::initializeEcu(')
assert 'd->subuds&&!reconnectEcuId_.isEmpty()&&ecuId_!=reconnectEcuId_' in inits
assert inits.index('reconnectEcuId_')<inits.index('configureSubuds(error)')
disc=extract(window,'void EcuLoggerWindow::disconnectEcu(')
assert 'reconnectPending_=false;reconnectTimer_.stop();' in disc
assert disc.index('reconnectTimer_.stop()')<disc.index('if(!owned_)return;')
for fn in ('void EcuLoggerWindow::closeEvent(','void EcuLoggerWindow::reject()'):
    assert 'reconnectPending_=false;reconnectTimer_.stop();' in extract(window,fn),fn
assert 'reconnectTimer_.stop();' in acq and 'reconnectEcuId_.clear();' in acq
assert 'autoReconnectAttempts_=0;' in acq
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

# R06: the same build command must follow HEAD without re-running qmake.
# Exercise its Git formatter inside an isolated checkout with spaces in the path.
project=(root/'FastECU.pro').read_text()
assert 'logger_rev.depends = FORCE' in project and 'logger_rev.variable_out = SOURCES' in project
assert 'QMAKE_EXTRA_COMPILERS += logger_rev' in project
assert 'system(git -C' not in project and 'exists($$candidate)' in project
assert '!isEmpty(LOGGER_GIT)' in project and 'logger_rev.commands = $$LOGGER_GIT -C' in project
fmt=next(line for line in project.splitlines() if 'LOGGER_FORMAT =' in line)
fmt=fmt.split('=',1)[1].strip()[1:-1].replace(r'\"','"')
with tempfile.TemporaryDirectory(prefix='FastECU test ') as folder:
    git=['git','-C',folder]
    subprocess.run(git+['init','-q'],check=True)
    for message in ('first','second'):
        subprocess.run(git+['-c','user.name=Test','-c','user.email=test@example.invalid',
                            '-c','commit.gpgsign=false','commit','-q','--allow-empty','-m',message],check=True)
        head=subprocess.check_output(git+['rev-parse','HEAD'],text=True).strip()
        unit=subprocess.check_output(git+['log','-1','--no-show-signature','--no-color',
                                         '--no-notes',fmt,'HEAD'],text=True)
        assert unit.strip()==f'extern const char fastEcuBuildRevision[] = "{head}";'
print('PASS Git revision formatter across two HEADs (qmake wiring checked statically)')
