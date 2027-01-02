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
assert 'parseEcuParameter(e,variants,false,tcu)' in defs and 'loggerProtocolSupport(d.id)' in defs
assert 'if(!support->accepts(can,tcu))continue;' in defs and 'unsupported.append(d.id)' in defs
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
assert '(batchPolling_||streamEligible_)&&!request.empty()' in extract(window,'void EcuLoggerWindow::pollOne(')
# M14 withdrawn: the definition's fastpoll attribute must not gate batching.
assert 'm.attribute("fastpoll")' in defs and 'd->fastPoll' in extract(window,'bool EcuLoggerWindow::canStream(')
assert 'stopStream()&&serial_->release_serial_port_checked()' in extract(window,'void EcuLoggerWindow::disconnectEcu(')
assert 'debugCycles_=0;' in extract(window,'void EcuLoggerWindow::startPolling(')
assert 'closeDebugLog();' in extract(window,'void EcuLoggerWindow::closeEvent(')
assert 'closeDebugLog();' in extract(window,'void EcuLoggerWindow::reject()')
assert 'openDebugLog();' in extract(window,'void EcuLoggerWindow::setSource(')
assert 'Batch Polling' in menusrc and 'setValue("batchPolling",on)' in menusrc
assert 'Debug log' in menusrc and 'setValue("debugLog",on)' in menusrc
ro=extract(menusrc,'void EcuLoggerWindow::restoreOptions(')
# Centralized settings: the fastPoll->batchPolling fallback is shared via
# app_settings.h; the Logger window applies what Settings or the switches wrote.
app=(root/'app_settings.h').read_text()
assert 'contains("batchPolling")' in app and 'value("fastPoll", true)' in app
assert '"ecu_logger.ini"' in app and '"log_viewer.ini"' in app
assert 'app_settings::batchPolling' in ro and 'app_settings::loggerSettings' in window
assert 'debugLogAction_->setChecked(debugLogEnabled_)' in ro
assert 'value("debugLog",false)' in ro
assert 'editOptions' not in menusrc+window+(root/'ecu_logger_window.h').read_text()
asp=extract(menusrc,'void EcuLoggerWindow::applyStoredPreferences(')
assert 'openDebugLog();' in asp and 'Restart polling (Stop/Start)' in asp
assert 'settingsOpener_' in extract(menusrc,'void EcuLoggerWindow::createMenus(')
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
# Review S02: the anchor is armed at open (pendingVerify_) and emitted by
# appendCsvRow with the first CSV row - never an immediate empty/stale record.
assert 'pendingVerify_=recording()&&trace_.isOpen();' in odb
assert 'logCsvVerifyRow(rd,csvTime());' not in odb
# Review R14: the RAW trace keeps a named 64 MiB reserve, checked at open and
# every 64 rows.
assert 'constexpr qint64 traceMinFreeBytes=64*1024*1024;' in window
trw=extract(window,'void EcuLoggerWindow::traceRow(')
assert 'sessionCycle_%64==0' in trw and 'traceMinFreeBytes' in trw
assert 'freeBytes<traceMinFreeBytes' in odb
# Review R16: the metrics label shows the rate of the data requests sent.
assert 'reqs_=0;' in extract(window,'void EcuLoggerWindow::startPolling(')
assert '%1 Hz | %2 ms/cycle | Errors: %3' in window
assert '0.0 Hz | -- ms/cycle | Errors: %1' in window
assert '>100 ms:' not in window
assert 'if(debugLogEnabled_&&!(debugLog_.isOpen()||trace_.isOpen()))' in (root/'ecu_logger_menus.cpp').read_text()
assert 'reqs_*1000.0/ms' in extract(window,'void EcuLoggerWindow::updateStats(')
# Review tail: the ring/trace failure separation and the rotation banner.
dbg=extract(window,'void EcuLoggerWindow::debugLog(')
assert '!debugLog_.isOpen()&&!trace_.isOpen()' in dbg
assert 'rotations()!=rotationsBefore' in dbg and 'logBuildBanner();' in dbg
assert 'ringFailedReported_' in dbg and 'ringDroppedReported_' in dbg
assert 'void EcuLoggerWindow::logBuildBanner()' in window
assert 'Session: %1' in extract(window,'void EcuLoggerWindow::logBuildBanner(')
# Review S01: every terminal reconnect failure - exhausted attempts, a
# different ECU after successful init, an interface/definition change -
# releases the adapter through the same path.
assert 'const auto terminalFailure=[&](const QString &base){' in reconn
assert reconn.count('terminalFailure(')>=3
assert 'Auto-reconnect stopped: the interface or definition changed.' in reconn
# Review S02: the detailed anchor is armed at trace open and rides the first
# CSV row written after it - with that cycle's RAW data.
assert 'pendingVerify_=recording()&&trace_.isOpen();' in odb
assert 'const bool anchor=csvRows_==1||pendingVerify_;' in window
assert 'void EcuLoggerWindow::captureSession(' in window
# Review S03: both files are considered separately wherever the debug capture
# is closed, reopened or fed.
cdl=extract(window,'void EcuLoggerWindow::closeDebugLog(')
assert '!debugLog_.isOpen()&&!trace_.isOpen()' in cdl
assert 'if(!debugLog_.close())' in cdl
assert '(debugLog_.isOpen()||trace_.isOpen())&&result!=Reply::Fault' in poll
ssrc=extract(window,'void EcuLoggerWindow::setSource(')
assert '(debugLog_.isOpen()||trace_.isOpen())&&(datalogDirectory_!=directory||!debugLogEnabled_)' in ssrc
assert 'debugLogEnabled_&&!(debugLog_.isOpen()||trace_.isOpen())' in ssrc
assert 'else if(!debugLogEnabled_&&(debugLog_.isOpen()||trace_.isOpen()))closeDebugLog();' in menusrc
# Review S05: the banner cannot recurse, and the XML hash is fixed at load.
assert '!bannerBuilding_' in dbg and 'bannerBuilding_=true;logBuildBanner();bannerBuilding_=false;' in dbg
dsha=extract(window,'QString EcuLoggerWindow::definitionXmlSha() const')
assert 'sourceShas_.value(d->source)' in dsha and 'QCryptographicHash' not in dsha
assert 'sourceShas_.insert(file,xmlFileSha(file));' in ssrc
# Review S07: the cycle number stays primary; both stamps when they differ;
# cycles without a CSV row are marked.
cs=extract(window,'void EcuLoggerWindow::captureSession(')
assert 'st=' in cs and 'nocsv' in cs and 'recording()&&skipCsvCycle_' in cs
# Review S08: ms/cycle uses the accumulated duration of completed cycles.
assert 'statsCycleNs_+=elapsed;' in extract(window,'void EcuLoggerWindow::finishCycleTiming(')
assert 'statsCycleNs_/1e6/cycles_' in window
assert 'cycles_=reqs_=statsCycleNs_=0;' in window
# Review S04: the debug log sink is owned exclusively and the final flush is
# checked and latched.
dbgsrc=(root/'ecu_logger_debuglog.h').read_text()
assert 'std::unique_ptr<DebugLogSink> sink_;' in dbgsrc
assert 'DebugLog(const DebugLog &) = delete;' in dbgsrc
assert 'virtual bool close() = 0;' in dbgsrc
assert 'if(!ok)failed_=true;' in dbgsrc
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

# Settings centralization: Files page replaced by Logger / Log Viewer pages
# that write the shared stores directly.
logger_page=extract(settings,'QVBoxLayout *Settings::create_logger_page(')
viewer_page=extract(settings,'QVBoxLayout *Settings::create_log_viewer_page(')
assert 'create_files_config_page' not in settings and 'create_ui_config_page' not in settings
for key in ('openFullSize','autoConnect','autoRecord','batchPolling','csvPattern','absoluteTime',
            'debugLog','display/font','display/size','display/value','display/console',
            'display/columns','display/extrema','app_settings::loggerIniFile','Restore Defaults'):
    assert key in logger_page,key
assert 'OBD / SSM logger definitions' in logger_page and 'SUBUDS logger definitions' in logger_page
assert 'restart polling (Stop/Start)' in logger_page and 'logger_files' in logger_page and 'subuds_files' in logger_page
assert 'romraider_logger_definition_file' in logger_page and 'subuds_logger_definition_files' in logger_page
for key in ('graph/labelSize','graph/traces','graph/sort','log_custom_tables_file','log_tables_path',
            'log_templates::Catalog','Restore Defaults','config_files_directory'):
    assert key in viewer_page,key
assert 'logger_files' not in extract(settings,'QVBoxLayout *Settings::create_folders_page(')
assert 'subuds_files' not in extract(settings,'QVBoxLayout *Settings::create_folders_page(')
sv=extract(settings,'void Settings::save_logger_settings(')
for key in ('openFullSize','autoConnect','autoRecord','batchPolling','csvPattern','absoluteTime',
            'debugLog','display/font','display/size','display/value','display/console',
            'display/columns','display/extrema'):
    assert f'setValue("{key}"' in sv,key
svv=extract(settings,'void Settings::save_log_viewer_settings(')
assert 'app_settings::logViewerSettings' in svv and 'graph/labelSize' in svv and 'graph/traces' in svv and 'graph/sort' in svv
save_cfg=extract(settings,'int Settings::save_config_file(')
assert 'save_logger_settings();' in save_cfg and 'save_log_viewer_settings();' in save_cfg
assert 'void EcuLogViewer::reloadSettings()' in (root/'ecu_log_viewer.cpp').read_text()
assert 'void LoggerGraph::refreshSettings()' in (root/'ecu_logger_graph.cpp').read_text()
assert 'applyStoredPreferences()' in extract(menu,'void MainWindow::show_preferences_window(')
assert 'reloadSettings()' in extract(menu,'void MainWindow::show_preferences_window(')
assert 'setSettingsOpener([this] { show_preferences_window(SettingsPageLogger); })' in main
print('PASS: settings centralization source guards (Files removed, shared stores, apply wiring)')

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
