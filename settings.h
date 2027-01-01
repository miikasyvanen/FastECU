#ifndef SETTINGS_H
#define SETTINGS_H

#include <QCheckBox>
#include <QComboBox>
#include <QDebug>
#include <QDialog>
#include <QDebug>
#include <QMainWindow>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QWidget>

#include <file_actions.h>

QT_BEGIN_NAMESPACE
namespace Ui
{
    class Settings;
}
QT_END_NAMESPACE
class QFontComboBox;

// Pages of the central Settings dialog, in sidebar order. The Logger page
// edits the same ecu_logger.ini the logger window uses, the Log Viewer page
// the same log_viewer.ini the viewers use (see app_settings.h).
enum SettingsPage
{
    SettingsPageAppearance = 0,
    SettingsPageLogger = 1,
    SettingsPageLogViewer = 2,
    SettingsPageFolders = 3
};

class Settings : public QDialog
{
    Q_OBJECT

public:
    explicit Settings(FileActions::ConfigValuesStructure *configValues, QWidget *parent = nullptr);
    ~Settings();

    void setCurrentPage(int page);

private slots:

private:
    Ui::Settings *ui;

    FileActions::ConfigValuesStructure *configValues;

    QLineEdit *ecuflash_def_dir_lineedit;
    QListWidget *logger_files;
    QListWidget *subuds_files;
    QSpinBox *subuds_interval;
    QLineEdit *log_tables_path;
    QLineEdit *ecu_cal_dir_lineedit;
    QLineEdit *log_files_dir_lineedit;

    QSpinBox *toolbar_iconsize_spinbox;

    QListWidget *romraider_definition_files_list;

    // Logger page: mirrors ecu_logger.ini (plus the SUBUDS delay in fastecu.cfg).
    QCheckBox *logger_full_check;
    QCheckBox *logger_auto_connect_check;
    QCheckBox *logger_auto_write_check;
    QCheckBox *logger_batch_check;
    QLineEdit *csv_pattern_edit;
    QCheckBox *logger_absolute_check;
    QCheckBox *logger_debug_check;
    QFontComboBox *logger_font_combo;
    QSpinBox *logger_size_spin;
    QSpinBox *gauge_value_spin;
    QSpinBox *gauge_columns_spin;
    QSpinBox *console_size_spin;
    QCheckBox *gauge_extrema_check;

    // Log Viewer page: mirrors log_viewer.ini.
    QSpinBox *graph_label_spin;
    QSpinBox *graph_traces_spin;
    QComboBox *graph_sort_combo;

    QVBoxLayout *create_appearance_page(FileActions::ConfigValuesStructure *configValues);
    QVBoxLayout *create_logger_page(FileActions::ConfigValuesStructure *configValues);
    QVBoxLayout *create_log_viewer_page();
    QVBoxLayout *create_folders_page();
    void create_list_icons();
    void change_page(QListWidgetItem *current, QListWidgetItem *previous);
    void set_ecuflash_def_dir();
    void set_romraider_logger_file();
    void set_ecu_cal_dir();
    void set_log_files_dir();
    void add_definition_files();
    void remove_definition_files();
    void save_logger_settings();
    void save_log_viewer_settings();

private slots:
    void ecuflash_defs_enabled_checkbox(int state);
    void romraider_defs_enabled_checkbox(int state);
    void romraider_as_primary_def_base_checkbox(int state);
    void toolbar_iconsize_value_changed(int value);
    int save_config_file();

};

#endif // SETTINGS_H
