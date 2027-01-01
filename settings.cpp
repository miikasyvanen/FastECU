#include "settings.h"
#include "app_settings.h"
#include "ecu_log_templates.h"
#include "appearance.h"
#include <QApplication>
#include <QComboBox>
#include <QFormLayout>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QSettings>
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

    ui->appearance_page->setLayout(create_appearance_page(configValues));
    ui->logger_page->setLayout(create_logger_page(configValues));
    QWidget *logViewerPage = new QWidget(ui->pages_widget);
    logViewerPage->setLayout(create_log_viewer_page());
    ui->pages_widget->addWidget(logViewerPage);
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

void Settings::setCurrentPage(int page)
{
    ui->list_widget->setCurrentRow(page);
}

int Settings::save_config_file()
{
    save_logger_settings();
    save_log_viewer_settings();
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

// The Logger page writes the very same ecu_logger.ini the logger window
// opened from the current profile folder; nothing is duplicated or migrated.
void Settings::save_logger_settings()
{
    QSettings prefs(app_settings::loggerIniFile(configValues->logger_file), QSettings::IniFormat);
    prefs.setValue("openFullSize", logger_full_check->isChecked());
    prefs.setValue("autoConnect", logger_auto_connect_check->isChecked());
    prefs.setValue("autoRecord", logger_auto_write_check->isChecked());
    prefs.setValue("batchPolling", logger_batch_check->isChecked());
    prefs.setValue("csvPattern", csv_pattern_edit->text());
    prefs.setValue("absoluteTime", logger_absolute_check->isChecked());
    prefs.setValue("debugLog", logger_debug_check->isChecked());
    prefs.setValue("display/font", logger_font_combo->currentFont().family());
    prefs.setValue("display/size", logger_size_spin->value());
    prefs.setValue("display/value", gauge_value_spin->value());
    prefs.setValue("display/console", console_size_spin->value());
    prefs.setValue("display/columns", gauge_columns_spin->value());
    prefs.setValue("display/extrema", gauge_extrema_check->isChecked());
    prefs.sync();
}

void Settings::save_log_viewer_settings()
{
    QSettings *viewer_store = app_settings::logViewerSettings(this, configValues->config_files_directory);
    viewer_store->setValue("graph/labelSize", graph_label_spin->value());
    viewer_store->setValue("graph/traces", graph_traces_spin->value());
    viewer_store->setValue("graph/sort", graph_sort_combo->currentIndex());
    viewer_store->sync();
    delete viewer_store;
}

QVBoxLayout *Settings::create_logger_page(FileActions::ConfigValuesStructure *configValues)
{
    QSettings prefs(app_settings::loggerIniFile(configValues->logger_file), QSettings::IniFormat);

    QGroupBox *general_group = new QGroupBox(tr("General"));
    QVBoxLayout *general_layout = new QVBoxLayout(general_group);
    logger_full_check = new QCheckBox(tr("Open full size logger"));
    logger_full_check->setObjectName("loggerOpenFullSize");
    logger_full_check->setChecked(prefs.value("openFullSize", true).toBool());
    logger_auto_connect_check = new QCheckBox(tr("Auto connect on start"));
    logger_auto_connect_check->setObjectName("loggerAutoConnect");
    logger_auto_connect_check->setChecked(prefs.value("autoConnect", false).toBool());
    logger_auto_write_check = new QCheckBox(tr("Auto write log on start"));
    logger_auto_write_check->setObjectName("loggerAutoWrite");
    logger_auto_write_check->setChecked(prefs.value("autoRecord", false).toBool());
    logger_batch_check = new QCheckBox(tr("Batch Polling"));
    logger_batch_check->setObjectName("loggerBatchPolling");
    logger_batch_check->setToolTip(tr("Batch SSM addresses or up to six SSM4 DIDs per controller (default). "
        "Disable to read one address per request, for example to compare SSM polling speed. "
        "SUBUDS reads its batched 22 request by protocol design and is not affected."));
    logger_batch_check->setChecked(app_settings::batchPolling(prefs));
    general_layout->addWidget(logger_full_check);
    general_layout->addWidget(logger_auto_connect_check);
    general_layout->addWidget(logger_auto_write_check);
    general_layout->addWidget(logger_batch_check);
    QHBoxLayout *delay_row = new QHBoxLayout;
    QLabel *delay_label = new QLabel(tr("Delay after reply"));
    subuds_interval = new QSpinBox;
    subuds_interval->setObjectName("subudsInterval");
    subuds_interval->setRange(10, 1000);
    subuds_interval->setSuffix(tr(" ms"));
    subuds_interval->setValue(configValues->subuds_poll_interval_ms);
    delay_row->addWidget(delay_label);
    delay_row->addWidget(subuds_interval);
    delay_row->addStretch(1);
    general_layout->addLayout(delay_row);

    QGroupBox *logger_definitions_group = new QGroupBox(tr("OBD / SSM logger definitions"));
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
    QVBoxLayout *logger_definitions_layout = new QVBoxLayout;
    logger_definitions_layout->addWidget(logger_files);
    logger_definitions_layout->addLayout(loggerActions);
    logger_definitions_group->setLayout(logger_definitions_layout);

    auto *subuds = new QGroupBox(tr("SUBUDS logger definitions / SSM4"));
    auto *layout = new QVBoxLayout(subuds);
    subuds_files = new QListWidget;
    subuds_files->setObjectName("subudsFiles");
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
    layout->addLayout(actions);

    auto *definitions_note = new QLabel(tr("Definitions are reloaded after the adapter is released; the order of the "
        "list is the selection order. XML processing stays unchanged."));
    definitions_note->setWordWrap(true);

    QGroupBox *recording_group = new QGroupBox(tr("Recording"));
    QVBoxLayout *recording_layout = new QVBoxLayout(recording_group);
    QHBoxLayout *pattern_row = new QHBoxLayout;
    pattern_row->addWidget(new QLabel(tr("CSV name")));
    csv_pattern_edit = new QLineEdit(prefs.value("csvPattern", "fastecu_logger_{time}").toString());
    csv_pattern_edit->setObjectName("loggerCsvPattern");
    csv_pattern_edit->setMaxLength(90);
    pattern_row->addWidget(csv_pattern_edit, 1);
    recording_layout->addLayout(pattern_row);
    recording_layout->addWidget(new QLabel(tr("Tokens: {time}, {ecu}, {cal}, {protocol}. Timestamp is always included.")));
    logger_absolute_check = new QCheckBox(tr("Absolute CSV time (HH:mm:ss.zzz)"));
    logger_absolute_check->setObjectName("loggerAbsoluteTime");
    logger_absolute_check->setToolTip(tr("Applies to the next recording; the time format of a CSV being written never changes."));
    logger_absolute_check->setChecked(prefs.value("absoluteTime", false).toBool());
    recording_layout->addWidget(logger_absolute_check);
    logger_debug_check = new QCheckBox(tr("Debug log"));
    logger_debug_check->setObjectName("loggerDebugLog");
    logger_debug_check->setToolTip(tr("Write timing and events to fastecu_debug_*.log and full VIN replies "
        "and recorded RAW samples to .log.trace in the datalog folder. The trace grows "
        "until logging ends. Check free disk space and review identifiers before sharing."));
    logger_debug_check->setChecked(prefs.value("debugLog", false).toBool());
    recording_layout->addWidget(logger_debug_check);
    auto *debug_note = new QLabel(tr("Enabling the debug log during an active session captures the RAW trace only from "
        "this point on; restart polling (Stop/Start) to capture the RAW trace from the beginning "
        "of the session."));
    debug_note->setObjectName("loggerDebugNote");
    debug_note->setWordWrap(true);
    recording_layout->addWidget(debug_note);

    QGroupBox *display_group = new QGroupBox(tr("Appearance"));
    QFormLayout *display_layout = new QFormLayout(display_group);
    const auto app_font = QApplication::font();
    const auto fixed_font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    logger_font_combo = new QFontComboBox;
    logger_font_combo->setObjectName("loggerFont");
    logger_font_combo->setCurrentFont(QFont(prefs.value("display/font", app_font.family()).toString()));
    const auto spin = [this](const char *name, int low, int high, int current) {
        auto *field = new QSpinBox;
        field->setObjectName(name);
        field->setRange(low, high);
        field->setValue(qBound(low, current, high));
        return field;
    };
    logger_size_spin = spin("loggerSize", 8, 28, prefs.value("display/size", app_font.pointSize()).toInt());
    gauge_value_spin = spin("gaugeValueSize", 10, 72, prefs.value("display/value", 24).toInt());
    gauge_columns_spin = spin("gaugeColumns", 1, 8, prefs.value("display/columns", 3).toInt());
    console_size_spin = spin("loggerConsoleSize", 8, 32, prefs.value("display/console", fixed_font.pointSize()).toInt());
    gauge_extrema_check = new QCheckBox(tr("Show minimum and maximum on gauges"));
    gauge_extrema_check->setObjectName("loggerExtrema");
    gauge_extrema_check->setChecked(prefs.value("display/extrema", true).toBool());
    display_layout->addRow(tr("Logger font:"), logger_font_combo);
    display_layout->addRow(tr("Font size (pt):"), logger_size_spin);
    display_layout->addRow(tr("Gauge value size (pt):"), gauge_value_spin);
    display_layout->addRow(tr("Gauge columns:"), gauge_columns_spin);
    display_layout->addRow(tr("Console size (pt):"), console_size_spin);
    display_layout->addRow(QString(), gauge_extrema_check);

    QVBoxLayout *logger_layout = new QVBoxLayout;
    logger_layout->addWidget(general_group);
    logger_layout->addWidget(logger_definitions_group);
    logger_layout->addWidget(subuds);
    logger_layout->addWidget(definitions_note);
    logger_layout->addWidget(recording_group);
    logger_layout->addWidget(display_group);
    QHBoxLayout *restore_row = new QHBoxLayout;
    restore_row->addStretch(1);
    auto *restore = new QPushButton(tr("Restore Defaults"));
    restore->setObjectName("loggerRestoreDefaults");
    restore->setToolTip(tr("Resets the logger options on this page. Definitions, profiles, selected "
        "parameters and scheme history are never removed."));
    connect(restore, &QPushButton::clicked, this, [this, app_font, fixed_font] {
        logger_full_check->setChecked(true);
        logger_auto_connect_check->setChecked(false);
        logger_auto_write_check->setChecked(false);
        logger_batch_check->setChecked(true);
        csv_pattern_edit->setText("fastecu_logger_{time}");
        logger_absolute_check->setChecked(false);
        logger_debug_check->setChecked(false);
        logger_font_combo->setCurrentFont(app_font);
        logger_size_spin->setValue(app_font.pointSize());
        gauge_value_spin->setValue(24);
        gauge_columns_spin->setValue(3);
        console_size_spin->setValue(fixed_font.pointSize());
        gauge_extrema_check->setChecked(true);
    });
    restore_row->addWidget(restore);
    logger_layout->addLayout(restore_row);
    logger_layout->addStretch(1);

    auto *contents = new QWidget;
    contents->setLayout(logger_layout);
    auto *scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setWidget(contents);
    auto *page = new QVBoxLayout;
    page->setContentsMargins(0, 0, 0, 0);
    page->addWidget(scroll);
    return page;
}

QVBoxLayout *Settings::create_log_viewer_page()
{
    QSettings *viewer_store = app_settings::logViewerSettings(this, configValues->config_files_directory);

    QGroupBox *graph_group = new QGroupBox(tr("Graph"));
    QFormLayout *graph_layout = new QFormLayout(graph_group);
    const int standard_label_size = qMax(10, QApplication::font().pointSize());
    graph_label_spin = new QSpinBox;
    graph_label_spin->setObjectName("graphLabelSize");
    graph_label_spin->setRange(8, 28);
    graph_label_spin->setSuffix(tr(" pt"));
    graph_label_spin->setValue(viewer_store->value("graph/labelSize", standard_label_size).toInt());
    graph_traces_spin = new QSpinBox;
    graph_traces_spin->setObjectName("tracesPerPlot");
    graph_traces_spin->setRange(1, 10);
    graph_traces_spin->setSpecialValueText(tr("Separate"));
    graph_traces_spin->setToolTip(tr("Overlay consecutive checked channels on the same time axis, up to 10 per plot."));
    graph_traces_spin->setValue(viewer_store->value("graph/traces", 1).toInt());
    graph_sort_combo = new QComboBox;
    graph_sort_combo->setObjectName("channelSort");
    graph_sort_combo->addItems({tr("File order"), tr("Name A–Z"), tr("Name Z–A")});
    graph_sort_combo->setCurrentIndex(qBound(0, viewer_store->value("graph/sort", 0).toInt(), 2));
    graph_layout->addRow(tr("Label size:"), graph_label_spin);
    graph_layout->addRow(tr("Traces per plot:"), graph_traces_spin);
    graph_layout->addRow(tr("Parameter sorting:"), graph_sort_combo);
    auto *graph_note = new QLabel(tr("Applies to open Log Viewers immediately and to every newly opened one. "
        "The same controls in the Log Viewer keep writing to this storage."));
    graph_note->setWordWrap(true);
    graph_layout->addRow(graph_note);
    QHBoxLayout *viewer_restore_row = new QHBoxLayout;
    viewer_restore_row->addStretch(1);
    auto *viewer_restore = new QPushButton(tr("Restore Defaults"));
    viewer_restore->setObjectName("graphRestoreDefaults");
    viewer_restore->setToolTip(tr("Resets the graph options only. Custom grid template files and per-parameter "
        "graph scales are never removed."));
    connect(viewer_restore, &QPushButton::clicked, this, [this, standard_label_size] {
        graph_label_spin->setValue(standard_label_size);
        graph_traces_spin->setValue(1);
        graph_sort_combo->setCurrentIndex(0);
    });
    viewer_restore_row->addWidget(viewer_restore);
    graph_layout->addRow(viewer_restore_row);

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
            QDir::toNativeSeparators(log_tables_path->text()), tr("XML files (*.xml)"),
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

    QVBoxLayout *viewer_layout = new QVBoxLayout;
    viewer_layout->addWidget(graph_group);
    viewer_layout->addWidget(templates);
    viewer_layout->addStretch(1);

    auto *contents = new QWidget;
    contents->setLayout(viewer_layout);
    auto *scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setWidget(contents);
    auto *page = new QVBoxLayout;
    page->setContentsMargins(0, 0, 0, 0);
    page->addWidget(scroll);
    return page;
}

QVBoxLayout *Settings::create_appearance_page(FileActions::ConfigValuesStructure *configValues)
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
    QGroupBox *romraider_definitions_group = new QGroupBox(tr("RomRaider Definition Files"));

    QCheckBox *romraider_defs_enabled = new QCheckBox("Enabled");
    if (configValues->use_romraider_definitions == "enabled")
        romraider_defs_enabled->setChecked(true);
    connect(romraider_defs_enabled, SIGNAL(stateChanged(int)), this, SLOT(romraider_defs_enabled_checkbox(int)));

    romraider_definition_files_list = new QListWidget;
    romraider_definition_files_list->setObjectName("romRaiderDefinitionFiles");
    romraider_definition_files_list->setMaximumHeight(
        3 * (romraider_definition_files_list->fontMetrics().height() + 4)
        + 2 * romraider_definition_files_list->frameWidth());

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
    romraider_def_files_buttons_layout->addWidget(romraider_def_files_add_button);
    romraider_def_files_buttons_layout->addWidget(romraider_def_files_remove_button);

    QVBoxLayout *romraider_def_files_layout = new QVBoxLayout;
    romraider_def_files_layout->addWidget(romraider_defs_enabled);
    romraider_def_files_layout->addWidget(romraider_definition_files_list);
    romraider_def_files_layout->addLayout(romraider_def_files_buttons_layout);
    romraider_definitions_group->setLayout(romraider_def_files_layout);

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

    QVBoxLayout *ecuflash_def_layout = new QVBoxLayout;
    ecuflash_def_layout->addWidget(ecuflash_defs_enabled);
    ecuflash_def_layout->addLayout(ecuflash_def_dir_layout);
    ecuflash_def_dir_group->setLayout(ecuflash_def_layout);

    QVBoxLayout *layout = new QVBoxLayout;
    QLabel *description = new QLabel(tr("Firmware definition bases and FastECU profile folders. Browse changes the storage directory; Open opens the displayed folder without changing settings."));
    description->setWordWrap(true);
    layout->addWidget(description);
    layout->addWidget(romraider_definitions_group);
    layout->addWidget(ecuflash_def_dir_group);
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
    layout->addWidget(group, 1);
    QScrollArea *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    QWidget *contents = new QWidget;
    contents->setLayout(layout);
    scroll->setWidget(contents);
    QVBoxLayout *page = new QVBoxLayout;
    page->setContentsMargins(0, 0, 0, 0);
    page->addWidget(scroll, 1);
    return page;
}

void Settings::create_list_icons()
{
    QListWidgetItem *appearance_item = new QListWidgetItem(ui->list_widget);
    appearance_item->setIcon(QIcon(":/icons/preferences-system.png"));
    appearance_item->setText(tr("Appearance"));
    appearance_item->setSizeHint(QSize(64, 64));
    appearance_item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);

    QListWidgetItem *logger_item = new QListWidgetItem(ui->list_widget);
    logger_item->setIcon(QIcon(":/icons/utilities-system-monitor.png"));
    logger_item->setText(tr("Logger"));
    logger_item->setSizeHint(QSize(64, 64));
    logger_item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);

    QListWidgetItem *viewer_item = new QListWidgetItem(ui->list_widget);
    viewer_item->setIcon(QIcon(":/icons/open-log-file.png"));
    viewer_item->setText(tr("Log Viewer"));
    viewer_item->setSizeHint(QSize(64, 64));
    viewer_item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);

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
    if (!ecuflash_definition_dir.isEmpty()){
        configValues->ecuflash_definition_files_directory = ecuflash_definition_dir;
        ecuflash_def_dir_lineedit->clear();
        ecuflash_def_dir_lineedit->setText(configValues->ecuflash_definition_files_directory);
    }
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
    if (!calibration_dir.isEmpty()){
        configValues->calibration_files_directory = user_paths::directoryPath(calibration_dir, configValues->base_config_directory);
        ecu_cal_dir_lineedit->setText(QDir::toNativeSeparators(
            user_paths::absolutePath(configValues->calibration_files_directory, configValues->base_config_directory)));
    }
}

void Settings::set_log_files_dir()
{

    QString logfiles_dir = QFileDialog::getExistingDirectory(this, tr("Select logfiles directory"),
                                                             user_paths::absolutePath(log_files_dir_lineedit->text(), configValues->base_config_directory),
                                                             QFileDialog::ShowDirsOnly
                                                                 | QFileDialog::DontResolveSymlinks);


    qDebug() << "Selected path:" << logfiles_dir;
    if (!logfiles_dir.isEmpty()){
        configValues->datalog_files_directory = user_paths::directoryPath(logfiles_dir, configValues->base_config_directory);
        log_files_dir_lineedit->setText(QDir::toNativeSeparators(
            user_paths::absolutePath(configValues->datalog_files_directory, configValues->base_config_directory)));
    }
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
