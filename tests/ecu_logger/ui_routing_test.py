#!/usr/bin/env python3
"""Check actual menu catalog, dispatcher, settings page order and path routing.
Static UI wiring checks; the native widget behavior requires Qt/Windows.
"""
from pathlib import Path
import re
import xml.etree.ElementTree as ET

root = Path(__file__).resolve().parents[2]
def read(path):
    return (root / path).read_text(encoding='utf-8')
def method(source, signature):
    i = source.index(signature)
    return source[i:source.index('\n}', i) + 2]

count = 0
def check(condition, message):
    global count
    assert condition, message
    count += 1

menu = ET.parse(root / 'config/menu.cfg').find('ecu_menu_definitions')
items = [x for x in menu.iter('menuitem') if x.get('id') != 'separator']
ids = [x.get('id') for x in items]
retired = {'connect_to_ecu', 'disconnect_from_ecu', 'toggle_realtime', 'log_to_file', 'setlogviews'}
check(not retired.intersection(ids), 'old logger actions remain in main menu')
check(ids.count('open_logger') == 1, 'single logger action')
check(len(ids) == len(set(ids)), 'unique action IDs')
ecu = menu.find("menu[@name='Ecu']")
check([x.get('id') for x in ecu.findall('menuitem') if x.get('id') != 'separator'] ==
      ['open_logger', 'ecu_open_log_file', 'read_rom_from_ecu', 'test_write_rom_to_ecu', 'write_rom_to_ecu'], 'ECU menu entries')
file_log = menu.find("menu[@name='File']/menuitem[@id='open_log_file']")
ecu_log = ecu.find("menuitem[@id='ecu_open_log_file']")
for item in (file_log, ecu_log):
    check(item is not None and item.get('name') == 'Open Log File' and
          item.get('checkable') == 'false', 'offline log viewer entry')
check(file_log.get('toolbar') == 'false', 'no duplicate File toolbar button')
toolbar = [x.get('id') for x in items if x.get('toolbar') == 'true']
pos = toolbar.index('open_logger')
check(toolbar[pos:pos+3] == ['open_logger', 'ecu_open_log_file', 'read_rom_from_ecu'],
      'log viewer button between logger and ECU read')
log_icon = ecu_log.get('icon').removeprefix(':/')
check(file_log.get('icon') == ecu_log.get('icon') and (root / log_icon).is_file() and
      log_icon in [x.text for x in ET.parse(root / 'icons.qrc').iter('file')], 'embedded log viewer icon')
entry = ecu.find("menuitem[@id='open_logger']")
check(entry.get('name') == 'Open logger' and entry.get('checkable') == 'false', 'open-only label and action state')
check(entry.get('toolbar') == 'true' and entry.get('shortcut') == 'F3', 'single toolbar action and F3')
check(not {'F4', 'Space', 'Ctrl+L'}.intersection(x.get('shortcut') for x in items), 'retired shortcuts')
check(len([x for x in items if x.get('shortcut') == 'F3']) == 1, 'no F3 ambiguity')
check(menu.find("menu[@name='View']") is None, 'no empty duplicated View menu')
icon = entry.get('icon').removeprefix(':/')
check(icon in [x.text for x in ET.parse(root / 'icons.qrc').iter('file')] and (root / icon).is_file(), 'embedded logger icon')
main, actions, header = map(read, ['mainwindow.cpp', 'menu_actions.cpp', 'mainwindow.h'])
dispatch = method(actions, 'void MainWindow::menu_action_triggered(')
check(re.search(r'if \(action == "open_logger"\)\s*\{\s*show_ecu_logger\(\);\s*return;\s*\}', dispatch), 'open-only dispatcher')
route = 'if (action == "open_log_file" || action == "ecu_open_log_file")'
check(dispatch.index('if (terminal_active || terminal_requested)') < dispatch.index(route),
      'log file action respects main window guards')
check(dispatch.split(route, 1)[1].split('return;', 1)[0].split() ==
      '{ EcuLogViewer::openFile(configValues->datalog_files_directory, this, configValues->config_files_directory, configValues->log_custom_tables_file, [this] { show_preferences_window(SettingsPageLogViewer); });'.split(),
      'direct offline route without logger startup')
open_log = method(read('ecu_log_viewer.cpp'), 'void EcuLogViewer::openFile(')
check(open_log.index('&QFileDialog::fileSelected') < open_log.index('new EcuLogViewer(') <
      open_log.index('viewer->load(path)'), 'only create a viewer after choosing a file')
check(not any('"'+x+'"' in dispatch for x in retired), 'no hidden retired dispatch')
check(dispatch.index('if (documentDialogActive || workspaceClosing)') < dispatch.index('action == "open_logger"'), 'workspace guard')
check(dispatch.index('if (terminal_active || terminal_requested)') < dispatch.index('action == "open_logger"'), 'terminal guard')
show = method(main, 'EcuLoggerWindow *MainWindow::show_ecu_logger(')
check('if (!ecuLoggerWindow)' in show and show.count('new EcuLoggerWindow(') == 1, 'reuse one logger window')
check('setAcquireGuard([this] { return logger_acquire_blocker(); })' in show, 'guard still installed')
check(not any(x in show for x in ['connectEcu(', 'disconnectEcu(', 'startPolling(', 'toggleRecording(', 'reset_connection(', 'release_serial_port']), 'no transport change on open')
check(not any(x in main+header+actions for x in ['set_realtime_state(', 'toggle_realtime(', 'toggle_log_to_file(', 'change_gauge_values(', 'change_digital_values(', 'change_switch_values(']), 'obsolete UI handlers removed')
check('logger_owns_transport()' in method(main, 'void MainWindow::sync_logger_state('), 'ownership UI state retained')
check('if (warn_logger_busy()) return 0;' in method(main, 'int MainWindow::start_ecu_operations('), 'ROM ownership guard retained')
check('if (warn_logger_busy()) return;' in method(actions, 'void MainWindow::show_terminal_window('), 'Terminal ownership guard retained')

settings = read('settings.cpp')
constructor = method(settings, 'Settings::Settings(')
logger = method(settings, 'QVBoxLayout *Settings::create_logger_page(')
viewer = method(settings, 'QVBoxLayout *Settings::create_log_viewer_page(')
folders = method(settings, 'QVBoxLayout *Settings::create_folders_page(')
nav = method(settings, 'void Settings::create_list_icons(')
stack = ET.parse(root/'settings.ui').find(".//widget[@name='pages_widget']")
check([p.get('name') for p in stack.findall('widget')] == ['appearance_page', 'logger_page'], 'appearance is first stacked page')
check(stack.find("property[@name='currentIndex']/number").text == '0', 'designer default page')
check(re.findall(r'->setText\(tr\("([^"]+)"\)\);', nav) == ['Appearance', 'Logger', 'Log Viewer', 'Folders'], 'sidebar order matches stack')
check(re.findall(r'SettingsPage(\w+) = (\d)', read('settings.h')) ==
      [('Appearance', '0'), ('Logger', '1'), ('LogViewer', '2'), ('Folders', '3')], 'page enum matches sidebar')
check('ui->list_widget->setCurrentRow(0);' in constructor and constructor.index('create_list_icons();') < constructor.index('setCurrentRow(0);'), 'select first page on open')
check('ui->pages_widget->addWidget(logViewerPage)' in constructor and 'ui->pages_widget->addWidget(foldersPage)' in constructor, 'viewer and folders appended after the designed pages')
check('ui->logger_page->setLayout(create_logger_page(configValues))' in constructor and 'ui->appearance_page->setLayout(create_appearance_page(configValues))' in constructor, 'correct page layouts')
check('setCurrentIndex(ui->list_widget->row(current))' in method(settings, 'void Settings::change_page('), 'page selection wiring')
check('setCurrentPage(int page)' in read('settings.h') and 'ui->list_widget->setCurrentRow(page);' in method(settings, 'void Settings::setCurrentPage('), 'direct page open for the logger route')
check(not any(x in settings for x in ['create_files_config_page', '"Files"']), 'Files section removed')
for field in ('logger_definitions_group', 'subuds', 'recording_group', 'display_group'):
    check(field in logger, 'logger page group '+field)
check(not any(x in logger for x in ['ecu_cal_dir_lineedit', 'log_files_dir_lineedit', 'calibration_files_directory', 'datalog_files_directory']), 'no internal path edits on Logger')
check('romraider_definitions_group' in folders and 'ecuflash_def_dir_group' in folders, 'RomRaider and EcuFlash definitions moved to Folders')
check(not any(x in folders for x in ['subuds_files', 'log_tables_path']), 'no logger or viewer settings on Folders')
check(not any(x in viewer for x in ['ecu_cal_dir_lineedit', 'romraider_definition_files_list']), 'no folder or firmware definition edits on Log Viewer')
check(re.findall(r'addFolder\(tr\("([^"]+)"\)', folders) == ['Profile root', 'Calibrations', 'Config', 'Definitions', 'Kernels', 'Datalogs', 'System logs', 'Portable settings'], 'one row per active internal location')
check('if (configValues->portable_profile)\n        addFolder(tr("Portable settings")' in folders, 'portable settings conditional')
check('value->setReadOnly(browse == nullptr);' in folders, 'only configured data directories editable')
check('connect(choose, &QPushButton::clicked, this, browse);' in folders, 'Browse invokes configured directory picker')
check('user_paths::absolutePath(value->text(), configValues->base_config_directory)' in folders, 'Open reads current displayed path')
opener = method(settings, 'static bool openExistingFolder(')
check('openExistingFolder(folder)' in folders and '!QFileInfo(folder).isDir()' in opener and '!QDir::isAbsolutePath(folder)' in opener, 'Open uses local existing absolute folder')
check('ShellExecuteW' in opener and 'QDir::toNativeSeparators(folder)' in opener and 'QDesktopServices::openUrl(QUrl::fromLocalFile(folder))' in opener, 'native Windows directory path and non-Windows fallback')
check('value->setText(QDir::toNativeSeparators(' in folders and 'browse ? path' not in folders, 'all directory fields display native separators')
check('choose->setEnabled(browse != nullptr)' in folders and folders.index('line->addWidget(choose);') > folders.index('if (browse)'), 'same Browse column for every row')
check('addFolder(tr("System logs"), configValues->syslog_files_directory, nullptr);' in folders and 'new SystemLogger(configValues->syslog_files_directory,' in main, 'System logs link and writer use same configured path')
check('QMessageBox::warning' in folders, 'invalid/open failed warning')
check('QDir::mkpath' not in folders and 'getExistingDirectory' not in folders, 'no implicit creation or browsing on Open')
save = method(settings, 'int Settings::save_config_file(')
for field, widget, slot, label in [('calibration_files_directory', 'ecu_cal_dir_lineedit', 'set_ecu_cal_dir', 'Calibrations'), ('datalog_files_directory', 'log_files_dir_lineedit', 'set_log_files_dir', 'Datalogs')]:
    check(f'{widget} = addFolder(tr("{label}"), configValues->{field}, &Settings::{slot});' in folders, label+' single field and browse wiring')
    picker = method(settings, 'void Settings::'+slot+'(')
    check('QFileDialog::getExistingDirectory' in picker and widget+'->text()' in picker, label+' browse starts at edited path')
    check(f'configValues->{field} = {widget}->text();' in save, label+' persistence unchanged')
check('configValues->ecuflash_definition_files_directory = ecuflash_def_dir_lineedit->text();' in save, 'EcuFlash unchanged')
check('configValues->romraider_logger_definition_file = logger_files->count() ? logger_files->item(0)->text()' in save,
      'first OBD / SSM XML retained for legacy users')
check('QFileDialog::getOpenFileNames' in method(settings, 'void Settings::set_romraider_logger_file(') and
      'logger_files->selectedItems()' in logger, 'multiple OBD / SSM files can be added and removed')
check('connect(this, &QDialog::finished, this, &Settings::save_config_file)' in constructor, 'save when settings closes')
window = read('ecu_logger_window.cpp')
cfg = ET.parse(root / 'config/fastecu.cfg')
actions = read('file_actions.cpp')
check(cfg.find(".//setting[@name='log_custom_tables_file']/value").get("data") == "", 'use Documents by default')
check('configValues->log_custom_tables_file =' in save and 'log_tables_path' in viewer, 'template chooser and persistence')
check('save_logger_settings();' in save and 'save_log_viewer_settings();' in save,
      'logger and viewer stores are saved with the dialog')
logger_save = method(settings, 'void Settings::save_logger_settings(')
check('app_settings::loggerIniFile(configValues->logger_file)' in logger_save and
      all(f'setValue("{k}"' in logger_save for k in
          ('openFullSize', 'autoConnect', 'autoRecord', 'batchPolling', 'csvPattern', 'absoluteTime', 'debugLog')),
      'logger page writes the shared ecu_logger.ini')
viewer_save = method(settings, 'void Settings::save_log_viewer_settings(')
check('app_settings::logViewerSettings' in viewer_save and 'graph/labelSize' in viewer_save and
      'graph/traces' in viewer_save and 'graph/sort' in viewer_save, 'viewer page writes the shared log_viewer.ini')
prefs = method(read('menu_actions.cpp'), 'void MainWindow::show_preferences_window(')
check('settings.setCurrentPage(page);' in prefs and 'void show_preferences_window(int page = 0)' in header,
      'settings page parameter with the Edit menu default')
check('ecuLoggerWindow->applyStoredPreferences();' in prefs and
      'reloadSettings()' in prefs, 'open logger and viewers re-read the stores after saving')
check('setSettingsOpener([this] { show_preferences_window(SettingsPageLogger); })' in show,
      'logger Settings route opens the central Settings on its Logger page')
check('settingsOpener_' in method(read('ecu_logger_menus.cpp'), 'void EcuLoggerWindow::createMenus(') and
      'tr("Settings")' in read('ecu_logger_menus.cpp'), 'Settings item opens the opener without a private dialog')
check('stream.writeAttribute("name", "log_custom_tables_file")' in actions and
      'reader.attributes().value("name").toUtf8() == "log_custom_tables_file"' in actions, 'template XML configuration round trip wiring')
check('setLogTablesFile(configValues->log_custom_tables_file)' in method(main, 'void MainWindow::refresh_logger_source('),
      'F3 receives the template location')
for key in ('additional_logger_definition_files', 'subuds_logger_definition_files', 'subuds_poll_interval_ms'):
    item = cfg.find(".//setting[@name='%s']" % key)
    check(item is not None, key + ' default present')
    check(key in actions and 'stream.writeAttribute("name", "' + key + '")' in actions and
          'reader.attributes().value("name").toUtf8() == "' + key + '"' in actions, key + ' read/write')
    check(key in method(settings, 'int Settings::save_config_file(') and
          key in method(main, 'void MainWindow::refresh_logger_source('), key + ' settings and logger wiring')
check('subuds_files->takeItem' in settings and 'QFileDialog::getOpenFileNames' in settings, 'SUBUDS list edits')
constructor = method(window, 'EcuLoggerWindow::EcuLoggerWindow(')
check(re.findall(r'new QPushButton\(tr\("([^"]+)"\),this\)', constructor) == ['Start','Stop','Start file log','Reset Data','Save full session'], 'logger and viewer buttons')
check('Open log...' not in constructor and 'start_->hide();stop_->hide();' in constructor and 'serial_' not in read('ecu_log_viewer.cpp'), 'offline viewer independent of adapter')
check('connect(start_,&QPushButton::clicked,this,[this]{connectEcu();});' in constructor, 'Start initializes ECU')
check('connect(stop_,&QPushButton::clicked,this,&EcuLoggerWindow::disconnectEcu);' in constructor, 'Stop releases owned adapter')
check('record_->setText(recording()?tr("End file log"):tr("Start file log"))' in window, 'single file log toggle')
check('connect_=new' not in constructor and 'disconnect_=new' not in constructor, 'no obsolete buttons')
check('stopRequested_' in method(window,'void EcuLoggerWindow::pollOne('), 'deferred explicit Stop on terminal reply')
print(f'PASS {count} menu and settings wiring assertions (source/XML, not native GUI)')
