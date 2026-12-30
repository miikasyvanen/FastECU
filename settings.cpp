#include "settings.h"
#include "ecu_log_templates.h"
#include "appearance.h"
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QPushButton>
#include <QDesktopServices>
#include <QUrl>
#include <QDir>
#include <QFileInfo>
#include <QFileDialog>
#include <QListWidget>
#include <QMessageBox>
#include "ui_settings.h"
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <shellapi.h>
#endif

// Pass a directory, not a file URL, to the Windows shell. Never fall back
// to the application working directory if the configured directory is invalid.
static bool openExistingFolder(const QString &folder)
{
    if (folder.isEmpty() || !QDir::isAbsolutePath(folder) || !QFileInfo(folder).isDir())
        return false;
#ifdef Q_OS_WIN
    const QString native = QDir::toNativeSeparators(folder);
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open",
        reinterpret_cast<LPCWSTR>(native.utf16()), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
#else
    return QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
#endif
}

Settings::Settings(FileActions::ConfigValuesStructure *configValues, QWidget *parent)
    : QDialog(parent),
    ui(new Ui::Settings)
{
    ui->setupUi(this);

    this->configValues = configValues;

    ui->list_widget->setViewMode(QListView::IconMode);
    ui->list_widget->setFlow(QListView::TopToBottom);
    ui->list_widget->setWrapping(false);
    ui->list_widget->setMovement(QListView::Static);
    ui->list_widget->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    ui->list_widget->setFixedWidth(112);
    ui->list_widget->setSpacing(10);

    ui->dir_page->setLayout(create_files_config_page(configValues));
    ui->ui_page->setLayout(create_ui_config_page(configValues));
    QWidget *foldersPage = new QWidget(ui->pages_widget);
    foldersPage->setLayout(create_folders_page());
    ui->pages_widget->addWidget(foldersPage);

    ui->save_button->hide();
    //connect(ui->save_button, SIGNAL (clicked()), this, SLOT (save_config_file()));

    connect(ui->close_button, SIGNAL (clicked()), this, SLOT (close()));

    connect(this, &QDialog::finished, this, &Settings::save_config_file);

    create_list_icons();
    ui->list_widget->setCurrentRow(0);

    QHBoxLayout *buttonsLayout = new QHBoxLayout;
    buttonsLayout->addStretch(1);


}

Settings::~Settings()
{
    delete ui;
}

int Settings::save_config_file()
{
    configValues->ecuflash_definition_files_directory = ecuflash_def_dir_lineedit->text();
    configValues->romraider_logger_definition_file = logger_files->count() ? logger_files->item(0)->text() : QString();
    configValues->additional_logger_definition_files.clear();
    for (int i = 1; i < logger_files->count(); ++i)
        configValues->additional_logger_definition_files.append(logger_files->item(i)->text());
    configValues->subuds_logger_definition_files.clear();
    for (int i = 0; i < subuds_files->count(); ++i)
        configValues->subuds_logger_definition_files.append(subuds_files->item(i)->text());
    configValues->subuds_poll_interval_ms = subuds_interval->value();
    const auto tables = QDir::fromNativeSeparators(log_tables_path->text());
    configValues->log_custom_tables_file = user_paths::samePath(tables, user_paths::logCustomTablesFile()) ? QString() : tables;
    configValues->calibration_files_directory = ecu_cal_dir_lineedit->text();
    configValues->datalog_files_directory = log_files_dir_lineedit->text();
    FileActions fileActions(this);
    if (!fileActions.save_config_file(configValues))
    {
        qWarning() << "FastECU settings were not saved";
        return 1;
    }
    return 0;
}

QVBoxLayout *Settings::create_files_config_page(FileActions::ConfigValuesStructure *configValues)
{
    QGroupBox *romraider_definitions_group = new QGroupBox(tr("RomRaider Definition Files"));

    QCheckBox *romraider_defs_enabled = new QCheckBox("Enabled");
    if (configValues->use_romraider_definitions == "enabled")
        romraider_defs_enabled->setChecked(true);
    connect(romraider_defs_enabled, SIGNAL(stateChanged(int)), this, SLOT(romraider_defs_enabled_checkbox(int)));

    romraider_definition_files_list = new QListWidget;

    for (int i = 0; i < configValues->romraider_definition_files.length(); i++)
    {
        new QListWidgetItem(configValues->romraider_definition_files.at(i), romraider_definition_files_list);
    }

    QCheckBox *romraider_as_primary_def_base = new QCheckBox("Use as primary");
    if (configValues->primary_definition_base == "romraider")
        romraider_as_primary_def_base->setChecked(true);
    connect(romraider_as_primary_def_base, SIGNAL(stateChanged(int)), this, SLOT(romraider_as_primary_def_base_checkbox(int)));

    QPushButton *romraider_def_files_add_button = new QPushButton;
    romraider_def_files_add_button->setFixedWidth(100);
    romraider_def_files_add_button->setText("Add");
    connect(romraider_def_files_add_button, &QAbstractButton::clicked, this, &Settings::add_definition_files);

    QPushButton *romraider_def_files_remove_button = new QPushButton;
    romraider_def_files_remove_button->setFixedWidth(100);
    romraider_def_files_remove_button->setText("Remove");
    connect(romraider_def_files_remove_button, &QAbstractButton::clicked, this, &Settings::remove_definition_files);

    QHBoxLayout *romraider_def_files_buttons_layout = new QHBoxLayout;
    romraider_def_files_buttons_layout->addWidget(romraider_as_primary_def_base);
    romraider_def_files_buttons_layout->addStretch(1);
    //romraider_def_files_buttons_layout->setAlignment(Qt::AlignRight);
    romraider_def_files_buttons_layout->addWidget(romraider_def_files_add_button);
    romraider_def_files_buttons_layout->addWidget(romraider_def_files_remove_button);

    QVBoxLayout *romraider_def_files_layout = new QVBoxLayout;
    romraider_def_files_layout->addWidget(romraider_defs_enabled);
    romraider_def_files_layout->addWidget(romraider_definition_files_list);
    romraider_def_files_layout->addLayout(romraider_def_files_buttons_layout);

    QCheckBox *ecuflash_defs_enabled = new QCheckBox("Enabled");
    if (configValues->use_ecuflash_definitions == "enabled")
        ecuflash_defs_enabled->setChecked(true);
    connect(ecuflash_defs_enabled, SIGNAL(stateChanged(int)), this, SLOT(ecuflash_defs_enabled_checkbox(int)));

    QGroupBox *ecuflash_def_dir_group = new QGroupBox(tr("EcuFlash Definition Files Directory"));
    ecuflash_def_dir_lineedit = new QLineEdit;
    ecuflash_def_dir_lineedit->setText(configValues->ecuflash_definition_files_directory);

    QPushButton *ecuflash_def_dir_browse_button = new QPushButton;
    ecuflash_def_dir_browse_button->setIcon(QIcon(":/icons/document-open.png"));
    connect(ecuflash_def_dir_browse_button, &QAbstractButton::clicked, this, &Settings::set_ecuflash_def_dir);

    QHBoxLayout *ecuflash_def_dir_layout = new QHBoxLayout;
    ecuflash_def_dir_layout->addWidget(ecuflash_def_dir_lineedit);
    ecuflash_def_dir_layout->addWidget(ecuflash_def_dir_browse_button);

    auto *romraider_logger_file_group = new QGroupBox(tr("OBD / SSM Logger Files (RomRaider)"));
    logger_files = new QListWidget;
    logger_files->setObjectName("loggerFiles");
    logger_files->setSelectionMode(QAbstractItemView::ExtendedSelection);
    logger_files->setMinimumHeight(72);
    logger_files->setMaximumHeight(110);
    if (!configValues->romraider_logger_definition_file.isEmpty())
        logger_files->addItem(configValues->romraider_logger_definition_file);
    logger_files->addItems(configValues->additional_logger_definition_files);
    auto *loggerActions = new QHBoxLayout;
    auto *addLogger = new QPushButton(tr("Add XML..."));
    auto *removeLogger = new QPushButton(tr("Remove"));
    auto *firstLogger = new QPushButton(tr("Make first"));
    connect(addLogger, &QPushButton::clicked, this, &Settings::set_romraider_logger_file);
    connect(removeLogger, &QPushButton::clicked, this, [this] {
        qDeleteAll(logger_files->selectedItems());
    });
    connect(firstLogger, &QPushButton::clicked, this, [this] {
        const int row = logger_files->currentRow();
        if (row <= 0) return;
        logger_files->insertItem(0, logger_files->takeItem(row));
        logger_files->setCurrentRow(0);
    });
    loggerActions->addWidget(addLogger);
    loggerActions->addWidget(removeLogger);
    loggerActions->addWidget(firstLogger);
    loggerActions->addStretch();

    QVBoxLayout *definition_layout = new QVBoxLayout;
    definition_layout->addLayout(romraider_def_files_layout);
    romraider_definitions_group->setLayout(definition_layout);

    QVBoxLayout *ecuflash_def_layout = new QVBoxLayout;
    ecuflash_def_layout->addWidget(ecuflash_defs_enabled);
    ecuflash_def_layout->addLayout(ecuflash_def_dir_layout);
    ecuflash_def_dir_group->setLayout(ecuflash_def_layout);

    QVBoxLayout *romraider_logger_layout = new QVBoxLayout;
    romraider_logger_layout->addWidget(logger_files);
    romraider_logger_layout->addLayout(loggerActions);
    romraider_logger_file_group->setLayout(romraider_logger_layout);

    QVBoxLayout *directory_layout = new QVBoxLayout;
    directory_layout->addWidget(romraider_definitions_group);
    directory_layout->addWidget(romraider_logger_file_group);
    auto *subuds = new QGroupBox(tr("SUBUDS Logger (ISO15765 CAN)"));
    auto *layout = new QVBoxLayout(subuds);
    subuds_files = new QListWidget;
    subuds_files->addItems(configValues->subuds_logger_definition_files);
    subuds_files->setMinimumHeight(60);
    subuds_files->setMaximumHeight(100);
    layout->addWidget(subuds_files);
    auto *actions = new QHBoxLayout;
    auto *add = new QPushButton(tr("Add XML..."));
    auto *remove = new QPushButton(tr("Remove"));
    connect(add, &QPushButton::clicked, this, [this] {
        const auto files = QFileDialog::getOpenFileNames(this, tr("SUBUDS definitions"), QString(), tr("XML files (*.xml)"));
        for (const auto &file : files)
            if (subuds_files->findItems(file, Qt::MatchExactly).isEmpty())
                subuds_files->addItem(file);
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        delete subuds_files->takeItem(subuds_files->currentRow());
    });
    actions->addWidget(add);
    actions->addWidget(remove);
    actions->addStretch();
    actions->addWidget(new QLabel(tr("Delay after reply")));
    subuds_interval = new QSpinBox;
    subuds_interval->setRange(10, 1000);
    subuds_interval->setSuffix(tr(" ms"));
    subuds_interval->setValue(configValues->subuds_poll_interval_ms);
    actions->addWidget(subuds_interval);
    layout->addLayout(actions);
    directory_layout->addWidget(subuds);

    auto *templates = new QGroupBox(tr("Log viewer grid templates (XML)"));
    auto *paths = new QHBoxLayout(templates);
    log_tables_path = new QLineEdit;
    log_tables_path->setObjectName("logTablesPath");
    log_tables_path->setReadOnly(true);
    connect(log_tables_path, &QLineEdit::textChanged, this, [this](const QString &path) {
        log_tables_path->setToolTip(path + "\n" + tr("Applies to newly opened log viewers."));
    });
    log_tables_path->setText(QDir::toNativeSeparators(user_paths::logCustomTablesFile(configValues->log_custom_tables_file)));
    paths->addWidget(log_tables_path, 1);
    auto *browse = new QPushButton(tr("Browse…"));
    auto *create = new QPushButton(tr("New…"));
    auto *reset = new QPushButton(tr("Default"));
    paths->addWidget(browse);
    paths->addWidget(create);
    paths->addWidget(reset);
    connect(reset, &QPushButton::clicked, this, [this] {
        log_tables_path->setText(QDir::toNativeSeparators(user_paths::logCustomTablesFile()));
    });
    connect(browse, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, tr("Select grid templates"),
            QDir::fromNativeSeparators(log_tables_path->text()), tr("XML files (*.xml)"));
        if (path.isEmpty()) return;
        log_templates::Catalog catalog(path);
        const auto error = catalog.read();
        if (!error.isEmpty()) {
            QMessageBox::warning(this, tr("Grid templates"), error);
            return;
        }
        log_tables_path->setText(QDir::toNativeSeparators(path));
    });
    connect(create, &QPushButton::clicked, this, [this] {
        auto path = QFileDialog::getSaveFileName(this, tr("New grid templates file"),
            QDir::fromNativeSeparators(log_tables_path->text()), tr("XML files (*.xml)"),
            nullptr, QFileDialog::DontConfirmOverwrite);
        if (path.isEmpty()) return;
        if (!path.endsWith(".xml", Qt::CaseInsensitive)) path += ".xml";
        if (user_paths::present(path)) {
            QMessageBox::information(this, tr("Grid templates"), tr("File already exists. Use Browse to select it."));
            return;
        }
        const auto error = log_templates::create(path);
        if (!error.isEmpty()) {
            QMessageBox::warning(this, tr("Grid templates"), error);
            return;
        }
        log_tables_path->setText(QDir::toNativeSeparators(path));
    });
    directory_layout->addWidget(templates);
    directory_layout->addWidget(ecuflash_def_dir_group);
    directory_layout->addStretch(1);

    auto *contents = new QWidget;
    contents->setLayout(directory_layout);
    auto *scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setWidget(contents);
    auto *page = new QVBoxLayout;
    page->setContentsMargins(0, 0, 0, 0);
    page->addWidget(scroll);
    return page;
}

QVBoxLayout *Settings::create_ui_config_page(FileActions::ConfigValuesStructure *configValues)
{
    QGroupBox *toolbar_group = new QGroupBox(tr("Toolbar settings"));
    QLabel *toolbar_iconsize_label = new QLabel("Toolbar icon size:");
    toolbar_iconsize_spinbox = new QSpinBox();
    toolbar_iconsize_spinbox->setValue(configValues->toolbar_iconsize.toInt());
    connect(toolbar_iconsize_spinbox, SIGNAL(valueChanged(int)), this, SLOT(toolbar_iconsize_value_changed(int)));

    QHBoxLayout *toolbar_layout = new QHBoxLayout;
    toolbar_layout->setAlignment(Qt::AlignLeft);
    toolbar_layout->addWidget(toolbar_iconsize_label);
    toolbar_layout->addWidget(toolbar_iconsize_spinbox);
    toolbar_group->setLayout(toolbar_layout);

    QVBoxLayout *ui_config_layout = new QVBoxLayout;
    QGroupBox *appearance_group = new QGroupBox(tr("Appearance"));
    QFormLayout *appearance_layout = new QFormLayout(appearance_group);
    QComboBox *theme = new QComboBox(appearance_group);
    theme->setObjectName("applicationTheme");
    theme->addItem(tr("System (default)"), QStringLiteral("system"));
    theme->addItem(tr("Light"), QStringLiteral("light"));
    theme->addItem(tr("Dark"), QStringLiteral("dark"));
    theme->setCurrentIndex(theme->findData(appearance::themeName(configValues->theme)));
    connect(theme, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [configValues, theme](int) { configValues->theme = theme->currentData().toString(); });
    QComboBox *palette = new QComboBox(appearance_group);
    palette->setObjectName("tablePalette");
    palette->addItem(tr("Default"), QStringLiteral("default"));
    palette->addItem(tr("Clouds"), QStringLiteral("clouds"));
    palette->setCurrentIndex(palette->findData(appearance::tablePaletteName(configValues->table_palette)));
    connect(palette, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [configValues, palette](int) { configValues->table_palette = palette->currentData().toString(); });
    appearance_layout->addRow(tr("Theme:"), theme);
    appearance_layout->addRow(tr("Table palette:"), palette);
    ui_config_layout->addWidget(appearance_group);
    ui_config_layout->addWidget(toolbar_group);
    ui_config_layout->addStretch(1);

    return ui_config_layout;
}

QVBoxLayout *Settings::create_folders_page()
{
    QVBoxLayout *layout = new QVBoxLayout;
    QLabel *description = new QLabel(tr("FastECU profile folders. Browse changes the storage directory; Open opens the displayed folder without changing settings."));
    description->setWordWrap(true);
    layout->addWidget(description);
    QGroupBox *group = new QGroupBox(tr("FastECU folders"));
    QFormLayout *rows = new QFormLayout(group);
    auto addFolder = [this, rows](const QString &name, const QString &path,
                                 void (Settings::*browse)()) -> QLineEdit * {
        QWidget *row = new QWidget;
        QHBoxLayout *line = new QHBoxLayout(row);
        line->setContentsMargins(0, 0, 0, 0);
        QLineEdit *value = new QLineEdit;
        value->setText(QDir::toNativeSeparators(
            user_paths::absolutePath(path, configValues->base_config_directory)));
        value->setReadOnly(browse == nullptr);
        line->addWidget(value, 1);
        QPushButton *choose = new QPushButton(tr("Browse..."));
        choose->setEnabled(browse != nullptr);
        if (browse)
            connect(choose, &QPushButton::clicked, this, browse);
        else
            choose->setToolTip(tr("Managed by the FastECU profile"));
        line->addWidget(choose);
        QPushButton *open = new QPushButton(tr("Open"));
        open->setIcon(QIcon(":/icons/document-open.png"));
        line->addWidget(open);
        connect(open, &QPushButton::clicked, this, [this, value] {
            const QString folder = user_paths::absolutePath(value->text(), configValues->base_config_directory);
            if (!openExistingFolder(folder))
                QMessageBox::warning(this, tr("Open folder"), tr("Cannot open directory: %1").arg(folder));
        });
        rows->addRow(name, row);
        return value;
    };
    addFolder(tr("Profile root"), configValues->base_config_directory, nullptr);
    ecu_cal_dir_lineedit = addFolder(tr("Calibrations"), configValues->calibration_files_directory, &Settings::set_ecu_cal_dir);
    addFolder(tr("Config"), configValues->config_files_directory, nullptr);
    addFolder(tr("Definitions"), configValues->definition_files_directory, nullptr);
    addFolder(tr("Kernels"), configValues->kernel_files_directory, nullptr);
    log_files_dir_lineedit = addFolder(tr("Datalogs"), configValues->datalog_files_directory, &Settings::set_log_files_dir);
    addFolder(tr("System logs"), configValues->syslog_files_directory, nullptr);
    if (configValues->portable_profile)
        addFolder(tr("Portable settings"), QDir(configValues->base_config_directory).filePath("settings"), nullptr);
    QScrollArea *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(group);
    layout->addWidget(scroll, 1);
    return layout;
}

void Settings::create_list_icons()
{
    QListWidgetItem *ui_config_item = new QListWidgetItem(ui->list_widget);
    ui_config_item->setIcon(QIcon(":/icons/preferences-system.png"));
    ui_config_item->setText(tr("UI"));
    ui_config_item->setSizeHint(QSize(64, 64));
    //uiConfigButton->setTextAlignment(Qt::AlignHCenter);
    ui_config_item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);

    QListWidgetItem *file_config_item = new QListWidgetItem(ui->list_widget);
    file_config_item->setIcon(QIcon(":/icons/document-open.png"));
    file_config_item->setText(tr("Files"));
    file_config_item->setSizeHint(QSize(64, 64));
    //fileConfigButton->setTextAlignment(Qt::AlignHCenter);
    file_config_item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);

    QListWidgetItem *folders_item = new QListWidgetItem(ui->list_widget);
    folders_item->setIcon(QIcon(":/icons/document-open.png"));
    folders_item->setText(tr("Folders"));
    folders_item->setSizeHint(QSize(64, 64));
    folders_item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);

    connect(ui->list_widget, &QListWidget::currentItemChanged, this, &Settings::change_page);
}

void Settings::change_page(QListWidgetItem *current, QListWidgetItem *previous)
{
    if (!current)
        current = previous;

    ui->pages_widget->setCurrentIndex(ui->list_widget->row(current));
}

void Settings::romraider_defs_enabled_checkbox(int state)
{
    if (state)
        configValues->use_romraider_definitions = "enabled";
    else
        configValues->use_romraider_definitions = "disabled";
}

void Settings::ecuflash_defs_enabled_checkbox(int state)
{
    if (state)
        configValues->use_ecuflash_definitions = "enabled";
    else
        configValues->use_ecuflash_definitions = "disabled";
}

void Settings::romraider_as_primary_def_base_checkbox(int state)
{
    if (state)
        configValues->primary_definition_base = "romraider";
    else
        configValues->primary_definition_base = "ecuflash";
}

void Settings::toolbar_iconsize_value_changed(int value)
{
    configValues->toolbar_iconsize = QString::number(value);
}

void Settings::set_ecuflash_def_dir()
{

    QString ecuflash_definition_dir = QFileDialog::getExistingDirectory(this, tr("Select EcuFlash definition directory"),
                                                                        configValues->ecuflash_definition_files_directory,
                                                                        QFileDialog::ShowDirsOnly
                                                                            | QFileDialog::DontResolveSymlinks);

    qDebug() << "Selected path:" << ecuflash_definition_dir;
    //if (!ecuflash_definition_dir.endsWith("/") && !ecuflash_definition_dir.endsWith("\\"))
    //    ecuflash_definition_dir.append("/");
    if (!ecuflash_definition_dir.isEmpty()){
        configValues->ecuflash_definition_files_directory = ecuflash_definition_dir;
        ecuflash_def_dir_lineedit->clear();
        ecuflash_def_dir_lineedit->setText(configValues->ecuflash_definition_files_directory);
    }
    //else
    //    QMessageBox::information(this, tr("EcuFlash definition directory"), "No directory selected");
}

void Settings::set_romraider_logger_file()
{
    const auto directory = logger_files->count() ? QFileInfo(logger_files->item(0)->text()).absolutePath()
                                                  : configValues->definition_files_directory;
    const auto files = QFileDialog::getOpenFileNames(this, tr("OBD / SSM logger definitions"), directory, tr("XML files (*.xml)"));
    for (const auto &file : files)
    {
        bool duplicate = false;
        for (int i = 0; i < logger_files->count(); ++i)
            if (user_paths::samePath(logger_files->item(i)->text(), file)) { duplicate = true; break; }
        if (!duplicate) logger_files->addItem(file);
    }
}

void Settings::set_ecu_cal_dir()
{

    QString calibration_dir = QFileDialog::getExistingDirectory(this, tr("Select calibrations directory"),
                                                                user_paths::absolutePath(ecu_cal_dir_lineedit->text(), configValues->base_config_directory),
                                                                QFileDialog::ShowDirsOnly
                                                                    | QFileDialog::DontResolveSymlinks);

    qDebug() << "Selected path:" << calibration_dir;
    //if (!calibration_dir.endsWith("/") && !calibration_dir.endsWith("\\"))
    //    calibration_dir.append("/");
    if (!calibration_dir.isEmpty()){
        configValues->calibration_files_directory = user_paths::directoryPath(calibration_dir, configValues->base_config_directory);
        ecu_cal_dir_lineedit->setText(QDir::toNativeSeparators(
            user_paths::absolutePath(configValues->calibration_files_directory, configValues->base_config_directory)));
    }
    //else
    //    QMessageBox::information(this, tr("Calibration directory"), "No directory selected");
}

void Settings::set_log_files_dir()
{

    QString logfiles_dir = QFileDialog::getExistingDirectory(this, tr("Select logfiles directory"),
                                                             user_paths::absolutePath(log_files_dir_lineedit->text(), configValues->base_config_directory),
                                                             QFileDialog::ShowDirsOnly
                                                                 | QFileDialog::DontResolveSymlinks);


    qDebug() << "Selected path:" << logfiles_dir;
    //if (!logfiles_dir.endsWith("/") && !logfiles_dir.endsWith("\\"))
    //    logfiles_dir.append("/");
    if (!logfiles_dir.isEmpty()){
        configValues->datalog_files_directory = user_paths::directoryPath(logfiles_dir, configValues->base_config_directory);
        log_files_dir_lineedit->setText(QDir::toNativeSeparators(
            user_paths::absolutePath(configValues->datalog_files_directory, configValues->base_config_directory)));
    }
    //else
    //    QMessageBox::information(this, tr("Logger files directory"), "No directory selected");
}

void Settings::add_definition_files()
{
    QString file_dir;

    QDir dir;
    if (configValues->romraider_definition_files.count() > 0){
        QFileInfo def_file_name(configValues->romraider_definition_files[configValues->romraider_definition_files.count() - 1]);
        QString def_file_dir = def_file_name.absoluteFilePath();
        file_dir.append(def_file_dir);
    }
    else
        file_dir.append(configValues->definition_files_directory);
    QString filename = QFileDialog::getOpenFileName(this, tr("Add RomRaider definition file"), file_dir, tr("RomRaider definition file (*.xml)"));

    if (!filename.isEmpty()){
        romraider_definition_files_list->addItem(filename);
        romraider_definition_files_list->update();
        configValues->romraider_definition_files.append(filename);
    }
    //else
    //    QMessageBox::information(this, tr("RomRaider definition file"), "No definition file selected");
}

void Settings::remove_definition_files()
{

    QList<QListWidgetItem*> items = romraider_definition_files_list->selectedItems();
    foreach(QListWidgetItem * item, items)
    {
        delete romraider_definition_files_list->takeItem(romraider_definition_files_list->row(item));
    }

    configValues->romraider_definition_files.clear();

    for(int i = 0; i < romraider_definition_files_list->count(); ++i)
    {
        configValues->romraider_definition_files.append(romraider_definition_files_list->item(i)->text());
    }
}
