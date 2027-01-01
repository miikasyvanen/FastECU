#ifndef FAKE_FILE_ACTIONS_H
#define FAKE_FILE_ACTIONS_H
// Stand-in for the real file_actions.h used only by the settings dialog
// harness. It carries exactly the fields the Settings dialog reads or writes
// and records what save_config_file was handed into a marker ini, so the
// test can assert what the dialog committed without the real profile IO.
// The production file_actions.h is unchanged; this header is never part of
// the FastECU.pro build.
#include <QString>
#include <QStringList>
#include <QSettings>
#include <QWidget>

class FileActions : public QWidget
{
public:
    explicit FileActions(QWidget *parent = nullptr) : QWidget(parent) {}

    struct ConfigValuesStructure {
        QString logger_file;
        QString base_config_directory;
        QString config_files_directory;
        QString definition_files_directory;
        QString kernel_files_directory;
        QString syslog_files_directory;
        QString calibration_files_directory;
        QString datalog_files_directory;
        QString ecuflash_definition_files_directory;
        QString romraider_logger_definition_file;
        QString log_custom_tables_file;
        QString toolbar_iconsize = "32";
        QString theme = "system";
        QString table_palette = "default";
        QString use_romraider_definitions = "disabled";
        QString use_ecuflash_definitions = "disabled";
        QString primary_definition_base = "ecuflash";
        QStringList romraider_definition_files;
        QStringList additional_logger_definition_files;
        QStringList subuds_logger_definition_files;
        int subuds_poll_interval_ms = 10;
        bool portable_profile = false;
    };

    // Test hook: directory that receives the saved-state marker ini.
    static QString markerDirectory;

    ConfigValuesStructure *save_config_file(ConfigValuesStructure *values)
    {
        if (markerDirectory.isEmpty())
            return values;
        QSettings marker(markerDirectory + "/saved_state.ini", QSettings::IniFormat);
        marker.setValue("ecuflashDir", values->ecuflash_definition_files_directory);
        marker.setValue("loggerDef", values->romraider_logger_definition_file);
        marker.setValue("additionalDefs", values->additional_logger_definition_files);
        marker.setValue("subudsDefs", values->subuds_logger_definition_files);
        marker.setValue("subudsInterval", values->subuds_poll_interval_ms);
        marker.setValue("logTables", values->log_custom_tables_file);
        marker.setValue("calDir", values->calibration_files_directory);
        marker.setValue("datDir", values->datalog_files_directory);
        marker.setValue("romraiderDefs", values->romraider_definition_files);
        marker.setValue("useRomraider", values->use_romraider_definitions);
        marker.setValue("useEcuFlash", values->use_ecuflash_definitions);
        marker.setValue("primaryBase", values->primary_definition_base);
        marker.setValue("theme", values->theme);
        marker.setValue("palette", values->table_palette);
        marker.setValue("iconsize", values->toolbar_iconsize);
        marker.sync();
        return values;
    }
};

inline QString FileActions::markerDirectory;

#endif // FAKE_FILE_ACTIONS_H
