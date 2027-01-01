// Behavioral harness for the central Settings dialog: it drives the real
// settings.cpp (with the production settings.ui through uic) against the two
// shared stores (ecu_logger.ini, log_viewer.ini) and a marker standing in for
// fastecu.cfg, then grabs a screenshot of every page. File IO of the real
// profile is replaced by fake/file_actions.h; nothing here ships in the app.
#include "settings.h"
#include "app_settings.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QFontDatabase>
#include <QTemporaryDir>

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>

static FileActions::ConfigValuesStructure makeConfig(const QString &root)
{
    FileActions::ConfigValuesStructure cv;
    QDir().mkpath(root + "config");
    QDir().mkpath(root + "logger");
    cv.base_config_directory = root;
    cv.config_files_directory = root + "config/";
    cv.definition_files_directory = root + "definitions/";
    cv.kernel_files_directory = root + "kernels/";
    cv.syslog_files_directory = root + "logs/";
    cv.calibration_files_directory = root + "calibrations/";
    cv.datalog_files_directory = root + "datalogs/";
    cv.logger_file = root + "logger/test.xml";
    cv.ecuflash_definition_files_directory = "EF/";
    cv.romraider_logger_definition_file = "A1.xml";
    cv.additional_logger_definition_files = QStringList{"A2.xml", "A3.xml"};
    cv.subuds_logger_definition_files = QStringList{"S1.xml"};
    cv.romraider_definition_files = QStringList{"R1.xml", "R2.xml"};
    cv.use_romraider_definitions = "enabled";
    cv.use_ecuflash_definitions = "enabled";
    cv.primary_definition_base = "romraider";
    cv.subuds_poll_interval_ms = 25;
    cv.theme = "dark";
    cv.table_palette = "clouds";
    return cv;
}

static QPushButton *buttonWithText(QWidget *root, const QString &text)
{
    for (auto *b : root->findChildren<QPushButton *>())
        if (b->text() == text)
            return b;
    return nullptr;
}

static QLineEdit *editWithText(QWidget *root, const QString &text)
{
    for (auto *e : root->findChildren<QLineEdit *>())
        if (e->text() == text)
            return e;
    return nullptr;
}

static QListWidget *listWithRow(QWidget *root, const QString &rowText)
{
    for (auto *l : root->findChildren<QListWidget *>())
        if (l->count() && l->item(0)->text() == rowText)
            return l;
    return nullptr;
}

int main(int argc, char **argv)
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    const QString shots = argc > 1 ? QString::fromLocal8Bit(argv[1])
                                   : QDir::currentPath();
    QDir().mkpath(shots);
    const auto appPointSize = QApplication::font().pointSize();
    const auto fixedPointSize = QFontDatabase::systemFont(QFontDatabase::FixedFont).pointSize();

    // ---- Phase A: the dialog loads every stored option from the shared stores.
    QTemporaryDir tmp1;
    assert(tmp1.isValid());
    const QString root1 = tmp1.path() + "/profile/";
    auto cv1 = makeConfig(root1);
    FileActions::markerDirectory = root1 + "config";
    {
        QSettings logger(root1 + "logger/ecu_logger.ini", QSettings::IniFormat);
        logger.setValue("openFullSize", false);
        logger.setValue("autoConnect", true);
        logger.setValue("autoRecord", true);
        logger.setValue("batchPolling", false);
        logger.setValue("csvPattern", "my_{cal}");
        logger.setValue("absoluteTime", true);
        logger.setValue("debugLog", true);
        logger.setValue("display/size", 13);
        logger.setValue("display/value", 30);
        logger.setValue("display/columns", 5);
        logger.setValue("display/console", 11);
        logger.setValue("display/extrema", false);
        logger.sync();
        QSettings viewer(root1 + "config/log_viewer.ini", QSettings::IniFormat);
        viewer.setValue("graph/labelSize", 12);
        viewer.setValue("graph/traces", 4);
        viewer.setValue("graph/sort", 2);
        viewer.sync();
    }
    Settings dlg(&cv1);
    auto *defs=dlg.findChild<QListWidget *>("romRaiderDefinitionFiles");
    assert(defs&&defs->count()==2&&defs->maximumHeight()<5*defs->fontMetrics().height());
    dlg.resize(960, 680);
    dlg.show();
    app.processEvents();
    auto *nav = dlg.findChild<QListWidget *>("list_widget");
    assert(nav && nav->count() == 4);
    assert(nav->item(0)->text() == "Appearance" && nav->item(1)->text() == "Logger"
        && nav->item(2)->text() == "Log Viewer" && nav->item(3)->text() == "Folders");
    const QStringList pageFiles = {"settings_page_appearance.png", "settings_page_logger.png",
                                   "settings_page_log_viewer.png", "settings_page_folders.png"};
    for (int page = 0; page < 4; ++page)
    {
        dlg.setCurrentPage(page);
        app.processEvents();
        assert(dlg.grab().save(shots + "/" + pageFiles[page]));
    }
    assert(dlg.findChild<QCheckBox *>("loggerOpenFullSize")->isChecked() == false);
    assert(dlg.findChild<QCheckBox *>("loggerAutoConnect")->isChecked());
    assert(dlg.findChild<QCheckBox *>("loggerAutoWrite")->isChecked());
    assert(dlg.findChild<QCheckBox *>("loggerBatchPolling")->isChecked() == false);
    assert(dlg.findChild<QLineEdit *>("loggerCsvPattern")->text() == "my_{cal}");
    assert(dlg.findChild<QCheckBox *>("loggerAbsoluteTime")->isChecked());
    assert(dlg.findChild<QCheckBox *>("loggerDebugLog")->isChecked());
    assert(dlg.findChild<QSpinBox *>("loggerSize")->value() == 13);
    assert(dlg.findChild<QSpinBox *>("gaugeValueSize")->value() == 30);
    assert(dlg.findChild<QSpinBox *>("gaugeColumns")->value() == 5);
    assert(dlg.findChild<QSpinBox *>("loggerConsoleSize")->value() == 11);
    assert(dlg.findChild<QCheckBox *>("loggerExtrema")->isChecked() == false);
    assert(dlg.findChild<QSpinBox *>("subudsInterval")->value() == 25);
    assert(dlg.findChild<QSpinBox *>("graphLabelSize")->value() == 12);
    assert(dlg.findChild<QSpinBox *>("tracesPerPlot")->value() == 4);
    assert(dlg.findChild<QComboBox *>("channelSort")->currentIndex() == 2);
    assert(dlg.findChild<QComboBox *>("applicationTheme")->currentData().toString() == "dark");
    assert(dlg.findChild<QComboBox *>("tablePalette")->currentData().toString() == "clouds");
    assert(dlg.findChild<QListWidget *>("loggerFiles")->count() == 3
        && dlg.findChild<QListWidget *>("loggerFiles")->item(0)->text() == "A1.xml");
    assert(dlg.findChild<QListWidget *>("subudsFiles")->count() == 1);
    assert(listWithRow(&dlg, "R1.xml"));
    assert(dlg.findChild<QLabel *>("loggerDebugNote"));
    std::cout << "PASS settings dialog loads Logger and Log Viewer stores\n";

    // ---- Phase B: edits + definition list editing are committed to the
    // shared stores and the cfg fields on close.
    dlg.findChild<QCheckBox *>("loggerAutoConnect")->setChecked(false);
    dlg.findChild<QCheckBox *>("loggerBatchPolling")->setChecked(true);
    dlg.findChild<QCheckBox *>("loggerDebugLog")->setChecked(false);
    dlg.findChild<QLineEdit *>("loggerCsvPattern")->setText("next");
    dlg.findChild<QSpinBox *>("gaugeColumns")->setValue(4);
    dlg.findChild<QSpinBox *>("subudsInterval")->setValue(40);
    dlg.findChild<QSpinBox *>("tracesPerPlot")->setValue(6);
    dlg.findChild<QSpinBox *>("graphLabelSize")->setValue(16);
    dlg.findChild<QListWidget *>("loggerFiles")->setCurrentRow(1);
    buttonWithText(&dlg, "Make first")->click();
    assert(dlg.findChild<QListWidget *>("loggerFiles")->item(0)->text() == "A2.xml");
    dlg.findChild<QListWidget *>("subudsFiles")->takeItem(0);
    editWithText(&dlg, "EF/")->setText("EF2/");
    dlg.findChild<QComboBox *>("applicationTheme")->setCurrentIndex(
        dlg.findChild<QComboBox *>("applicationTheme")->findData("light"));
    dlg.accept();
    {
        QSettings logger(root1 + "logger/ecu_logger.ini", QSettings::IniFormat);
        assert(logger.value("autoConnect").toBool() == false);
        assert(logger.value("batchPolling").toBool());
        assert(logger.value("csvPattern").toString() == "next");
        assert(logger.value("absoluteTime").toBool()); // untouched, preserved
        assert(logger.value("debugLog").toBool() == false);
        assert(logger.value("display/columns").toInt() == 4);
        assert(logger.value("display/console").toInt() == 11);
        assert(logger.value("display/size").toInt() == 13);
        QSettings viewer(root1 + "config/log_viewer.ini", QSettings::IniFormat);
        assert(viewer.value("graph/traces").toInt() == 6);
        assert(viewer.value("graph/labelSize").toInt() == 16);
        assert(viewer.value("graph/sort").toInt() == 2);
        QSettings marker(root1 + "config/saved_state.ini", QSettings::IniFormat);
        assert(marker.value("loggerDef").toString() == "A2.xml");
        assert(marker.value("additionalDefs").toStringList() == QStringList({"A1.xml", "A3.xml"}));
        assert(marker.value("subudsDefs").toStringList().isEmpty());
        assert(marker.value("subudsInterval").toInt() == 40);
        assert(marker.value("ecuflashDir").toString() == "EF2/");
        assert(marker.value("romraiderDefs").toStringList() == QStringList({"R1.xml", "R2.xml"}));
        assert(marker.value("theme").toString() == "light");
        assert(marker.value("palette").toString() == "clouds");
    }
    std::cout << "PASS settings dialog saves Logger, Viewer and cfg stores on close\n";

    // ---- Phase C: the legacy "fastPoll" key keeps its meaning through the
    // dialog; a fresh profile defaults Batch Polling to on.
    QTemporaryDir tmp2;
    assert(tmp2.isValid());
    const QString root2 = tmp2.path() + "/profile/";
    auto cv2 = makeConfig(root2);
    {
        QSettings logger(root2 + "logger/ecu_logger.ini", QSettings::IniFormat);
        logger.setValue("fastPoll", false);
        logger.sync();
    }
    {
        Settings legacy(&cv2);
        assert(legacy.findChild<QCheckBox *>("loggerBatchPolling")->isChecked() == false);
        legacy.accept();
        QSettings logger(root2 + "logger/ecu_logger.ini", QSettings::IniFormat);
        assert(logger.value("batchPolling").toBool() == false);
    }
    QTemporaryDir tmp3;
    assert(tmp3.isValid());
    const QString root3 = tmp3.path() + "/profile/";
    auto cv3 = makeConfig(root3);
    {
        Settings fresh(&cv3);
        assert(fresh.findChild<QCheckBox *>("loggerBatchPolling")->isChecked());
        assert(fresh.findChild<QCheckBox *>("loggerOpenFullSize")->isChecked());
        fresh.accept();
    }
    std::cout << "PASS legacy fastPoll honoured and refreshed by the dialog\n";

    // ---- Phase D: Restore Defaults touches only the option widgets of its
    // own page and is committed by the existing close-and-save flow.
    QTemporaryDir tmp4;
    assert(tmp4.isValid());
    const QString root4 = tmp4.path() + "/profile/";
    auto cv4 = makeConfig(root4);
    {
        QSettings logger(root4 + "logger/ecu_logger.ini", QSettings::IniFormat);
        logger.setValue("autoConnect", true);
        logger.setValue("batchPolling", false);
        logger.setValue("csvPattern", "keep_{ecu}");
        logger.setValue("display/size", 13);
        logger.setValue("display/value", 30);
        logger.setValue("display/columns", 5);
        logger.setValue("display/extrema", false);
        logger.sync();
        QSettings viewer(root4 + "config/log_viewer.ini", QSettings::IniFormat);
        viewer.setValue("graph/labelSize", 12);
        viewer.setValue("graph/traces", 4);
        viewer.setValue("graph/sort", 2);
        viewer.sync();
    }
    {
        Settings dlg4(&cv4);
        dlg4.findChild<QPushButton *>("loggerRestoreDefaults")->click();
        assert(dlg4.findChild<QCheckBox *>("loggerAutoConnect")->isChecked() == false);
        assert(dlg4.findChild<QCheckBox *>("loggerBatchPolling")->isChecked());
        assert(dlg4.findChild<QLineEdit *>("loggerCsvPattern")->text() == "fastecu_logger_{time}");
        assert(dlg4.findChild<QSpinBox *>("loggerSize")->value() == appPointSize);
        assert(dlg4.findChild<QSpinBox *>("gaugeValueSize")->value() == 24);
        assert(dlg4.findChild<QSpinBox *>("gaugeColumns")->value() == 3);
        assert(dlg4.findChild<QSpinBox *>("loggerConsoleSize")->value() == fixedPointSize);
        assert(dlg4.findChild<QCheckBox *>("loggerExtrema")->isChecked());
        assert(dlg4.findChild<QSpinBox *>("subudsInterval")->value() == 25); // not a default target
        dlg4.findChild<QPushButton *>("graphRestoreDefaults")->click();
        assert(dlg4.findChild<QSpinBox *>("graphLabelSize")->value() == qMax(10, appPointSize));
        assert(dlg4.findChild<QSpinBox *>("tracesPerPlot")->value() == 1);
        assert(dlg4.findChild<QComboBox *>("channelSort")->currentIndex() == 0);
        dlg4.accept();
        QSettings logger(root4 + "logger/ecu_logger.ini", QSettings::IniFormat);
        assert(logger.value("autoConnect").toBool() == false);
        assert(logger.value("csvPattern").toString() == "fastecu_logger_{time}");
        assert(logger.value("display/value").toInt() == 24);
        assert(logger.value("display/extrema").toBool());
        QSettings viewer(root4 + "config/log_viewer.ini", QSettings::IniFormat);
        assert(viewer.value("graph/traces").toInt() == 1);
        assert(viewer.value("graph/sort").toInt() == 0);
    }
    std::cout << "PASS restore defaults resets only the page options it owns\n";
    std::cout << "PASS settings dialog page screenshots written to "
              << qPrintable(shots) << "\n";
    return 0;
}
