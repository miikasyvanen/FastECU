#include "rom_checksum_profile.h"
#include "mainwindow.h"
#include "ecu_logger_window.h"
#include <QPushButton>
#include "appearance.h"
#include "ui_mainwindow.h"
#include <QSplashScreen>
#include <QCloseEvent>
#include <QStatusBar>
#include <QKeySequence>
#include <QItemSelectionModel>
#include <QSaveFile>
#include <QTextCursor>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <memory>
#include "serial_port_actions.h"

// J2534 entries are full driver names, not "port - description" pairs.
// Accept an old bare port name only when it identifies one list entry.
static int preferred_serial_port_index(const QStringList &ports, const QString &saved)
{
    if (saved.isEmpty())
        return -1;
    const int exact = ports.indexOf(saved);
    if (exact >= 0)
        return exact;
    if (saved.contains(" - "))
        return -1;
    int match = -1;
    for (int i = 0; i < ports.size(); ++i)
    {
        if (ports.at(i).startsWith(saved + " - "))
        {
            if (match >= 0)
                return -1;
            match = i;
        }
    }
    return match;
}

const QColor MainWindow::RED_LIGHT_OFF = QColor(96, 32, 32);
const QColor MainWindow::YELLOW_LIGHT_OFF = QColor(96, 96, 32);
const QColor MainWindow::GREEN_LIGHT_OFF = QColor(32, 96, 32);
const QColor MainWindow::RED_LIGHT_ON = QColor(255, 64, 64);
const QColor MainWindow::YELLOW_LIGHT_ON = QColor(223, 223, 64);
const QColor MainWindow::GREEN_LIGHT_ON = QColor(64, 255, 64);

MainWindow::MainWindow(QString peerAddress, QString peerPassword, QWidget *parent,
                       const QString &portableDirectory, bool externalResources)
    : QMainWindow(parent)
    , peerAddress(peerAddress)
    , peerPassword(peerPassword)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    qApp->installEventFilter(this);
    qRegisterMetaType<QVector<int> >("QVector<int>");

    int id = QFontDatabase::addApplicationFont(":/fonts/FastECU_bars.ttf");
    if (id >= 0)
    {
        QString family = QFontDatabase::applicationFontFamilies(id).at(0);
        QFont monospace(family);
    }

    QPixmap startUpSplashImage(":/images/startup_splash.jpg");
    int startUpSplashProgressBarValue = 0;

    startUpSplash = new QSplashScreen(startUpSplashImage);
    QVBoxLayout *startUpSplashLayout = new QVBoxLayout(startUpSplash);
    //startUpSplashLayout->setMargin(0);
    startUpSplashLayout->setSpacing(0);
    startUpSplashLayout->setAlignment(Qt::AlignBottom);
    startUpSplashLabel = new QLabel(QString("Starting FastECU..."));
    startUpSplashLabel->setStyleSheet("QLabel { background-color : black; color : white; }");
    startUpSplashLayout->addWidget(startUpSplashLabel);

    startUpSplashProgressBar = new QProgressBar();
    startUpSplashProgressBar->setMinimum(0);
    startUpSplashProgressBar->setMaximum(100);
    startUpSplashProgressBar->setValue(startUpSplashProgressBarValue);
    startUpSplashProgressBar->setFixedHeight(16);
    startUpSplashLayout->addWidget(startUpSplashProgressBar);
    //startUpSplash->setEnabled(false);
    startUpSplash->show();
    // Move splashscreen to the center of the screen
    QScreen *screen = QGuiApplication::primaryScreen();
    QRect  screenGeometry = screen->geometry();
    startUpSplash->move(screenGeometry.center() - startUpSplash->rect().center());
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);

    setSplashScreenProgress("Reading config files...", 10);
    fileActions = new FileActions();
    configValues = &fileActions->ConfigValuesStruct;
    configValues->portable_profile=!portableDirectory.isEmpty();
    configValues->external_resources=externalResources;
    if(configValues->portable_profile)configValues->app_base_config_directory=portableDirectory;
    fileActions->set_base_dirs(configValues);

    software_name = configValues->software_name;
    software_title = configValues->software_title;
    software_version = configValues->software_version;
    this->setWindowTitle(software_title + " " + software_version);

    QThread *syslog_thread = new QThread();
    syslogger = new SystemLogger(configValues->syslog_files_directory, software_name, software_version);
    syslogger->moveToThread(syslog_thread);
    QObject::connect(this, &MainWindow::LOG_E, syslogger, &SystemLogger::log_messages);
    QObject::connect(this, &MainWindow::LOG_W, syslogger, &SystemLogger::log_messages);
    QObject::connect(this, &MainWindow::LOG_I, syslogger, &SystemLogger::log_messages);
    QObject::connect(this, &MainWindow::LOG_D, syslogger, &SystemLogger::log_messages);
    QObject::connect(this, &MainWindow::enable_log_write_to_file, syslogger, &SystemLogger::enable_log_write_to_file);
    QObject::connect(syslogger, &SystemLogger::send_message_to_log_window, this, &MainWindow::send_message_to_log_window);
    QObject::connect(syslogger, &SystemLogger::finished, syslog_thread, &QThread::quit);
    QObject::connect(syslogger, &SystemLogger::finished, syslogger, &SystemLogger::deleteLater);
    QObject::connect(syslog_thread, &QThread::finished, syslog_thread, &QThread::deleteLater);
    QObject::connect(syslog_thread, &QThread::started, syslogger, &SystemLogger::run);
    syslog_thread->start();

#if defined Q_OS_UNIX
    emit LOG_D("Running on Linux Desktop ", true, false);
    //serialPort = serialPortLinux;
    serial_port_prefix = "/dev/";
#elif defined Q_OS_WIN32
    emit LOG_D("Running on Windows Desktop ", true, false);
    //serialPort = serialPortWindows;
    serial_port_prefix = "";
#endif

#if Q_PROCESSOR_WORDSIZE == 4
    emit LOG_D("32-bit executable", true, true);
#elif Q_PROCESSOR_WORDSIZE == 8
    emit LOG_D("64-bit executable", true, true);
#endif

    QObject::connect(fileActions, &FileActions::LOG_E, syslogger, &SystemLogger::log_messages);
    QObject::connect(fileActions, &FileActions::LOG_W, syslogger, &SystemLogger::log_messages);
    QObject::connect(fileActions, &FileActions::LOG_I, syslogger, &SystemLogger::log_messages);
    QObject::connect(fileActions, &FileActions::LOG_D, syslogger, &SystemLogger::log_messages);


    QObject::connect(calibrationTreeWidget, &CalibrationTreeWidget::LOG_E, syslogger, &SystemLogger::log_messages);
    QObject::connect(calibrationTreeWidget, &CalibrationTreeWidget::LOG_W, syslogger, &SystemLogger::log_messages);
    QObject::connect(calibrationTreeWidget, &CalibrationTreeWidget::LOG_I, syslogger, &SystemLogger::log_messages);
    QObject::connect(calibrationTreeWidget, &CalibrationTreeWidget::LOG_D, syslogger, &SystemLogger::log_messages);

    if (!fileActions->check_config_dirs(configValues))
        exit(1);
    emit enable_log_write_to_file(true);

    configValues = fileActions->read_config_file(configValues);
    if (!configValues)
        exit(1);
    // Expose the build version app-wide (QCoreApplication::applicationVersion)
    // so components such as the ECU Logger debug log can identify the recording.
    QCoreApplication::setApplicationVersion(configValues->software_version);
    appearance::setTablePalette(configValues->table_palette);
    appearance::applyTheme(configValues->theme);

    if(!fileActions->read_protocols_file(configValues))exit(1);
    emit LOG_D("ECU protocols read", true, true);
    emit LOG_D("Protocols ID: " + configValues->flash_protocol_selected_id + "/" + QString::number(configValues->flash_protocol_id.length()), true, true);

    if (configValues->flash_protocol_id.isEmpty())
    {
        QMessageBox::critical(this, tr("Protocols file"), tr("No vehicle protocols could be loaded."));
        exit(1);
    }
    bool protocolIndexValid = false;
    const int protocolIndex = configValues->flash_protocol_selected_id.toInt(&protocolIndexValid);
    if (!protocolIndexValid || protocolIndex < 0 || protocolIndex >= configValues->flash_protocol_id.length())
        configValues->flash_protocol_selected_id = "0";
    configValues->flash_protocol_selected_make = configValues->flash_protocol_make.at(configValues->flash_protocol_selected_id.toInt());
    configValues->flash_protocol_selected_mcu = configValues->flash_protocol_mcu.at(configValues->flash_protocol_selected_id.toInt());
    configValues->flash_protocol_selected_checksum = configValues->flash_protocol_checksum.at(configValues->flash_protocol_selected_id.toInt());
    configValues->flash_protocol_selected_model = configValues->flash_protocol_model.at(configValues->flash_protocol_selected_id.toInt());
    configValues->flash_protocol_selected_version = configValues->flash_protocol_version.at(configValues->flash_protocol_selected_id.toInt());
    configValues->flash_protocol_selected_protocol_name = configValues->flash_protocol_protocol_name.at(configValues->flash_protocol_selected_id.toInt());
    configValues->flash_protocol_selected_description = configValues->flash_protocol_description.at(configValues->flash_protocol_selected_id.toInt());
    //configValues->flash_protocol_selected_flash_transport = configValues->flash_protocol_flash_transport.at(configValues->flash_protocol_selected_id.toInt());
    //configValues->flash_protocol_selected_log_transport = configValues->flash_protocol_log_transport.at(configValues->flash_protocol_selected_id.toInt());
    configValues->flash_protocol_selected_log_protocol = configValues->flash_protocol_log_protocol.at(configValues->flash_protocol_selected_id.toInt());

    emit LOG_D(configValues->flash_protocol_selected_make, true, true);
    emit LOG_D(configValues->flash_protocol_selected_mcu, true, true);
    emit LOG_D(configValues->flash_protocol_selected_checksum, true, true);
    emit LOG_D(configValues->flash_protocol_selected_model, true, true);
    emit LOG_D(configValues->flash_protocol_selected_version, true, true);
    emit LOG_D(configValues->flash_protocol_selected_protocol_name, true, true);
    emit LOG_D(configValues->flash_protocol_selected_description, true, true);
    emit LOG_D(configValues->flash_protocol_selected_flash_transport, true, true);
    emit LOG_D(configValues->flash_protocol_selected_log_transport, true, true);
    emit LOG_D(configValues->flash_protocol_selected_log_protocol, true, true);
    emit LOG_D("ECU protocols set", true, true);

    QRect qrect = MainWindow::geometry();

    if (configValues->window_width != "maximized" && configValues->window_height != "maximized")
        this->setGeometry(qrect.x(), qrect.y(), configValues->window_width.toInt(), configValues->window_height.toInt());
    else
        this->setWindowState(Qt::WindowMaximized);

    setSplashScreenProgress("Preparing ROM definitions...", 10);
    if (!configValues->romraider_definition_files.length() && !configValues->ecuflash_definition_files_directory.length())
        QMessageBox::warning(this, tr("Ecu definition file"), "No definition file(s), use 'Settings' in 'Edit' menu to choose file(s)");

    setSplashScreenProgress("Preparing EcuFlash ROM definitions...", 10);
    fileActions->create_ecuflash_def_id_list(configValues);

    setSplashScreenProgress("Preparing RomRaider ROM definitions...", 10);
    fileActions->create_romraider_def_id_list(configValues);

    if (QDir(configValues->kernel_files_directory).exists()){
        QDir dir(configValues->kernel_files_directory);
        QStringList nameFilter("*.bin");
        QStringList txtFilesAndDirectories = dir.entryList(nameFilter);
        //emit LOG_D(txtFilesAndDirectories;
    }

    setSplashScreenProgress("Setting up menus...", 10);
    QSignalMapper *mapper = fileActions->read_menu_file(ui->menubar, ui->toolBar);
    if(!mapper)exit(1);
#if QT_VERSION >=0x060000
    connect(mapper, SIGNAL(mappedString(QString)), this, SLOT(menu_action_triggered(QString)));
#elif QT_VERSION >=0x050000
    connect(mapper, SIGNAL(mapped(QString)), this, SLOT(menu_action_triggered(QString)));
#endif
    // Register history actions if the bundled menu does not declare them.
    for (auto *menu : ui->menubar->findChildren<QMenu *>())
    {
        if (menu->title().remove('&') != QStringLiteral("Edit")) continue;
        const auto actions = menu->actions();
        QAction *before = actions.isEmpty() ? nullptr : actions.first();
        bool haveUndo = false, haveRedo = false;
        for (auto *action : actions)
        {
            haveUndo |= action->objectName() == "undo";
            haveRedo |= action->objectName() == "redo";
        }
        if (!haveUndo)
        {
            auto *undo = new QAction(tr("Undo ROM edit"), menu);
            undo->setObjectName("undo");
            undo->setShortcut(QKeySequence(QKeySequence::Undo));
            connect(undo, &QAction::triggered, this, [this]{ menu_action_triggered("undo"); });
            menu->insertAction(before, undo);
        }
        if (!haveRedo)
        {
            auto *redo = new QAction(tr("Redo ROM edit"), menu);
            redo->setObjectName("redo");
            redo->setShortcut(QKeySequence(QKeySequence::Redo));
            connect(redo, &QAction::triggered, this, [this]{ menu_action_triggered("redo"); });
            menu->insertAction(before, redo);
        }
        if (!haveUndo && !haveRedo) menu->insertSeparator(before);
        break;
    }


/*
    for (int i = 0; i < configValues->calibration_files.count(); i++)
    {
        QString filename = configValues->calibration_files.at(i);
        bool result = false;
        //emit LOG_D("Open file" << filename;
        //ecuCalDef[ecuCalDefIndex] = new FileActions::EcuCalDefStructure;
        result = open_calibration_file(filename);
        if (result)
        {
            configValues->calibration_files.removeAt(i);
            fileActions->saveConfigFile();
            i--;
        }
    }
    if(ecuCalDefIndex > 0)
    {
        const QModelIndex index = ui->calibrationFilesTreeWidget->selectionModel()->currentIndex();
        emit ui->calibrationFilesTreeWidget->clicked(index);
    }
*/
    //connect(ui->action_Preferences, SIGNAL(triggered()), this, SLOT(openPreferences()));
    connect(ui->calibrationFilesTreeWidget, SIGNAL(itemClicked(QTreeWidgetItem *,int)), this, SLOT(calibration_files_treewidget_item_selected(QTreeWidgetItem*)));
    connect(ui->calibrationFilesTreeWidget, &QTreeWidget::currentItemChanged, this,
        [this](QTreeWidgetItem *item, QTreeWidgetItem *) { calibration_files_treewidget_item_selected(item); });
    connect(ui->calibrationDataTreeWidget, SIGNAL(itemClicked(QTreeWidgetItem *,int)), this, SLOT(calibration_data_treewidget_item_selected(QTreeWidgetItem*)));
    connect(ui->calibrationDataTreeWidget, SIGNAL(itemExpanded(QTreeWidgetItem*)), this, SLOT(calibration_data_treewidget_item_expanded(QTreeWidgetItem*)));
    connect(ui->calibrationDataTreeWidget, SIGNAL(itemCollapsed(QTreeWidgetItem*)), this, SLOT(calibration_data_treewidget_item_collapsed(QTreeWidgetItem*)));
    connect(calibrationTreeWidget, SIGNAL(closeRom()), this, SLOT(close_calibration()));
    connect(ui->mdiArea, &QMdiArea::subWindowActivated, this, [this](QMdiSubWindow *window) {
        if (documentDialogActive || workspaceClosing || !window) return;
        const int index = document_index(window->objectName().section(',', 0, 0).toULongLong());
        if (index >= 0 && selected_document() != index) select_document(index);
    });

    setSplashScreenProgress("Setting up statusbar...", 10);
    status_bar_connection_label->setMargin(5);
    //status_bar_connection_label->setStyleSheet("QLabel { background-color : red; color : white; }");
    set_status_bar_label(false, false, "");

    status_bar_ecu_label->setText("");
    status_bar_ecu_label->setMargin(5);
    status_bar_ecu_label->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Minimum);
    //status_bar_ecu_label->setStyleSheet("QLabel { background-color : red; color : white; }");

    QWidget* status_bar_spacer = new QWidget();
    status_bar_spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    statusBar()->addWidget(status_bar_connection_label);
    statusBar()->addWidget(status_bar_spacer);
    statusBar()->addPermanentWidget(status_bar_ecu_label);
    statusBar()->setSizeGripEnabled(true);

    setSplashScreenProgress("Preparing up treewidget...", 10);
    ui->calibrationFilesTreeWidget->setHeaderLabel("Calibration Files");
    ui->calibrationDataTreeWidget->setHeaderLabel("Calibration Data");
    ui->calibrationDataTreeWidget->resizeColumnToContents(0);
    ui->calibrationDataTreeWidget->resizeColumnToContents(1);
    ui->calibrationFilesTreeWidget->setMinimumHeight(125);
    ui->calibrationFilesTreeWidget->minimumHeight();
    ui->calibrationFilesTreeWidget->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->calibrationFilesTreeWidget, SIGNAL(customContextMenuRequested(QPoint)), SLOT(custom_menu_requested(QPoint)));

    //ui->splitter->setStretchFactor(2, 1);
    ui->splitter->setSizes(QList<int>({125, INT_MAX}));

    setSplashScreenProgress("Preparing remote connection...", 10);
    //Splash screen
    netSplash = new QSplashScreen();
    QVBoxLayout *netSplashLayout = new QVBoxLayout(netSplash);
    netSplashLayout->setAlignment(Qt::AlignCenter);
    QLabel *netSplashLabel = new QLabel(QString("Waiting for peer "+peerAddress+"..."), netSplash);
    netSplashLabel->setAlignment(Qt::AlignCenter);
    QProgressBar *netSplashProgressBar = new QProgressBar(netSplash);
    netSplashProgressBar->setAlignment(Qt::AlignCenter);
    netSplashProgressBar->setMinimum(0);
    //Number of network connection stages
    netSplashProgressBar->setMaximum(2);
    netSplashProgressBar->setValue(0);
    QPushButton *btnCloseApp = new QPushButton("Close app", netSplash);
    netSplashLayout->addWidget(netSplashLabel);
    netSplashLayout->addWidget(netSplashProgressBar);
    netSplashLayout->addWidget(btnCloseApp);
    //splash->setLayout(layout);
    netSplash->resize(350,50);
    //Show it in remote mode only
    //Prepare for remote mode
    if (!peerAddress.isEmpty())
    {
        netSplash->show();
        // Move splashscreen to the center of the screen
        QScreen *screen = QGuiApplication::primaryScreen();
        QRect  screenGeometry = screen->geometry();
        netSplash->move(screenGeometry.center() - netSplash->rect().center());
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);

        QString wt = this->windowTitle();
        if (peerAddress.length() > 0)
            wt += " - Remote Connection to " + peerAddress;
        this->setWindowTitle(wt);
    }
    //Add option to close app while waiting for network connection
    QObject::connect(btnCloseApp, &QPushButton::released, this, [&]()
                     {
                         netSplashLabel->setText("Closing app, please wait...");
                         exit(1);
                     });

    //Init may take a long time due to network
    //Do it in a non-blocking way
    //This timer will timeout as fast as possible
    //processing events
    QTimer *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [&]()
    {
        QApplication::processEvents();
    });
    timer->start();

    serial = new SerialPortActions(peerAddress, peerPassword, nullptr, this);
    QObject::connect(serial, &SerialPortActions::LOG_E, syslogger, &SystemLogger::log_messages);
    QObject::connect(serial, &SerialPortActions::LOG_W, syslogger, &SystemLogger::log_messages);
    QObject::connect(serial, &SerialPortActions::LOG_I, syslogger, &SystemLogger::log_messages);
    QObject::connect(serial, &SerialPortActions::LOG_D, syslogger, &SystemLogger::log_messages);

    remote_utility = new RemoteUtility(peerAddress, peerPassword, nullptr, this);
    if (!serial->isDirectConnection())
    {
        netSplashProgressBar->setValue(0);
        netSplashProgressBar->setFormat("Connecting to J2534 and serial devices...");
        serial->waitForSource();
        netSplashProgressBar->setValue(1);
        netSplashProgressBar->setFormat("Connecting to utility functions...");
        remote_utility->waitForSource();
        netSplashProgressBar->setValue(2);
    }
    external_logger("Connection successfull.");

    timer->stop();
    netSplash->close();
    timer->deleteLater();
    connect(serial, &SerialPortActions::stateChanged,
            this, &MainWindow::network_state_changed, Qt::DirectConnection);
    connect(remote_utility, &RemoteUtility::stateChanged,
            this, &MainWindow::network_state_changed, Qt::DirectConnection);

    // Set timer to read vbatt value
    vbatt_timer = new QTimer(this);
    vbatt_timer->setInterval(vbatt_timer_timeout);
    connect(vbatt_timer, SIGNAL(timeout()), this, SLOT(update_vbatt()));

    setSplashScreenProgress("Setting up toolbar...", 10);
    toolbar_item_size.setWidth(configValues->toolbar_iconsize.toInt());
    toolbar_item_size.setHeight(configValues->toolbar_iconsize.toInt());
    ui->toolBar->setIconSize(toolbar_item_size);

    QWidget* spacer = new QWidget();
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    ui->toolBar->addWidget(spacer);

    ui->toolBar->addSeparator();

    QPushButton *select_protocol_button = new QPushButton();
    select_protocol_button->setText("Select protocol");
    //car_make_button->setMargin(10);
    select_protocol_button->setFixedHeight(toolbar_item_size.height());
    ui->toolBar->addWidget(select_protocol_button);
    connect(select_protocol_button, SIGNAL(clicked(bool)), this, SLOT(select_protocol()));

    QPushButton *select_vehicle_button = new QPushButton();
    select_vehicle_button->setText("Select vehicle");
    //car_make_button->setMargin(10);
    select_vehicle_button->setFixedHeight(toolbar_item_size.height());
    ui->toolBar->addWidget(select_vehicle_button);
    connect(select_vehicle_button, SIGNAL(clicked(bool)), this, SLOT(select_vehicle()));

    flash_transport_list = new QComboBox();
    flash_transport_list->setFixedHeight(toolbar_item_size.height());
    flash_transport_list->setFixedWidth(90);
    flash_transport_list->setObjectName("flash_transport_list");
    ui->toolBar->addWidget(flash_transport_list);

    ui->toolBar->addSeparator();

    QLabel *log_transport = new QLabel("Log:");
    log_transport->setMargin(10);
    ui->toolBar->addWidget(log_transport);

    log_transport_list = new QComboBox();
    log_transport_list->setFixedHeight(toolbar_item_size.height());
    log_transport_list->setFixedWidth(90);
    log_transport_list->setObjectName("log_transport_list");
    ui->toolBar->addWidget(log_transport_list);

    flash_transports = create_flash_transports_list();
    log_transports = create_log_transports_list();
    connect(flash_transport_list, SIGNAL(currentIndexChanged(int)), this, SLOT(flash_transport_changed()));
    connect(log_transport_list, SIGNAL(currentIndexChanged(int)), this, SLOT(log_transport_changed()));

    //ui->toolBar->addSeparator();

    QLabel *log_select = new QLabel();
    log_select->setMargin(5);
    ui->toolBar->addWidget(log_select);

    ecu_radio_button = new QRadioButton("ECU");
    ecu_radio_button->setChecked(true);
    ui->toolBar->addWidget(ecu_radio_button);
    tcu_radio_button = new QRadioButton("TCU");
    ui->toolBar->addWidget(tcu_radio_button);

    ui->toolBar->addSeparator();

    QLabel *serial_port_select = new QLabel("Port:");
    serial_port_select->setMargin(10);
    ui->toolBar->addWidget(serial_port_select);

    serial_port_list = new QComboBox();
    serial_port_list->setFixedHeight(toolbar_item_size.height());
    serial_port_list->setFixedWidth(180);
    serial_port_list->setObjectName("serial_port_list");
    serial_ports = serial->check_serial_ports();
    serial_port_list->addItems(serial_ports);
    const int saved_port_index = preferred_serial_port_index(serial_ports, configValues->serial_port);
    if (!configValues->serial_port.isEmpty())
        serial_port_list->setCurrentIndex(saved_port_index);
    // Persist the user's choice even when the adapter is not connected to an ECU.
    // Programmatic list refreshes do not emit activated and cannot replace it.
    connect(serial_port_list, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
        if (index >= 0 && index < serial_ports.size())
        {
            const QString selected = serial_ports.at(index);
            if (configValues->serial_port != selected)
            {
                configValues->serial_port = selected;
                fileActions->save_config_file(configValues);
            }
            refresh_logger_source();
        }
    });
    ui->toolBar->addWidget(serial_port_list);

    refresh_serial_port_list = new QPushButton();
    refresh_serial_port_list->setIcon(QIcon(":/icons/view-refresh.png"));
    refresh_serial_port_list->setFixedHeight(toolbar_item_size.height());
    refresh_serial_port_list->setFixedWidth(toolbar_item_size.height());
    //refresh_serial_port_list->setIconSize(toolbar_item_size);
    connect(refresh_serial_port_list, SIGNAL(clicked(bool)), this, SLOT(check_serial_ports()));
    ui->toolBar->addWidget(refresh_serial_port_list);

    // Logger definitions are loaded on demand by the separate ECU Logger.
    logValues = &fileActions->LogValuesStruct;
    logBoxes = new LogBox();
    ui->switchBoxWidget->hide();
    ui->logBoxWidget->hide();

    serial_port = serial_port_prefix + configValues->serial_port;
    serial_port_baudrate = default_serial_port_baudrate;
    serial->set_serial_port_baudrate(serial_port_baudrate);
    serial->set_serial_port(serial_port);
/*
    serial_poll_timer = new QTimer(this);
    serial_poll_timer->setInterval(serial_poll_timer_timeout);
    connect(serial_poll_timer, SIGNAL(timeout()), this, SLOT(open_serial_port()));
    serial_poll_timer->start();

    ssm_init_poll_timer = new QTimer(this);
    ssm_init_poll_timer->setInterval(ssm_init_poll_timer_timeout);
    connect(ssm_init_poll_timer, SIGNAL(timeout()), this, SLOT(ecu_init()));
    ssm_init_poll_timer->start();
*/
    logging_poll_timer = new QTimer(this);
    logging_poll_timer->setInterval(logging_poll_timer_timeout);
    connect(logging_poll_timer, SIGNAL(timeout()), this, SLOT(log_ssm_values()));

    logparams_poll_timer = new QTimer(this);
    logparams_poll_timer->setInterval(logparams_poll_timer_timeout);
    connect(logparams_poll_timer, SIGNAL(timeout()), this, SLOT(read_log_serial_data()));

    log_speed_timer = new QElapsedTimer();
    log_file_timer = new QElapsedTimer();

    if(ecuCalDefIndex > 0)
    {
        const QModelIndex index = ui->calibrationFilesTreeWidget->selectionModel()->currentIndex();
        emit ui->calibrationFilesTreeWidget->clicked(index);
    }

    emit log_transport_list->currentIndexChanged(log_transport_list->currentIndex());

    status_bar_ecu_label->setText(configValues->flash_protocol_selected_description + " ");

    set_flash_arrow_state();

    startUpSplashLabel->setText("Starting FastECU GUI...");
    startUpSplashProgressBarValue = startUpSplashProgressBar->value();
    while (startUpSplashProgressBarValue < 100)
    {
        startUpSplashProgressBar->setValue(startUpSplashProgressBarValue += 1);
        delay(10);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }

    startUpSplash->close();
    netSplash->deleteLater();
/*
    // AES-128 ECB examples start
    emit LOG_D("Solving challenge...";
    //QByteArray key = { "\x46\x9a\x20\xab\x30\x8d\x5c\xa6\x4b\xcd\x5b\xbe\x53\x5b\xd8\x5f" };
    QByteArray key = { "\x7D\x89\xDD\xE1\xC9\x5A\x22\x4E\xD7\x23\xE0\x44\x96\xF4\xC0\xAE" };
    //QByteArray challenge = { "\x5f\x75\x8c\x11\x92\xdc\x56\xfb\x69\xe3\x40\x2d\x83\xfb\x75\xe4" };
    QByteArray challenge = { "\x3D\xA9\x19\x57\x6E\x88\xD3\xBF\x25\x2C\x02\xC4\x4F\x70\x0B\x63" };
    QByteArray response;
    emit LOG_D("*********";
    response.append(aes_ecb_test(challenge, key));
    key = "\x5C\x9F\x97\xAD\xE5\x1D\xA6\xD0\x60\x9D\x49\xBB\x05\xA4\x17\xE9";
    response.append(aes_ecb_test(challenge, key));
    key = "\xC9\x22\x70\xE6\x64\x63\x39\x54\x07\xF6\xC3\x01\x4D\xC8\x90\xB0";
    response.append(aes_ecb_test(challenge, key));
    key = "\x66\xD5\x36\x4A\x0D\x2D\x45\xC6\x7E\x8D\xB1\x20\xED\x47\x14\x38";
    response.append(aes_ecb_test(challenge, key));
    key = "\x37\x49\x0E\x2C\x46\xC5\x7F\x8C\xB2\x2F\xEC\x48\x13\x39\x65\xD6";    emit LOG_D("*********";
    response.append(aes_ecb_test(challenge, key));
    //aes_ecb_example();
    // AES-128 ECB examples end
*/
    emit LOG_I("FastECU initialized", true, true);
}

MainWindow::~MainWindow()
{
    if (logging_state)
    {
        logging_state = false;
        log_params_request_started = false;
        log_ssm_values();
        delay(200);
    }
    //ssm_init_poll_timer->stop();
    //serial_poll_timer->stop();
    workspaceClosing = true;
    for (auto *editor : findChildren<HexEdit *>()) delete editor;
    disconnect(ui->mdiArea, nullptr, this, nullptr);
    for (auto *window : ui->mdiArea->findChildren<QMdiSubWindow *>())
    {
        disconnect(window, nullptr, this, nullptr);
        if (window->widget()) disconnect(window->widget(), nullptr, this, nullptr);
    }
    for (int i = 0; i < ecuCalDefIndex; ++i) close_document_maps(i);
    for (int i = 0; i < ecuCalDefIndex; ++i) delete ecuCalDef[i];
    ecuCalDefIndex = 0;
    delete ui;
}

QByteArray MainWindow::aes_ecb_test(QByteArray challenge, QByteArray key)
{
    // Clean: "5f758c1192dc56fb69e3402d83fb75e4"
    // Key  : "469a20ab308d5ca64bcd5bbe535bd85f"
    // Enc  : "b8f73be3b1dcc30e93d88f0af5a860ca"

    Cipher cipher;
    unsigned char encrypted[64];
    unsigned char decrypted[64];

    char *data = challenge.data();
    char *cKey = key.data();

    int encrypted_len;

    // Encrypt the original data
    encrypted_len = cipher.encrypt_aes128_ecb((unsigned char*)data, strlen(data), (unsigned char*)cKey, encrypted);
    // Decrypt the encrypted data
    cipher.decrypt_aes128_ecb(encrypted, encrypted_len, (unsigned char*)cKey, decrypted);
    QByteArray challengeReply(QByteArray::fromRawData((const char*)encrypted, 16));
    emit LOG_D("Key: " + parse_message_to_hex(key), true, true);
    emit LOG_D("Challenge: " + parse_message_to_hex(challenge), true, true);
    emit LOG_D("Decrypted: " + parse_message_to_hex(challengeReply), true, true);
    emit LOG_D("Length: 0x" + QString::number(encrypted_len, 16), true, true);

    QByteArray challengeDecrypt(QByteArray::fromRawData((const char*)decrypted, 16));
    return challengeReply;
}

void MainWindow::network_state_changed(QRemoteObjectReplica::State state, QRemoteObjectReplica::State oldState)
{
    if (state == QRemoteObjectReplica::Valid)
    {
        emit LOG_D("Network connection established", true, true);
    }
    else if (oldState == QRemoteObjectReplica::Valid)
    {
        if (!restartQuestionActive.tryLock())
            return;
        emit LOG_D("Network connection lost, reconnecting...", true, true);
        QMessageBox msgBox;
        msgBox.setText("Network connection lost.");
        msgBox.setInformativeText("Do you want to restart application and try to connect again?");
        QPushButton *restartButton = msgBox.addButton(tr("Restart"), QMessageBox::YesRole);
        QPushButton *quitButton = msgBox.addButton(tr("Quit"), QMessageBox::NoRole);
        msgBox.addButton(tr("Continue work"), QMessageBox::NoRole);
        msgBox.setIcon(QMessageBox::Warning);
        msgBox.setDetailedText("Press Restart to restart application. All your unsaved progress will be lost.\n\n"
                               "Press Quit to quit application. All your unsaved progress will be lost.\n\n"
                               "Press Continue work to return to application and save your progress. "
                               "In this case all ECU operations will be unavailable until you restart application.");

        msgBox.exec();

        if (msgBox.clickedButton() == restartButton)
            qApp->exit(RESTART_CODE);
        else if (msgBox.clickedButton() == quitButton)
            qApp->exit(1);

        restartQuestionActive.unlock();
    }
}

void MainWindow::aes_ecb_example()
{
    // Clean: "5f758c1192dc56fb69e3402d83fb75e4"
    // Key  : "469a20ab308d5ca64bcd5bbe535bd85f"
    // Enc  : "b8f73be3b1dcc30e93d88f0af5a860ca"

    emit LOG_D("aes_ecb_example:", true, true);

    Cipher cipher;
    // A 128 bit key
    unsigned char key[] = { 0x46, 0x9a, 0x20, 0xab, 0x30, 0x8d, 0x5c, 0xa6, 0x4b, 0xcd, 0x5b, 0xbe, 0x53, 0x5b, 0xd8, 0x5f };
    QByteArray engine_key_1((const char*)key, ARRAYSIZE(key));

    // Message to be encrypted
    unsigned char data[] = { 0x5f, 0x75, 0x8c, 0x11, 0x92, 0xdc, 0x56, 0xfb, 0x69, 0xe3, 0x40, 0x2d, 0x83, 0xfb, 0x75, 0xe4 };
    QByteArray ch_data((const char*)data, ARRAYSIZE(data));

    emit LOG_D("Received challenge:", true, true);
    emit LOG_D(parse_message_to_hex(ch_data), true, true);

    QByteArray output;
    emit LOG_D("Reply to challenge:", true, true);
    output = cipher.encrypt_aes128_ecb(ch_data, engine_key_1);
    emit LOG_D(parse_message_to_hex(output), true, true);

    emit LOG_D("Decrypted data is:", true, true);
    output = cipher.decrypt_aes128_ecb(output, engine_key_1);
    emit LOG_D(parse_message_to_hex(output), true, true);

}


void MainWindow::SetComboBoxItemEnabled(QComboBox * comboBox, int index, bool enabled)
{
    auto * model = qobject_cast<QStandardItemModel*>(comboBox->model());
    assert(model);
    if(!model) return;

    auto * item = model->item(index);
    assert(item);
    if(!item) return;
    item->setEnabled(enabled);
}

QStringList MainWindow::create_flash_transports_list()
{
    QStringList flash_protocols;

    flash_protocols.append(configValues->flash_protocol_flash_transport.at(configValues->flash_protocol_selected_id.toInt()).split(","));

    flash_transport_list->clear();
    for (int i = 0; i < flash_protocols.length(); i++){
        flash_transport_list->addItem(flash_protocols.at(i));
        if (configValues->flash_protocol_selected_flash_transport == flash_protocols.at(i))
            flash_transport_list->setCurrentIndex(i);
    }
    return flash_protocols;
}

QStringList MainWindow::create_log_transports_list()
{
    QStringList log_transports;

    log_transports.append(configValues->flash_protocol_log_transport.at(configValues->flash_protocol_selected_id.toInt()).split(","));

    log_transport_list->clear();
    for (int i = 0; i < log_transports.length(); i++){
        log_transport_list->addItem(log_transports.at(i));
        if (configValues->flash_protocol_selected_log_transport == log_transports.at(i))
            log_transport_list->setCurrentIndex(i);
    }

    //if (car_model_list->currentText() == "Subaru")
        //protocol = "SSM";

    return log_transports;
}

void MainWindow::select_protocol()
{
    if (documentDialogActive || workspaceClosing || protocol_change_blocked()) return;
    QScopedValueRollback<bool> busy(documentDialogActive, true);
    auto options = *configValues;
    ProtocolSelect dialog(&options);
    if (dialog.exec() != QDialog::Accepted || protocol_change_blocked()) return;
    bool valid = false;
    const int row = options.flash_protocol_selected_id.toInt(&valid);
    if (valid) apply_protocol_row(row, true);
}

void MainWindow::select_vehicle()
{
    if (documentDialogActive || workspaceClosing || protocol_change_blocked()) return;
    QScopedValueRollback<bool> busy(documentDialogActive, true);
    auto options = *configValues;
    VehicleSelect dialog(&options);
    if (dialog.exec() != QDialog::Accepted || protocol_change_blocked()) return;
    bool valid = false;
    const int row = options.flash_protocol_selected_id.toInt(&valid);
    if (valid) apply_protocol_row(row, true);
}

bool MainWindow::protocol_change_blocked() const
{
    return logger_owns_transport() || terminal_active || terminal_requested || ecu_operation_active || interface_operation_active ||
        ecu_connection_active || logging_state || log_send_active || logparams_read_active ||
        logging_request_active || logger_control_active;
}

bool MainWindow::document_write_protocol_allowed() const
{
    const int index = selected_document();
    if (index < 0) return false;
    const auto &cal = *ecuCalDef[index];
    bool valid = false;
    const int selected = configValues->flash_protocol_selected_id.toInt(&valid);
    if (!valid || selected < 0 || selected >= configValues->flash_protocol_protocol_name.size() ||
        configValues->flash_protocol_protocol_name.value(selected) != configValues->flash_protocol_selected_protocol_name ||
        configValues->flash_protocol_mcu.value(selected) != configValues->flash_protocol_selected_mcu) return false;
    const int expected = fileActions->document_protocol_index(cal);
    if (expected >= 0)
        return configValues->flash_protocol_protocol_name.value(expected) == configValues->flash_protocol_selected_protocol_name &&
            configValues->flash_protocol_mcu.value(expected) == configValues->flash_protocol_selected_mcu;
    // Never use a previous ROM's protocol implicitly for an unknown file.
    // Explicit manual selection remains available for legacy/raw workflows,
    // but no unvalidated SH7059/SH7254x image is admitted by this fallback.
    return manualProtocolDocumentId == cal.documentId &&
        !rom_checksum_profile::knownMethod(configValues->flash_protocol_selected_protocol_name.toStdString()) &&
        fileActions->document_manual_protocol_allowed(cal, selected);
}

void MainWindow::refresh_protocol_status()
{
    const int index = selected_document();
    QString text = configValues->flash_protocol_selected_description;
    if (index >= 0) {
        const auto &cal = *ecuCalDef[index];
        const int expected = fileActions->document_protocol_index(cal);
        if (expected < 0) {
            if (document_write_protocol_allowed())
                text = tr("Manual ROM protocol: %1").arg(text);
            else
                text = tr("ROM protocol unresolved; connection: %1").arg(text);
        } else if (!document_write_protocol_allowed()) {
            text = tr("ROM expects %1; connection: %2").arg(configValues->flash_protocol_protocol_name.value(expected), text);
        }
    }
    status_bar_ecu_label->setText(text + " ");
    set_flash_arrow_state();
}

void MainWindow::refresh_protocol_controls()
{
    // Do not emit intermediate transport changes when repopulating the lists.
    // Apply the chosen logging transport once, after all selection fields agree.
    {
        const QSignalBlocker flash(flash_transport_list), log(log_transport_list);
        flash_transports = create_flash_transports_list();
        log_transports = create_log_transports_list();
    }
    configValues->flash_protocol_selected_flash_transport = flash_transport_list->currentText();
    log_transport_changed();
    refresh_protocol_status();
}

void MainWindow::update_protocol_info(int rom_number)
{
    if (rom_number < 0 || rom_number >= ecuCalDefIndex) return;
    const auto &cal = *ecuCalDef[rom_number];
    if (manualProtocolDocumentId != cal.documentId) manualProtocolDocumentId = 0;
    const int row = fileActions->document_protocol_index(cal);
    // Selecting a document is not a request to interrupt a live ECU operation
    // or logger. Keep the existing connection; write admission checks the
    // actual document again, even if the UI is re-entered during an operation.
    if (row < 0 || protocol_change_blocked() || manualProtocolDocumentId == cal.documentId ||
        (configValues->flash_protocol_id.at(row) == configValues->flash_protocol_selected_id &&
         configValues->flash_protocol_protocol_name.at(row) == configValues->flash_protocol_selected_protocol_name &&
         configValues->flash_protocol_mcu.at(row) == configValues->flash_protocol_selected_mcu)) {
        refresh_protocol_status();
        return;
    }
    apply_protocol_row(row, false);
}

void MainWindow::apply_protocol_row(int row, bool manual)
{
    if (row < 0 || row >= configValues->flash_protocol_id.size() || protocol_change_blocked()) return;
    if (manual) {
        const int index = selected_document();
        manualProtocolDocumentId = index >= 0 ? ecuCalDef[index]->documentId : 0;
    }
    configValues->flash_protocol_selected_id = configValues->flash_protocol_id.at(row);
    configValues->flash_protocol_selected_make = configValues->flash_protocol_make.at(row);
    configValues->flash_protocol_selected_model = configValues->flash_protocol_model.at(row);
    configValues->flash_protocol_selected_version = configValues->flash_protocol_version.at(row);
    configValues->flash_protocol_selected_protocol_name = configValues->flash_protocol_protocol_name.at(row);
    configValues->flash_protocol_selected_description = configValues->flash_protocol_description.at(row);
    configValues->flash_protocol_selected_log_protocol = configValues->flash_protocol_log_protocol.at(row);
    configValues->flash_protocol_selected_mcu = configValues->flash_protocol_mcu.at(row);
    configValues->flash_protocol_selected_checksum = configValues->flash_protocol_checksum.at(row);
    refresh_protocol_controls();
}

void MainWindow::set_flash_arrow_state()
{
    const bool writeAllowed = document_write_protocol_allowed();
    QList<QMenu*> menus = ui->menubar->findChildren<QMenu*>();
    foreach (QMenu *menu, menus) {
        foreach (QAction *action, menu->actions()) {
            if (action->isSeparator()) {

            } else if (action->menu()) {

            } else {
                if (action->objectName() == "read_rom_from_ecu")
                {
                    if (configValues->flash_protocol_read.at(configValues->flash_protocol_selected_id.toInt()) == "yes")
                        action->setEnabled(true);
                    else
                        action->setEnabled(false);
                }
                if (action->objectName() == "test_write_rom_to_ecu")
                {
                    action->setEnabled(writeAllowed && flash_protocol_test_write_allowed());
                }
                if (action->objectName() == "write_rom_to_ecu")
                {
                    if (writeAllowed && configValues->flash_protocol_write.at(configValues->flash_protocol_selected_id.toInt()) == "yes")
                        action->setEnabled(true);
                    else
                        action->setEnabled(false);
                }

            }
        }
    }
}

void MainWindow::log_transport_changed()
{
    if (logger_owns_transport() || terminal_active || terminal_requested) return;
    QScopedValueRollback<bool> changing(interface_operation_active, true);
    //emit LOG_D("Change log transport";
    QComboBox *log_transport_list = ui->toolBar->findChild<QComboBox*>("log_transport_list");

    serial->set_is_can_connection(false);
    serial->set_is_iso15765_connection(false);
    if (log_transport_list->currentText() == "CAN")
    {
        serial->set_is_can_connection(true);
        serial->set_is_iso15765_connection(false);
        serial->set_is_29_bit_id(false);
        serial->set_can_speed("500000");
    }
    else if (log_transport_list->currentText() == "iso15765")
    {
        serial->set_is_can_connection(false);
        serial->set_is_iso15765_connection(true);
        serial->set_is_29_bit_id(true);
        serial->set_can_speed("500000");
    }
    else if (log_transport_list->currentText() == "K-Line")
    {
        if (configValues->flash_protocol_selected_log_protocol == "SSM")
            serial->change_port_speed("4800");
    }

    protocol = configValues->flash_protocol_selected_log_protocol;
    configValues->flash_protocol_selected_log_transport = log_transport_list->currentText();
    fileActions->save_config_file(configValues);

    serial->reset_connection();
    ecuid.clear();
    ecu_init_complete = false;
    //ssm_init_poll_timer->start();
    refresh_logger_source();
}

void MainWindow::flash_transport_changed()
{
    if (logger_owns_transport() || terminal_active || terminal_requested) return;
    //emit LOG_D("Change flash transport";
    QComboBox *flash_transport_list = ui->toolBar->findChild<QComboBox*>("flash_transport_list");

    configValues->flash_protocol_selected_flash_transport = flash_transport_list->currentText();
    fileActions->save_config_file(configValues);
}

void MainWindow::check_serial_ports()
{
    if (warn_logger_busy()) return;
    if (terminal_active || terminal_requested) return;
    QScopedValueRollback<bool> changing(interface_operation_active, true);
    QComboBox *serial_port_list = ui->toolBar->findChild<QComboBox*>("serial_port_list");
    const QString prev_serial_port = serial_port_list->currentText();

    //serial_poll_timer->stop();
    //ssm_init_poll_timer->stop();

    serial->reset_connection();
    ecuid.clear();
    ecu_init_complete = false;
    serial->set_is_iso14230_connection(false);
    serial->set_is_29_bit_id(false);
    serial->set_add_iso14230_header(false);
    serial->set_is_can_connection(false);
    serial->set_is_iso15765_connection(false);
    serial->set_serial_port_baudrate("4800");
    emit log_transport_list->currentIndexChanged(log_transport_list->currentIndex());
    //if(configValues->flash_method != "subarucan" && configValues->flash_method != "subarucan_iso")

    //QStringList j2534_list = serial->getAvailableJ2534Libs();
    //emit LOG_D("J2534 Vehicle PassThru Interfaces:" << j2534_list;

    serial_ports = serial->check_serial_ports();
    serial_port_list->clear();
    serial_port_list->addItems(serial_ports);
    int index = preferred_serial_port_index(serial_ports, configValues->serial_port);
    if (configValues->serial_port.isEmpty())
        index = preferred_serial_port_index(serial_ports, prev_serial_port);
    if (index >= 0 || !configValues->serial_port.isEmpty())
        serial_port_list->setCurrentIndex(index);

    //emit LOG_D("Start serial and ssm poll timers";
    //serial_poll_timer->start();
    //ssm_init_poll_timer->start();
    refresh_logger_source();
}

void MainWindow::open_serial_port()
{
    if (logger_owns_transport()) return;
    if (serial->responsive_j2534_wait_enabled())
        return;
    if (terminal_active || terminal_requested || interface_operation_active) return;
    QScopedValueRollback<bool> changing(interface_operation_active, true);
    const int index = serial_port_list->currentIndex();
    if (index < 0 || index >= serial_ports.size())
    {
        set_status_bar_label(false, false, "");
        ecu_init_complete = false;
        return;
    }
    if (serial_ports.length() > 0)
    {
        //QStringList serial_port = serial_ports.at(serial_port_list->currentIndex()).split(" - ");
        QStringList serial_port;
        serial_port.append(serial_ports.at(index));

        //emit LOG_D("Serial ports" << serial_ports;

        //if (serial_port.length() < 2)
        //    serial_port.append("Unknown");

        //emit LOG_D("Serial port" << serial_port;
        serial->set_serial_port_list(serial_port);
        QString opened_serial_port = serial->open_serial_port();
        if (opened_serial_port != "")
        {
            if (opened_serial_port != previous_serial_port)
            {
                ecuid.clear();
                ecu_init_complete = false;
            }
            //emit LOG_D("Serial port" << opened_serial_port << "opened" << previous_serial_port;
            previous_serial_port = opened_serial_port;
            if (configValues->serial_port != serial_port.at(0))
            {
                configValues->serial_port = serial_port.at(0);
                fileActions->save_config_file(configValues);
            }
            if (ecuid == "")
                set_status_bar_label(true, false, "");
            else
                set_status_bar_label(true, true, ecuid);
        }
        else
        {
            set_status_bar_label(false, false, "");
            ecu_init_complete = false;
        }
    }
}

int MainWindow::can_listener()
{
    QByteArray received;
    QByteArray output;

    emit LOG_D("Listen CANbus", true, true);
    QComboBox *serial_port_list = ui->toolBar->findChild<QComboBox*>("serial_port_list");
    if (serial_port_list->currentText() == "")
    {
        emit LOG_D("No serial port selected!", true, true);
        QMessageBox::warning(this, tr("Serial port"), "No serial port selected!");
        return 0;
    }

    // Stop serial timers
    //serial_poll_timer->stop();
    //ssm_init_poll_timer->stop();
    logging_poll_timer->stop();

    //serial->serial_port_list.clear();
    //serial->serial_port_list.append(serial_ports.at(serial_port_list->currentIndex()).split(" - ").at(0));
    //serial->serial_port_list.append(serial_ports.at(serial_port_list->currentIndex()).split(" - ").at(1));
    //QStringList spl = serial->get_serial_port_list();
    //spl.clear();
    //spl.append(serial_ports.at(serial_port_list->currentIndex()).split(" - ").at(0));
    //spl.append(serial_ports.at(serial_port_list->currentIndex()).split(" - ").at(1));

    QStringList spl;
    spl.append(serial_ports.at(serial_port_list->currentIndex()));

    serial->set_serial_port_list(spl);

    if (flash_transport_list->currentText() == "CAN")
    {
        serial->set_is_can_connection(true);
        serial->set_is_iso15765_connection(false);
        serial->set_is_29_bit_id(true);
        serial->set_can_speed("500000");
    }
    else if (flash_transport_list->currentText() == "iso15765")
    {
        serial->set_is_can_connection(false);
        serial->set_is_iso15765_connection(true);
        serial->set_is_29_bit_id(false);
        serial->set_can_speed("500000");
    }

    serial->set_iso15765_source_address(0x00);//0xFFFFFFFF;
    serial->set_iso15765_destination_address(0x00);//0xFFFFFFFF;
    serial->set_can_source_address(serial->get_iso15765_source_address());
    serial->set_can_destination_address(serial->get_iso15765_destination_address());
    // Open serial port
    serial->reset_connection();
    ecuid.clear();
    ecu_init_complete = false;
    serial->set_add_iso14230_header(false);
    open_serial_port();

    uint8_t id = 0xE0;

    output.clear();
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x00);
    output.append((uint8_t)0x07);
    output.append((uint8_t)id);
    output.append((uint8_t)0x01);
    output.append((uint8_t)0x00);

    while (can_listener_on)
    {
        serial->write_serial_data_echo_check(output);
        delay(200);
        received = serial->read_serial_data(receive_timeout);

        id++;
        if (id > 0xE8)
            id = 0xE0;
        output[3] = (uint8_t)id;
    }
    return 1;
}

bool MainWindow::flash_protocol_test_write_allowed()
{
    // Test write needs an external kernel that FastECU uploads and can tell not to
    // erase/write. With the ECU's on-board kernel it would be a real write.
    int id = configValues->flash_protocol_selected_id.toInt();
    if (id < 0 || id >= configValues->flash_protocol_test_write.length() || id >= configValues->flash_protocol_kernel.length())
        return false;
    const QString name=configValues->flash_protocol_kernel.at(id).trimmed();
    // External kernels have not been verified to implement the no-erase command.
    if(!name.isEmpty()&&!user_paths::kernelFile(configValues->kernel_files_directory,name,configValues->external_resources).startsWith(":/"))return false;
    // Modules that implement their own dry run on the ECU's on-board loader (stop before erase)
    static const QStringList own_dry_run = { "sub_tcu_hitachi_m32r_kline", "sub_tcu_hitachi_m32r_kline_recovery",
                                             // Upstream Hitachi on-board dry run stops before erase.
                                             "sub_ecu_hitachi_sh7059_can", "sub_ecu_hitachi_sh72543r_can", "sub_ecu_hitachi_sh72544r_can_2_5mb" };
    if (own_dry_run.contains(configValues->flash_protocol_selected_protocol_name))
        return configValues->flash_protocol_test_write.at(id) == "yes";
    return configValues->flash_protocol_test_write.at(id) == "yes"
        && !configValues->flash_protocol_kernel.at(id).trimmed().isEmpty();
}

int MainWindow::start_ecu_operations(QString cmd_type)
{
    if (warn_logger_busy()) return 0;
    if (serial->responsive_j2534_wait_enabled())
        return 0;
    if (terminal_active || terminal_requested || ecu_operation_active || interface_operation_active) return 0;
    if (documentDialogActive || workspaceClosing) return 0;
    if ((cmd_type == "write" || cmd_type == "test_write") && !document_write_protocol_allowed()) {
        QMessageBox::warning(this, tr("ECU operation"), tr("The selected protocol is not bound to this ROM. Select the matching ROM or protocol before writing."));
        return 0;
    }
    QScopedValueRollback<bool> operating(ecu_operation_active, true);
    const int protocolIndex=configValues->flash_protocol_selected_id.toInt();
    if ((cmd_type=="read" && configValues->flash_protocol_read.value(protocolIndex)!="yes") ||
        (cmd_type=="write" && configValues->flash_protocol_write.value(protocolIndex)!="yes")) {
        QMessageBox::warning(this,tr("ECU operation"),tr("This operation is not enabled for the selected protocol."));return 0;
    }
    ecu_operation_cmd_type = cmd_type;
    if (cmd_type == "test_write" && !flash_protocol_test_write_allowed())
    {
        emit LOG_E("Test write is not supported with flash method '" + configValues->flash_protocol_selected_protocol_name + "'", true, true);
        QMessageBox::warning(this, tr("Test write"), "Test write requires a supported dry-run implementation and a trusted bundled kernel when applicable.");
        return 0;
    }

    if (documentDialogActive || workspaceClosing) return 0;
    const QString kernelName=configValues->flash_protocol_kernel.value(protocolIndex).trimmed();
    const QString selectedKernel=user_paths::kernelFile(configValues->kernel_files_directory,kernelName,configValues->external_resources);
    if(cmd_type=="test_write"&&!kernelName.isEmpty()&&!selectedKernel.startsWith(":/"))return 0;
    if(!kernelName.isEmpty()&&!selectedKernel.startsWith(":/")){
        QFile kernel(selectedKernel);
        if(selectedKernel.isEmpty()||!QFileInfo(selectedKernel).isFile()||!kernel.open(QIODevice::ReadOnly)||kernel.size()<=0){
            QMessageBox::warning(this,tr("Kernel file"),tr("Required kernel file is unavailable: %1").arg(kernelName));return 0;
        }
        kernel.close();
        if(QMessageBox::question(this,tr("External kernel"),
            tr("Use external kernel %1 for this ECU operation? Its hardware compatibility is not verified by FastECU.").arg(selectedKernel),
            QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return 0;
    }
    if (cmd_type == "read" && !document_capacity_available())
    {
        QMessageBox::warning(this, tr("ROM workspace"), tr("Too many open ROM files."));
        return 0;
    }
    QScopedValueRollback<bool> workspaceBusy(documentDialogActive, true);

    // The logger must be explicitly stopped and its adapter released before we reach here.
    logging_state = false;
    log_params_request_started = false;
    logparams_poll_timer->stop();

    int rom_number = 0;

    const int writeDocument = selected_document();

    QComboBox *serial_port_list = ui->toolBar->findChild<QComboBox*>("serial_port_list");
    if (serial_port_list->currentText() == "")
    {
        emit LOG_D("No serial port selected!", true, true);
        QMessageBox::warning(this, tr("Serial port"), "No serial port selected!");
        return 0;
    }

    // Stop serial timers
    logging_poll_timer->stop();

    QStringList spl;
    spl.append(serial_ports.at(serial_port_list->currentIndex()));

    serial->set_serial_port_list(spl);

    if (configValues->kernel_files_directory.at(configValues->kernel_files_directory.length() - 1) != '/')
        configValues->kernel_files_directory.append("/");

    if (configValues->flash_protocol_selected_make == "Subaru")
    {
        serial->reset_connection();
        ecuid.clear();
        ecu_init_complete = false;
        serial->set_is_iso14230_connection(false);
        serial->set_is_29_bit_id(false);
        serial->set_add_iso14230_header(false);
        serial->set_is_can_connection(false);
        serial->set_is_iso15765_connection(false);
        serial->set_serial_port_parity(QSerialPort::NoParity);
        serial->set_serial_port_baudrate("4800");

        // Hitachi owns the adapter during its modal operation, including diagnostics.
        if (rom_checksum_profile::knownMethod(configValues->flash_protocol_selected_protocol_name.toStdString()))
        {
            vbatt_timer->stop();
            serial->set_read_vbatt(false);
        }
        else
        {
            update_vbatt();
            vbatt_timer->start();
        }

        if (configValues->kernel_files_directory.at(configValues->kernel_files_directory.length() - 1) != '/')
            configValues->kernel_files_directory.append("/");

        QByteArray fullRomDataTmp;

        if (cmd_type == "test_write" || cmd_type == "write")
        {
            if (writeDocument >= 0)
                rom_number = writeDocument;
            else
            {
                QMessageBox::warning(this, tr("Write ROM"), "No file selected!");
                return 0;
            }

            fullRomDataTmp = ecuCalDef[rom_number]->FullRomData;
            if (configValues->flash_protocol_selected_checksum == "n/a")
            {
                QMessageBox msgBox;
                msgBox.setIcon(QMessageBox::Warning);
                msgBox.setWindowTitle("Checksum warning");
                //msgBox.setDetailedText("Write Flash - Checksum Warning");
                msgBox.setText("WARNING! There is no checksum module for this ROM!\
                                    Be aware that if this ROM need checksum correction it must be done with another software!");
                QPushButton *cancelButton = msgBox.addButton(QMessageBox::Cancel);
                msgBox.addButton(QMessageBox::Ok);
                msgBox.exec();

                if (msgBox.clickedButton() == cancelButton)
                {
                    emit LOG_D("Write canceled!", true, true);
                    ecuCalDef[rom_number]->FullRomData = fullRomDataTmp;
                    return 0;
                }
            }
            ecuCalDef[rom_number]->FlashMethod = configValues->flash_protocol_selected_protocol_name;
            ecuCalDef[rom_number]->Kernel = selectedKernel; //check_kernel(ecuCalDef[rom_number]->RomInfo.at(fileActions->FlashMethod));
            ecuCalDef[rom_number]->KernelStartAddr = configValues->flash_protocol_kernel_addr.at(configValues->flash_protocol_selected_id.toInt());
            ecuCalDef[rom_number]->McuType = configValues->flash_protocol_selected_mcu;

            // The flash modules take the image for the whole memory model of the selected flash
            // method: a smaller file (e.g. a wrong flash method selected) would make them flash
            // whatever memory follows the image
            uint32_t flash_size = 0;
            for (int i = 0; flashdevices[i].name; i++)
            {
                if (configValues->flash_protocol_selected_mcu == flashdevices[i].name)
                    flash_size = flashdevices[i].romsize;
            }
            if (flash_size && (uint32_t)ecuCalDef[rom_number]->FullRomData.length() < flash_size)
            {
                emit LOG_E("ROM file size 0x" + QString::number(ecuCalDef[rom_number]->FullRomData.length(), 16) + " is smaller than the flash size 0x" + QString::number(flash_size, 16) + " of flash method " + configValues->flash_protocol_selected_protocol_name, true, true);
                QMessageBox::warning(this, tr("Write ROM"), "ROM file is smaller than the flash memory of the selected flash method (" + QString::number(ecuCalDef[rom_number]->FullRomData.length()) + " < " + QString::number(flash_size) + " bytes).\n\nCheck that the right flash method is selected. Write canceled.");
                return 0;
            }

            if (configValues->flash_protocol_selected_checksum != "n/a")
            {
                FileActions::EcuCalDefStructure *corrected = fileActions->checksum_correction(ecuCalDef[rom_number], true);
                if (corrected == NULL)
                {
                    ecuCalDef[rom_number]->FullRomData = fullRomDataTmp;
                    return 0;
                }
                ecuCalDef[rom_number] = corrected;
                // Hitachi prewrite update v2: persist the verified image, not a transient copy.
                if (cmd_type == "write" && rom_checksum_profile::knownMethod(
                        configValues->flash_protocol_selected_protocol_name.toStdString()))
                {
                    auto *cal = ecuCalDef[rom_number];
                    const bool mustSave = cal->FullRomData != fullRomDataTmp || cal->documentHistory.modified();
                    if (mustSave)
                    {
                        const QString path = cal->FullFileName;
                        const QFileInfo info(path);
                        // Do not replace an encrypted/Intel HEX container or an unnamed document with raw bytes.
                        if (path.isEmpty() || !info.isFile() || info.suffix().compare("bin", Qt::CaseInsensitive) != 0)
                        {
                            cal->FullRomData = fullRomDataTmp;
                            emit LOG_E("Hitachi prewrite: save the ROM as a BIN file first. Nothing erased.", true, true);
                            QMessageBox::warning(this, tr("Write ROM"), tr("Save the ROM as a BIN file before writing."));
                            return 0;
                        }
                        QSaveFile file(path);
                        if (!file.open(QIODevice::WriteOnly) ||
                            file.write(cal->FullRomData) != cal->FullRomData.size() || !file.commit())
                        {
                            cal->FullRomData = fullRomDataTmp;
                            emit LOG_E("Hitachi prewrite: cannot save corrected ROM: " + file.errorString(), true, true);
                            QMessageBox::warning(this, tr("Save ROM"), file.errorString());
                            return 0;
                        }
                        const bool changed = cal->documentHistory.record(cal->FullRomData);
                        cal->documentHistory.markSaved();
                        refresh_document_views(rom_number, changed);
                        emit LOG_I("Hitachi prewrite: verified ROM saved under the original filename.", true, true);
                    }
                    // The common post-operation restoration must not undo the committed checksum.
                    fullRomDataTmp = cal->FullRomData;
                    emit LOG_I("Hitachi prewrite: checksum PASS (0x5AA5).", true, true);
                }
            }
        }
        else
        {
            rom_number = ecuCalDefIndex;
            ecuCalDef[rom_number] = new FileActions::EcuCalDefStructure;
            while (ecuCalDef[rom_number]->RomInfo.length() < ecuCalDef[rom_number]->RomInfoStrings.length()){
                ecuCalDef[rom_number]->RomInfo.append(" ");
            }
            ecuCalDef[rom_number]->RomInfo.replace(fileActions->FlashMethod, configValues->flash_protocol_selected_protocol_name);
            ecuCalDef[rom_number]->FlashMethod = configValues->flash_protocol_selected_protocol_name;
            ecuCalDef[rom_number]->Kernel = selectedKernel; //check_kernel(ecuCalDef[rom_number]->RomInfo.at(fileActions->FlashMethod));
            ecuCalDef[rom_number]->KernelStartAddr = configValues->flash_protocol_kernel_addr.at(configValues->flash_protocol_selected_id.toInt());
            ecuCalDef[rom_number]->McuType = configValues->flash_protocol_selected_mcu;

        }

        emit LOG_D("Protocol to use: " + configValues->flash_protocol_selected_protocol_name, true, true);

        /*
        * Denso CAN
        */
        if (configValues->flash_protocol_selected_protocol_name.endsWith("_densocan") && configValues->flash_protocol_selected_protocol_name.contains("eeprom"))
        {
            EepromEcuSubaruDensoSH705xCan flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.endsWith("_densocan"))
        {
            FlashEcuSubaruDensoSH705xDensoCan flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        /*
        * Denso ECU Boot Mode
        */

        /*
        * Denso ECU BDM
        */
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_denso_mc68hc16y5_02_bdm"))
        {
            FlashEcuSubaruDensoMC68HC16Y5_02_BDM flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        /*
        * Denso ECU
        */
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_denso_mc68hc16y5_02"))
        {
            FlashEcuSubaruDensoMC68HC16Y5_02 flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_denso_mc68hc16y5_04"))
        {
            FlashEcuSubaruDensoMC68HC16Y5_02 flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_denso_sh7055_02"))
        {
            FlashEcuSubaruDensoSH7055_02 flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_denso_sh7055_04"))
        {
            FlashEcuSubaruDensoSH705xKline flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_denso_sh72543_can_diesel"))
        {
            FlashEcuSubaruDensoSH72543CanDiesel flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_denso_sh7058_can_diesel"))
        {
            FlashEcuSubaruDensoSH7058CanDiesel flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_denso_sh7059_can_diesel"))
        {
            FlashEcuSubaruDensoSH7058CanDiesel flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_denso_sh7058_can"))
        {
            FlashEcuSubaruDensoSH7058Can flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_denso_sh7058"))
        {
            FlashEcuSubaruDensoSH705xKline flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_denso_sh72531_can"))
        {
            FlashEcuSubaruDensoSH72531Can flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_denso_1n83m_4m_can"))
        {
            FlashEcuSubaruDenso1N83M_4MCan flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_denso_1n83m_1_5m_can"))
        {
            FlashEcuSubaruDenso1N83M_1_5MCan flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        /*
        * Denso TCU
        */
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_tcu_denso_sh7055_can"))
        {
            FlashTcuSubaruDensoSH705xCan flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_tcu_denso_sh7058_can"))
        {
            FlashTcuSubaruDensoSH705xCan flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_tcu_denso_sh7055_kline"))
        {
            FlashTcuSubaruDensoSH705xKline flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_tcu_denso_sh7054_kline"))
        {
            FlashTcuSubaruDensoSH7054Kline flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        /*
        * Denso EEPROM
        */
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_eeprom_denso_sh7055_kline"))
        {
            EepromEcuSubaruDensoSH705xKline flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_eeprom_denso_sh7058_kline"))
        {
            EepromEcuSubaruDensoSH705xKline flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_eeprom_denso_sh7055_densocan"))
        {
            EepromEcuSubaruDensoSH705xCan flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_eeprom_denso_sh7058_densocan"))
        {
            EepromEcuSubaruDensoSH705xCan flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_eeprom_denso_sh7058_can"))
        {
            EepromEcuSubaruDensoSH705xCan flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_eeprom_denso_sh7058_can_diesel"))
        {
            EepromEcuSubaruDensoSH705xCan flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        /*
        * Unisia Jecs ECU Bootmode
        */
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_unisia_jecs_20_bootmode"))
        {
            FlashEcuSubaruUnisiaJecsM32rBootMode flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_unisia_jecs_30_bootmode"))
        {
            FlashEcuSubaruUnisiaJecsM32rBootMode flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }

        /*
        * Unisia Jecs ECU
        */
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_unisia_jecs_m3779x"))
        {
            FlashEcuSubaruUnisiaJecs flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_unisia_jecs_m3775x"))
        {
            FlashEcuSubaruUnisiaJecs flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_unisia_jecs_20"))
        {
            FlashEcuSubaruUnisiaJecsM32r flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_unisia_jecs_30"))
        {
            FlashEcuSubaruUnisiaJecsM32r flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_unisia_jecs_40"))
        {
            FlashEcuSubaruUnisiaJecsM32r flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_unisia_jecs_70"))
        {
            FlashEcuSubaruUnisiaJecsM32r flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        /*
        * Hitachi ECU Boot Mode
        */

        /*
        * Hitachi ECU JTAG
        */
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_hitachi_m32r_jtag"))
        {
            FlashEcuSubaruHitachiM32rJtag flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        /*
        * Hitachi ECU
        */
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_hitachi_m32r_kline"))
        {
            FlashEcuSubaruHitachiM32rKline flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_hitachi_m32r_can"))
        {
            FlashEcuSubaruHitachiM32rCan flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_mitsu_m32r_kline"))
        {
            FlashEcuSubaruMitsuM32rKline flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_hitachi_sh7058_can"))
        {
            FlashEcuSubaruHitachiSH7058Can flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_hitachi_sh72543r_can"))
        {
            FlashEcuSubaruHitachiSH72543rCan flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_hitachi_sh72544r_can_2_5mb"))
        {
            FlashEcuSubaruHitachiSH72543rCan flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_hitachi_sh7059_can"))
        {
            // Use the upstream SH7059 memory model and Hitachi flasher.
            FlashEcuSubaruHitachiSH72543rCan flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_ecu_hitachi_rh850_can"))
        {
            FlashEcuSubaruHitachiRH850Can flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        /*
        * Hitachi TCU
        */
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_tcu_hitachi_m32r_kline"))
        {
            FlashTcuSubaruHitachiM32rKline flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_tcu_hitachi_m32r_can"))
        {
            FlashTcuSubaruHitachiM32rCan flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_tcu_cvt_hitachi_m32r_can"))
        {
            FlashTcuCvtSubaruHitachiM32rCan flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        /*
        * Mitsu TCU
        */
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_tcu_cvt_mitsu_mh8104_can"))
        {
            FlashTcuCvtSubaruMitsuMH8104Can flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }
        else if (configValues->flash_protocol_selected_protocol_name.startsWith("sub_tcu_cvt_mitsu_mh8111_can"))
        {
            FlashTcuCvtSubaruMitsuMH8111Can flash_module(serial, ecuCalDef[rom_number], cmd_type, this);
            connect_signals_and_run_module(&flash_module);
        }

        /*
        * Unknown flashmethod
        */
        else
            QMessageBox::warning(this, tr("Unknown flashmethod"), "Unknown flashmethod! Flashmethod \"" + configValues->flash_protocol_selected_protocol_name + "\" not yet implemented!");
            //ecuOperationsSubaru = new EcuOperationsSubaru(serial, ecuCalDef[rom_number], cmd_type, this);

        if (cmd_type == "read")
        {
            if (ecuCalDef[ecuCalDefIndex]->FullRomData.length())
            {
                QDateTime dateTime = dateTime.currentDateTime();
                QString dateTimeString = dateTime.toString("yyyy-MM-dd_hh'h'mm'm'ss's'");

                if (ecuCalDef[ecuCalDefIndex]->RomId.length())
                    ecuCalDef[ecuCalDefIndex]->FileName = ecuCalDef[ecuCalDefIndex]->RomId + dateTimeString + ".bin";
                else
                    ecuCalDef[ecuCalDefIndex]->FileName = "read_image_" + dateTimeString + ".bin";

                //emit LOG_D("Checking definitions, please wait...";
                auto *readback = ecuCalDef[ecuCalDefIndex];
                const QByteArray rawReadback = readback->FullRomData;
                // The read's size against the MCU's flash size: checksum_correction checked it on this save before ("Bad ROM size!"),
                // and the file of a read is no longer corrected.
                // A verified smaller Hitachi read may have corrected the model.
                // Use the readback metadata, not the stale GUI selection.
                const bool hitachiReadback = rom_checksum_profile::knownMethod(readback->FlashMethod.toStdString());
                const QString readMcu = hitachiReadback && !readback->McuType.isEmpty()
                    ? readback->McuType : configValues->flash_protocol_selected_mcu;
                if (hitachiReadback) {
                    readback->RomInfo.replace(fileActions->FlashMethod, readback->FlashMethod);
                    readback->RomInfo.replace(fileActions->MemModel, readMcu);
                }
                for (int i = 0; flashdevices[i].name; i++)
                {
                    if (readMcu != flashdevices[i].name)
                        continue;
                    uint32_t read_size = rawReadback.size();
                    if (read_size != flashdevices[i].romsize)
                    {
                        QString msg = QString("The ROM read is 0x%1 bytes, %2 has 0x%3. The read may be incomplete; it is saved as read.")
                                          .arg(read_size, 0, 16).arg(flashdevices[i].name).arg(flashdevices[i].romsize, 0, 16);
                        emit LOG_W(msg, true, true);
                        if (configValues->flash_protocol_selected_checksum == "yes")
                            QMessageBox::warning(this, tr("Read ROM"), msg);
                    }
                    break;
                }

                if (fileActions->open_subaru_rom_file(readback, readback->FileName))
                {
                    const int index = ecuCalDefIndex;
                    readback->FullFileName.clear();
                    initialize_document(index, false);
                    ++ecuCalDefIndex;
                    calibrationTreeWidget->buildCalibrationFilesTree(index, ui->calibrationFilesTreeWidget, readback);
                    select_document(index);
                    refresh_document_views(index, false);
                    { QScopedValueRollback<bool> allowSave(documentDialogActive, false); save_document(index, true, &rawReadback); }
                }
                else
                {
                    delete readback;
                    ecuCalDef[ecuCalDefIndex] = nullptr;
                }
            }
            else
            {
                delete ecuCalDef[ecuCalDefIndex];
                ecuCalDef[ecuCalDefIndex] = nullptr;
            }
        }
        else
            ecuCalDef[rom_number]->FullRomData = fullRomDataTmp;

    }
    vbatt_timer->stop();

    serial->reset_connection();
    ecuid.clear();
    ecu_init_complete = false;
    serial->set_is_iso14230_connection(false);
    serial->set_is_29_bit_id(false);
    serial->set_add_iso14230_header(false);
    serial->set_is_can_connection(false);
    serial->set_is_iso15765_connection(false);
    serial->set_serial_port_parity(QSerialPort::NoParity);
    serial->set_serial_port_baudrate("4800");
    emit log_transport_list->currentIndexChanged(log_transport_list->currentIndex());
    serial->change_port_speed("4800");
    ecu_operation_active = false;
    const int activeDocument = selected_document();
    if (activeDocument >= 0) update_protocol_info(activeDocument);
    else refresh_protocol_status();

    return 0;
}

namespace {
QString documentPath(const QString &path)
{
    if (path.isEmpty()) return QString();
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return canonical.isEmpty() ? QDir::cleanPath(info.absoluteFilePath()) : canonical;
}

bool sameDocumentPath(const QString &left, const QString &right)
{
    if (left.isEmpty() || right.isEmpty()) return false;
#ifdef Q_OS_WIN
    return documentPath(left).compare(documentPath(right), Qt::CaseInsensitive) == 0;
#else
    return documentPath(left) == documentPath(right);
#endif
}
}

int MainWindow::selected_document() const
{
    const auto items = ui->calibrationFilesTreeWidget->selectedItems();
    if (items.isEmpty()) return -1;
    QTreeWidgetItem *item = items.first();
    while (item->parent()) item = item->parent();
    const int index = ui->calibrationFilesTreeWidget->indexOfTopLevelItem(item);
    return index >= 0 && index < ecuCalDefIndex ? index : -1;
}

int MainWindow::document_index(quint64 id) const
{
    if (id)
        for (int i = 0; i < ecuCalDefIndex; ++i)
            if (ecuCalDef[i] && ecuCalDef[i]->documentId == id) return i;
    return -1;
}

bool MainWindow::document_capacity_available() const
{
    return ecuCalDefIndex < int(sizeof(ecuCalDef) / sizeof(ecuCalDef[0]));
}

void MainWindow::initialize_document(int index, bool persisted)
{
    auto *cal = ecuCalDef[index];
    cal->documentId = nextDocumentId++;
    cal->documentHistory.initialize(cal->FullRomData, persisted);
}

void MainWindow::select_document(int index)
{
    if (index < 0 || index >= ecuCalDefIndex) return;
    QSignalBlocker files(ui->calibrationFilesTreeWidget);
    QSignalBlocker maps(ui->calibrationDataTreeWidget);
    for (int i = 0; i < ecuCalDefIndex; ++i)
    {
        auto *item = ui->calibrationFilesTreeWidget->topLevelItem(i);
        item->setSelected(i == index);
        item->setCheckState(0, i == index ? Qt::Checked : Qt::Unchecked);
    }
    ui->calibrationFilesTreeWidget->setCurrentItem(ui->calibrationFilesTreeWidget->topLevelItem(index));
    {
        QSignalBlocker mdi(ui->mdiArea);
        const auto id = ecuCalDef[index]->documentId;
        auto *active = ui->mdiArea->activeSubWindow();
        if (active && active->objectName().section(',', 0, 0).toULongLong() != id)
        {
            QMdiSubWindow *target = nullptr;
            for (auto *window : ui->mdiArea->subWindowList())
                if (window->isVisible() && window->objectName().section(',', 0, 0).toULongLong() == id)
                { target = window; break; }
            ui->mdiArea->setActiveSubWindow(target);
        }
    }
    calibrationTreeWidget->buildCalibrationDataTree(ui->calibrationDataTreeWidget, ecuCalDef[index]);
    update_protocol_info(index);
}

void MainWindow::custom_menu_requested(QPoint pos)
{
    if (documentDialogActive) return;
    auto *item = ui->calibrationFilesTreeWidget->itemAt(pos);
    if (!item) return;
    while (item->parent()) item = item->parent();
    select_document(ui->calibrationFilesTreeWidget->indexOfTopLevelItem(item));
    QMenu menu(this);
    menu.addAction(tr("Close selected ROM"), this, SLOT(close_calibration()));
    menu.exec(ui->calibrationFilesTreeWidget->viewport()->mapToGlobal(pos));
}

bool MainWindow::open_calibration_file(QString filename)
{
    if (documentDialogActive) return true;
    QScopedValueRollback<bool> busy(documentDialogActive, true);
    if (filename.isEmpty())
        filename = QFileDialog::getOpenFileName(this, tr("Open ROM file"), configValues->calibration_files_directory, tr("Calibration file (*.bin *.hex)"));
    if (filename.isEmpty()) return true;
    filename = documentPath(filename);
    for (int i = 0; i < ecuCalDefIndex; ++i)
        if (sameDocumentPath(filename, ecuCalDef[i]->FullFileName))
        {
            select_document(i);
            return false;
        }
    if (!document_capacity_available())
    {
        QMessageBox::warning(this, tr("ROM workspace"), tr("Too many open ROM files."));
        return true;
    }
    std::unique_ptr<FileActions::EcuCalDefStructure> cal(new FileActions::EcuCalDefStructure{});
    while (cal->RomInfo.size() < cal->RomInfoStrings.size()) cal->RomInfo.append(" ");
    if (!fileActions->open_subaru_rom_file(cal.get(), filename)) return true;
    const int index = ecuCalDefIndex;
    ecuCalDef[index] = cal.release();
    initialize_document(index, true);
    ++ecuCalDefIndex;
    {
        QSignalBlocker files(ui->calibrationFilesTreeWidget);
        calibrationTreeWidget->buildCalibrationFilesTree(index, ui->calibrationFilesTreeWidget, ecuCalDef[index]);
    }
    select_document(index);
    refresh_document_views(index, false);
    return false;
}

void MainWindow::refresh_document_views(int index, bool bytesChanged)
{
    if (index < 0 || index >= ecuCalDefIndex) return;
    auto *cal = ecuCalDef[index];
    if (bytesChanged)
    {
        fileActions->refresh_calibration_values(cal, cal->documentHistory.changedFirst, cal->documentHistory.changedEnd);
        fileActions->refresh_document_checksum(*cal);
    }
    for (auto *window : ui->mdiArea->subWindowList())
        if (window->isVisible() && window->objectName().section(',', 0, 0).toULongLong() == cal->documentId)
        {
            if (bytesChanged) set_maptablewidget_items(window);
            const int map = window->objectName().section(',', 1, 1).toInt();
            if (map >= 0 && map < cal->NameList.size())
            {
                const QString title = cal->NameList.at(map) + " - " + cal->FileName;
                window->setWindowTitle(title);
                if (window->widget()) window->widget()->setWindowTitle(title);
            }
        }
    if (auto *item = ui->calibrationFilesTreeWidget->topLevelItem(index))
    {
        const bool modified = cal->documentHistory.modified();
        item->setText(0, cal->FileName + (modified ? QStringLiteral(" *") : QString()));
        QFont font = ui->calibrationFilesTreeWidget->font();
        font.setBold(modified);
        item->setFont(0, font);
        item->setToolTip(0, cal->FullFileName + (modified ? tr("\nUnsaved changes") : QString()));
    }
    if (selected_document() == index)
    {
        CalibrationTreeWidget::refreshModifiedMaps(ui->calibrationDataTreeWidget, cal);
        CalibrationTreeWidget::refreshChecksumStatus(ui->calibrationDataTreeWidget, cal);
        if (bytesChanged) update_protocol_info(index);
    }
    emit romDocumentsChanged();
}

void MainWindow::record_rom_edit(int index)
{
    if (index < 0 || index >= ecuCalDefIndex) return;
    auto *cal = ecuCalDef[index];
    // The full bytes, not a formatted cell value, are the source of truth.
    cal->documentHistory.record(cal->FullRomData);
    refresh_document_views(index, true);
}

qint64 MainWindow::document_history(int index, bool redo)
{
    if (documentDialogActive || index < 0 || index >= ecuCalDefIndex) return -1;
    QScopedValueRollback<bool> busy(documentDialogActive, true);
    auto *cal = ecuCalDef[index];
    auto &journal = cal->documentHistory;
    if (!(redo ? journal.redo() : journal.undo())) return -1;
    cal->FullRomData = journal.current;
    refresh_document_views(index, true);
    return journal.changedFirst;
}

bool MainWindow::save_document(int index, bool saveAs, const QByteArray *rawReadback)
{
    if (documentDialogActive || index < 0 || index >= ecuCalDefIndex) return false;
    QScopedValueRollback<bool> busy(documentDialogActive, true);
    auto *cal = ecuCalDef[index];
    QString path = cal->FullFileName;
    if (saveAs || path.isEmpty())
    {
        path = QFileDialog::getSaveFileName(this, tr("Save calibration file"), QDir(configValues->calibration_files_directory).filePath(cal->FileName), tr("Calibration file (*.bin)"));
        if (path.isEmpty()) return false;
        if (!path.endsWith(".bin", Qt::CaseInsensitive)) path += ".bin";
    }
    path = documentPath(path);
    for (int i = 0; i < ecuCalDefIndex; ++i)
        if (i != index && sameDocumentPath(path, ecuCalDef[i]->FullFileName))
        {
            QMessageBox::warning(this, tr("Save ROM"), tr("Another open ROM uses this path."));
            return false;
        }
    // Resolve checksum from this document, on a copy. Cancel or I/O failure
    // must not change the live document, its path, or its saved baseline.
    FileActions::EcuCalDefStructure output = *cal;
    if (rawReadback)
        output.FullRomData = *rawReadback;
    else
    {
        if (!fileActions->checksum_document(output))
            return false;
    }
    if (!rawReadback && output.FullRomData.size() != cal->FullRomData.size())
    {
        QMessageBox::warning(this, tr("Save ROM"), tr("Checksum output has a different size."));
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(output.FullRomData) != output.FullRomData.size() || !file.commit())
    {
        QMessageBox::warning(this, tr("Save ROM"), file.errorString());
        return false;
    }
    // A legacy decoder may pad the in-memory image. The raw readback file
    // must remain byte-exact and must not become that document's saved baseline.
    if (rawReadback && output.FullRomData != cal->FullRomData)
    {
        QMessageBox::warning(this, tr("Read ROM"), tr("Raw readback saved. The normalized editor image remains unsaved."));
        return true;
    }
    const bool changed = cal->documentHistory.record(output.FullRomData);
    cal->FullRomData = output.FullRomData;
    cal->documentHistory.markSaved();
    cal->FullFileName = path;
    cal->FileName = QFileInfo(path).fileName();
    refresh_document_views(index, changed);
    return true;
}

void MainWindow::save_calibration_file()
{
    save_document(selected_document(), false);
}

void MainWindow::save_calibration_file_as()
{
    save_document(selected_document(), true);
}

bool MainWindow::confirm_document_close(int index)
{
    if (index < 0 || index >= ecuCalDefIndex) return true;
    auto *cal = ecuCalDef[index];
    if (!cal->documentHistory.modified()) return true;
    QMessageBox::StandardButton choice;
    {
        QScopedValueRollback<bool> busy(documentDialogActive, true);
        choice = QMessageBox::question(this, tr("Unsaved ROM"), tr("Save changes to %1?").arg(cal->FileName), QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    }
    if (choice == QMessageBox::Save)
    {
        return save_document(index, cal->FullFileName.isEmpty());
    }
    return choice == QMessageBox::Discard;
}

void MainWindow::close_document_maps(int index)
{
    if (index < 0 || index >= ecuCalDefIndex) return;
    const quint64 id = ecuCalDef[index]->documentId;
    for (auto *window : ui->mdiArea->subWindowList())
        if (window->objectName().section(',', 0, 0).toULongLong() == id)
        {
            // No delayed destroyed callback may act on a removed document.
            disconnect(window, &QObject::destroyed, this, &MainWindow::close_calibration_map);
            if (window->widget()) disconnect(window->widget(), nullptr, this, nullptr);
            window->close();
        }
    for (auto &visible : ecuCalDef[index]->VisibleList) visible = "0";
}

void MainWindow::selectable_combobox_item_changed(QString item)
{
    if (documentDialogActive || workspaceClosing) return;
    QScopedValueRollback<bool> busy(documentDialogActive, true);
    auto *widget = qobject_cast<CalibrationMaps *>(sender());
    if (!widget) return;
    const auto ids = widget->objectName().split(',');
    if (ids.size() < 2) return;
    const int rom = document_index(ids.at(0).toULongLong());
    const int map = ids.at(1).toInt();
    if (rom < 0 || map < 0 || map >= ecuCalDef[rom]->NameList.size()) return;
    auto *cal = ecuCalDef[rom];
    if (cal->StorageTypeList.value(map) == "bloblist")
    {
        const int option = cal->SelectionsNameList.value(map).split(',').indexOf(item);
        const QByteArray text = cal->SelectionsValueList.value(map).split(',').value(option).toLatin1();
        const QByteArray bytes = QByteArray::fromHex(text);
        bool ok = false;
        const quint64 address = cal->AddressList.value(map).toULongLong(&ok, 16);
        const int width = cal->SelectionsValueList.value(map).split(',').value(0).size() / 2;
        if (option >= 0 && ok && !bytes.isEmpty() && bytes.size() == width && bytes.toHex().toUpper() == text.toUpper() &&
            address <= (quint64)cal->FullRomData.size() && (quint64)bytes.size() <= (quint64)cal->FullRomData.size() - address)
            cal->FullRomData.replace(address, bytes.size(), bytes);
    }
    // Unsupported legacy selections are not recorded as fictitious byte edits.
    if (selected_document() != rom) select_document(rom);
    record_rom_edit(rom);
}

void MainWindow::checkbox_state_changed(int state)
{
    if (documentDialogActive || workspaceClosing) return;
    QScopedValueRollback<bool> busy(documentDialogActive, true);
    auto *widget = qobject_cast<CalibrationMaps *>(sender());
    if (!widget) return;
    const auto ids = widget->objectName().split(',');
    if (ids.size() < 2) return;
    const int rom = document_index(ids.at(0).toULongLong());
    const int map = ids.at(1).toInt();
    if (rom < 0 || map < 0 || map >= ecuCalDef[rom]->NameList.size()) return;
    auto *cal = ecuCalDef[rom];
    const QStringList states = cal->StateList.value(map).split(',');
    bool ok = false;
    quint64 address = cal->AddressList.value(map).toULongLong(&ok, 16);
    if (cal->RomInfo.value(fileActions->FlashMethod) == "wrx02" && cal->FileSize.toUInt() < (170 * 1024) && address > 0x27FFF)
        address -= 0x8000;
    if (ok)
        for (int i = 0; i + 1 < states.size(); i += 2)
        {
            const QString name = states.at(i);
            if (!((state == Qt::Checked && (name == "on" || name == "enabled")) ||
                  (state == Qt::Unchecked && (name == "off" || name == "disabled")))) continue;
            const QStringList tokens = states.at(i + 1).simplified().split(' ');
            QByteArray bytes;
            for (const auto &token : tokens)
            {
                const uint byte = token.toUInt(&ok, 16);
                if (!ok || byte > 255) { ok = false; break; }
                bytes.append(char(byte));
            }
            if (ok && !bytes.isEmpty() && address <= (quint64)cal->FullRomData.size() &&
                (quint64)bytes.size() <= (quint64)cal->FullRomData.size() - address)
                cal->FullRomData.replace(address, bytes.size(), bytes);
            break;
        }
    if (selected_document() != rom) select_document(rom);
    record_rom_edit(rom);
}

void MainWindow::calibration_files_treewidget_item_selected(QTreeWidgetItem *item)
{
    if (documentDialogActive || !item) return;
    while (item->parent()) item = item->parent();
    manualProtocolDocumentId = 0;
    select_document(ui->calibrationFilesTreeWidget->indexOfTopLevelItem(item));
}

void MainWindow::calibration_data_treewidget_item_selected(QTreeWidgetItem *item)
{
    const int rom = selected_document();
    if (documentDialogActive || rom < 0 || !item || !item->parent() ||
        ui->calibrationDataTreeWidget->indexOfTopLevelItem(item->parent()) < 0) return;
    bool ok = false;
    const int map = item->text(1).toInt(&ok);
    auto *cal = ecuCalDef[rom];
    if (!ok || map < 0 || map >= cal->NameList.size() || cal->NameList.at(map) != item->text(0)) return;
    QScopedValueRollback<bool> busy(documentDialogActive, true);
    for (auto *window : ui->mdiArea->subWindowList())
    {
        if (!window->isVisible() || window->objectName().section(',', 0, 0).toULongLong() != cal->documentId ||
            window->objectName().section(',', 1, 1).toInt() != map) continue;
        if (window == ui->mdiArea->activeSubWindow())
        {
            disconnect(window, &QObject::destroyed, this, &MainWindow::close_calibration_map);
            window->close();
            cal->VisibleList[map] = "0";
            item->setCheckState(0, Qt::Unchecked);
        }
        else
        {
            ui->mdiArea->setActiveSubWindow(window);
            window->setFocus();
            item->setCheckState(0, Qt::Checked);
        }
        return;
    }
    auto *widget = new CalibrationMaps(cal, cal->documentId, map, ui->mdiArea->contentsRect());
    auto *window = ui->mdiArea->addSubWindow(widget);
    if (!window) { delete widget; return; }
    window->setAttribute(Qt::WA_DeleteOnClose, true);
    window->setObjectName(widget->objectName());
    cal->VisibleList[map] = "1";
    item->setCheckState(0, Qt::Checked);
    window->show();
    window->adjustSize();
    window->move(0, 0);
    connect(widget, &CalibrationMaps::selectable_combobox_item_changed, this, &MainWindow::selectable_combobox_item_changed);
    connect(widget, &CalibrationMaps::checkbox_state_changed, this, &MainWindow::checkbox_state_changed);
    if (auto *table = widget->findChild<QTableWidget *>(widget->objectName()))
        connect(table, &QTableWidget::cellDoubleClicked, this, [this, window, table](int row, int col)
        {
            if (documentDialogActive || workspaceClosing || ui->mdiArea->activeSubWindow() != window)
                return;
            const auto *cell = table->item(row, col);
            if (!cell || !(cell->flags() & Qt::ItemIsSelectable) || !(cell->flags() & Qt::ItemIsEnabled))
                return;
            table->setCurrentCell(row, col, QItemSelectionModel::ClearAndSelect);
            set_selected_value(true);
        });
    connect(window, &QObject::destroyed, this, &MainWindow::close_calibration_map);
}

void MainWindow::calibration_data_treewidget_item_expanded(QTreeWidgetItem* item)
{
    if (!item || selected_document() < 0 || documentDialogActive) return;

    int itemIndex = ui->calibrationDataTreeWidget->indexOfTopLevelItem(item);
    int romNumber = selected_document();
    QString categoryName = ui->calibrationDataTreeWidget->topLevelItem(itemIndex)->text(0);

    calibrationTreeWidget->calibrationDataTreeWidgetItemExpanded(ecuCalDef[romNumber], categoryName);
}

void MainWindow::calibration_data_treewidget_item_collapsed(QTreeWidgetItem* item)
{
    if (!item || selected_document() < 0 || documentDialogActive) return;

    int itemIndex = ui->calibrationDataTreeWidget->indexOfTopLevelItem(item);
    int romNumber = selected_document();
    QString categoryName = ui->calibrationDataTreeWidget->topLevelItem(itemIndex)->text(0);

    calibrationTreeWidget->calibrationDataTreeWidgetItemCollapsed(ecuCalDef[romNumber], categoryName);
}

void MainWindow::close_calibration()
{
    if (documentDialogActive) return;
    const int index = selected_document();
    if (index < 0 || !confirm_document_close(index)) return;
    QScopedValueRollback<bool> busy(documentDialogActive, true);
    close_document_maps(index);
    {
        QSignalBlocker files(ui->calibrationFilesTreeWidget);
        QSignalBlocker maps(ui->calibrationDataTreeWidget);
        delete ui->calibrationFilesTreeWidget->takeTopLevelItem(index);
        delete ecuCalDef[index];
        --ecuCalDefIndex;
        for (int i = index; i < ecuCalDefIndex; ++i)
        {
            ecuCalDef[i] = ecuCalDef[i + 1];
            ui->calibrationFilesTreeWidget->topLevelItem(i)->setText(2, QString::number(i));
        }
        ecuCalDef[ecuCalDefIndex] = nullptr;
        if (ecuCalDefIndex) select_document(qMax(0, index - 1));
        else {
            manualProtocolDocumentId = 0;
            ui->calibrationDataTreeWidget->clear();
            refresh_protocol_status();
        }
    }
    emit romDocumentsChanged();
}

void MainWindow::close_calibration_map(QObject *obj)
{
    const auto ids = obj->objectName().split(',');
    if (ids.size() < 2) return;
    const int rom = document_index(ids.at(0).toULongLong());
    const int map = ids.at(1).toInt();
    if (rom < 0 || map < 0 || map >= ecuCalDef[rom]->VisibleList.size()) return;
    for (auto *window : ui->mdiArea->subWindowList())
        if (window != obj && window->isVisible() && window->objectName() == obj->objectName()) return;
    ecuCalDef[rom]->VisibleList[map] = "0";
    if (selected_document() == rom)
    {
        QSignalBlocker maps(ui->calibrationDataTreeWidget);
        for (int i = 0; i < ui->calibrationDataTreeWidget->topLevelItemCount(); ++i)
        {
            auto *category = ui->calibrationDataTreeWidget->topLevelItem(i);
            for (int j = 0; j < category->childCount(); ++j)
            {
                auto *item = category->child(j);
                if (item->text(1) == QString::number(map) && item->text(0) == ecuCalDef[rom]->NameList.value(map))
                    item->setCheckState(0, Qt::Unchecked);
            }
        }
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (warn_logger_busy()) { event->ignore(); return; }
    if (ecu_operation_active || terminal_active || terminal_requested)
    {
        event->ignore();
        return;
    }
    if (documentDialogActive || workspaceClosing) { event->ignore(); return; }
    QScopedValueRollback<bool> closing(workspaceClosing, true);
    for (int i = 0; i < ecuCalDefIndex; ++i)
        if (!confirm_document_close(i)) { event->ignore(); return; }
    for(auto *editor:findChildren<HexEdit *>())
        if(!editor->confirmRawClose()){event->ignore();return;}
    for(auto *editor:findChildren<HexEdit *>()){editor->saveWindowGeometry();editor->hide();}
    event->accept();
    qApp->quit();
}

void MainWindow::close_app()
{
    close();
}

bool MainWindow::logger_owns_transport() const
{
    return ecuLoggerWindow && ecuLoggerWindow->ownsTransport();
}

bool MainWindow::warn_logger_busy()
{
    if (!logger_owns_transport()) return false;
    // A warning must not open a nested modal event loop during a logger read.
    // Keep the logger visible and show a nonblocking message instead.
    statusBar()->showMessage(tr("Adapter busy: stop ECU Logger first."), 8000);
    ecuLoggerWindow->show();
    ecuLoggerWindow->raise();
    if (!findChild<QMessageBox *>("loggerBusyWarning"))
    {
        auto *warning = new QMessageBox(QMessageBox::Warning, tr("Adapter busy"),
            tr("Stop ECU Logger and wait for adapter release before starting another adapter operation."), QMessageBox::Ok, this);
        warning->setObjectName("loggerBusyWarning");
        warning->setAttribute(Qt::WA_DeleteOnClose);
        warning->open();
    }
    return true;
}

QString MainWindow::logger_acquire_blocker()
{
    if (workspaceClosing || documentDialogActive || terminal_active || terminal_requested ||
        ecu_operation_active || ecu_connection_active || interface_operation_active ||
        logger_control_active || logging_state || logparams_read_active || log_send_active ||
        logging_request_active || ecu_init_complete || can_listener_on || simulate_obd_on ||
        haltech_ic7_display_on || serial->responsive_j2534_wait_enabled())
        return tr("The adapter is busy. Disconnect the current owner before starting ECU Logger. No connection was changed.");
    if (tcu_radio_button->isChecked())
        return tr("ECU Logger supports ECU only. Select ECU before connecting.");
    // The logger itself checks the local port and driver before configuring it.
    refresh_logger_source();
    return QString();
}

void MainWindow::refresh_logger_source()
{
    if (!ecuLoggerWindow) return;
    ecuLoggerWindow->setLogTablesFile(configValues->log_custom_tables_file);
    if (logger_owns_transport()) return;
    const int index = serial_port_list->currentIndex();
    const QString port = serial_ports.value(index);
    ecuLoggerWindow->setSource(configValues->romraider_logger_definition_file,
        configValues->flash_protocol_selected_log_transport,
        configValues->flash_protocol_selected_log_protocol, port,
        configValues->datalog_files_directory, configValues->logger_file,
        configValues->subuds_logger_definition_files, configValues->subuds_poll_interval_ms,
        configValues->additional_logger_definition_files);
}

EcuLoggerWindow *MainWindow::show_ecu_logger()
{
    if (workspaceClosing) return nullptr;
    if (!ecuLoggerWindow)
    {
        ecuLoggerWindow = new EcuLoggerWindow(serial, this);
        ecuLoggerWindow->bindAdapters(serial_port_list, refresh_serial_port_list);
        ecuLoggerWindow->setAcquireGuard([this] { return logger_acquire_blocker(); });
        // "Connect → Options..." opens the central Settings on the Logger page.
        ecuLoggerWindow->setSettingsOpener([this] { show_preferences_window(SettingsPageLogger); });
        connect(ecuLoggerWindow, &EcuLoggerWindow::stateChanged, this, &MainWindow::sync_logger_state);
        connect(ecuLoggerWindow, &EcuLoggerWindow::LOG_I, syslogger, &SystemLogger::log_messages);
        connect(ecuLoggerWindow, &EcuLoggerWindow::LOG_W, syslogger, &SystemLogger::log_messages);
    }
    refresh_logger_source();
    ecuLoggerWindow->show();
    ecuLoggerWindow->raise();
    ecuLoggerWindow->activateWindow();
    return ecuLoggerWindow;
}

void MainWindow::sync_logger_state()
{
    const bool owns = logger_owns_transport();
    const bool changed = owns != loggerUiOwned;
    loggerUiOwned = owns;
    if (changed)
    {
        serial_port_list->setEnabled(!owns);
        refresh_serial_port_list->setEnabled(!owns);
        flash_transport_list->setEnabled(!owns);
        log_transport_list->setEnabled(!owns);
        ecu_radio_button->setEnabled(!owns);
        tcu_radio_button->setEnabled(!owns);
    }
    if (!ecuLoggerWindow) return;
    if (owns || changed)
    {
        set_status_bar_label(owns, ecuLoggerWindow->connected(), ecuLoggerWindow->ecuId());
        if (owns) status_bar_connection_label->setText(ecuLoggerWindow->connected()
            ? tr("FastECU | ECU Logger connected | ECU ID: %1").arg(ecuLoggerWindow->ecuId().isEmpty()?tr("--"):ecuLoggerWindow->ecuId())
            : tr("FastECU | ECU Logger owns adapter"));
    }
}

void MainWindow::update_logboxes(QString protocol)
{
    int switchBoxCount = 20;
    int logBoxCount = 12;

    emit LOG_D("Update logboxes with protocol: " + protocol, true, true);

    while(!ui->switchBoxLayout->isEmpty()) {
        QWidget *wg = ui->switchBoxLayout->takeAt(0)->widget();
        delete wg;
    }
    while(!ui->logBoxLayout->isEmpty()) {
        QWidget *wg = ui->logBoxLayout->takeAt(0)->widget();
        delete wg;
    }

    for (int i = 0; i < logValues->lower_panel_switch_id.count(); i++)
    {
        for (int j = 0; j < logValues->log_switch_id.length(); j++)
        {
            if (logValues->lower_panel_switch_id.at(i) == logValues->log_switch_id.at(j) && logValues->log_switch_protocol.at(j) == protocol)
            {
                //emit LOG_D("Switch:" << logValues->log_switch_name.at(j);
                QGroupBox *switchBox = logBoxes->drawLogBoxes("switch", i, switchBoxCount, logValues->log_switch_name.at(j), logValues->log_switch_name.at(j), logValues->log_switch_state.at(j));
                switchBox->setAttribute(Qt::WA_TransparentForMouseEvents);
                ui->switchBoxLayout->addWidget(switchBox);
            }
        }
    }
    for (int i = 0; i < logValues->lower_panel_log_value_id.count(); i++)
    {
        for (int j = 0; j < logValues->log_value_id.length(); j++)
        {
            if (logValues->lower_panel_log_value_id.at(i) == logValues->log_value_id.at(j) && logValues->log_value_protocol.at(j) == protocol)
            {
                //emit LOG_D("Log value:" << logValues->log_value_name.at(j);
                QStringList value_unit = logValues->log_value_units.at(j).split(",");
                QGroupBox *logBox = logBoxes->drawLogBoxes("log", i, logBoxCount, logValues->log_value_name.at(j), value_unit.at(1), logValues->log_value.at(j));
                logBox->setAttribute(Qt::WA_TransparentForMouseEvents);
                ui->logBoxLayout->addWidget(logBox);
            }
        }
    }
}

void MainWindow::update_logbox_values(QString protocol)
{
    int index = 0;
    QString warningMin;
    QString warningMax;
    QString labelText;
    QString label;
    QString unit;

    QScreen *screen = QGuiApplication::primaryScreen();
    QRect size = screen->geometry();

    for (int i = 0; i < logValues->lower_panel_log_value_id.length(); i++){
        QWidget *wg = ui->logBoxLayout->itemAt(i)->widget();
        QVBoxLayout* logVBoxLayout = wg->findChild<QVBoxLayout*>();
        if (logVBoxLayout){
            QLabel* log_label = wg->findChild<QLabel*>("log_label" + QString::number(i));
            if (log_label){

                for (int j = 0; j < logValues->log_value_id.count(); j++)
                {
                    if (logValues->log_value_id.at(j) == logValues->lower_panel_log_value_id.at(i) && logValues->log_value_protocol.at(j) == protocol)
                        index = j;
                }

                unit = logValues->log_value_units.at(index).split(",").at(1);

                labelText = logValues->log_value.at(index);
                labelText.append(" <font size=1px color=grey>");
                labelText.append(unit);
                labelText.append("</font>");

                log_label->setAlignment(Qt::AlignRight);
                log_label->setText(labelText);
                int labelFontSize = size.width() / 90;
                QFont f("Arial",labelFontSize);
                log_label->setFont(f);
            }
        }
    }
    delay(1);
}

void MainWindow::setSplashScreenProgress(QString text, int incValue)
{
    startUpSplashLabel->setText(text);
    int startUpSplashProgressBarValue = startUpSplashProgressBar->value();
    startUpSplashProgressBar->setValue(startUpSplashProgressBarValue += incValue);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}

bool MainWindow::event(QEvent *event)
{
    if (event->type() == QEvent::WindowStateChange)
    {
        if (this->isMaximized())
        {
            //emit LOG_D("Maximize event";
            configValues->window_width = "maximized";
            configValues->window_height = "maximized";
        }
        else
        {
            QString window_width = QString::number(MainWindow::size().width());
            QString window_height = QString::number(MainWindow::size().height());

            configValues->window_width = window_width;
            configValues->window_height = window_height;
        }
        fileActions->save_config_file(configValues);
    }
    else if (event->type() == QEvent::Resize)
    {
        //emit LOG_D("Screen resize event";

        if (isMaximized())
        {
            //emit LOG_D("Window is maximized";
            configValues->window_width = "maximized";
            configValues->window_height = "maximized";
        }
        else
        {
            QString window_width = QString::number(MainWindow::size().width());
            QString window_height = QString::number(MainWindow::size().height());

            configValues->window_width = window_width;
            configValues->window_height = window_height;
        }

        fileActions->save_config_file(configValues);
    }


    return QWidget::event(event);
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    //QScreen *screen = QGuiApplication::primaryScreen();
    //QRect size = screen->geometry();
    QWidget::resizeEvent(event);

    //QString window_width = QString::number(MainWindow::size().width());
    //QString window_height = QString::number(MainWindow::size().height());

    //emit LOG_D("Screen resize event 2";

    QWidget* w = ui->mdiArea->findChild<QWidget*>("gaugeWindow");
    if (w){
        delete w;
    }
}

void MainWindow::set_status_bar_label(bool serialConnectionState, bool ecuConnectionState, QString romId)
{
    QString connectionStatusString;

    QString softwareVersionString = "FastECU";
    if (ecuConnectionState){
        connectionStatusString = "ECU connected";
        status_bar_connection_label->setStyleSheet("QLabel { background-color : green; color : white; color: white;}");
    }
    else if(serialConnectionState){
        connectionStatusString = "ECU not connected";
        status_bar_connection_label->setStyleSheet("QLabel { background-color : yellow; color : white; color: black;}");
    }
    else{
        connectionStatusString = "Serial port unavailable";
        status_bar_connection_label->setStyleSheet("QLabel { background-color : red; color : white; color: white;}");
    }
    QString romIdString = "ECU ID: " + romId;
    QString statusBarString = softwareVersionString + " | " + connectionStatusString + " | " + romIdString;
    status_bar_connection_label->setText(statusBarString);
}

void MainWindow::delay(int n)
{
    QTime dieTime = QTime::currentTime().addMSecs(n);
    while (QTime::currentTime() < dieTime)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}

void MainWindow::add_new_ecu_definition_file()
{
    QString filename;
    QObject* obj = sender();
    QListWidget* definition_files = obj->parent()->parent()->findChild<QListWidget*>("ecu_definition_files_list");

    QFileDialog openDialog;
    openDialog.setDefaultSuffix("xml");
    filename = QFileDialog::getOpenFileName(this, tr("Select definition file"), configValues->definition_files_directory, tr("ECU definition file (*.xml)"));

    if (filename.isEmpty())
    {
        QMessageBox::information(this, tr("ECU definition file"), "No file selected");
    }
    else
    {
        definition_files->addItem(filename);
        configValues->romraider_definition_files.append(filename);
        fileActions->save_config_file(configValues);
    }

}

void MainWindow::remove_ecu_definition_file()
{
    QObject* obj = sender();
    QListWidget* definition_files = obj->parent()->parent()->findChild<QListWidget*>("ecu_definition_files_list");
    QList<QModelIndex> index = definition_files->selectionModel()->selectedIndexes();

    int row = 0;
    for (int i = index.length() - 1; i >= 0; i--)
    {
        row = index.at(i).row();
        definition_files->model()->removeRow(row);
        configValues->romraider_definition_files.removeAt(row);
    }
    if (index.length() > 0)
        fileActions->save_config_file(configValues);
}

void MainWindow::add_new_logger_definition_file()
{

}

void MainWindow::remove_logger_definition_file()
{

}

QString MainWindow::parse_message_to_hex(QByteArray received)
{
    QString msg;

    for (int i = 0; i < received.length(); i++)
    {
        msg.append(QString("%1 ").arg((uint8_t)received.at(i),2,16,QLatin1Char('0')));
    }

    return msg;
}

QString MainWindow::parse_ecuid(QByteArray received)
{
    QString msg;
    received.remove(0, 8);
    received.remove(5, received.length() - 5);

    for (int i = 0; i < received.length(); i++)
    {
        msg.append(QString("%1").arg((uint8_t)received.at(i),2,16,QLatin1Char('0')).toUpper());
    }

    return msg;
}

bool MainWindow::eventFilter(QObject *target, QEvent *event)
{
    Q_UNUSED(target)
    //Filter all mouse and keyboard events for splashscreen
    if (target == netSplash)
        if(     (event->type() == QEvent::MouseButtonPress) ||
                (event->type() == QEvent::MouseButtonDblClick) ||
                (event->type() == QEvent::MouseButtonRelease) ||
                (event->type() == QEvent::KeyPress) ||
                (event->type() == QEvent::KeyRelease))
            return true;

    return false;
}

template <typename FLASH_CLASS>
FLASH_CLASS* MainWindow::connect_signals_and_run_module(FLASH_CLASS *object)
{
    //To successfully connect an overloaded signal,
    //one should provide a suitable template parameter to connect()
    QObject::connect<void (FLASH_CLASS::*)(QString)>(object, &FLASH_CLASS::external_logger,
                                                     this, &MainWindow::external_logger);
    QObject::connect<void (FLASH_CLASS::*)(int)>(object, &FLASH_CLASS::external_logger,
                                                 this, &MainWindow::external_logger_set_progressbar_value);

    //If signal is not overloaded, QObject::connect<> template will deduce type automatically
    QObject::connect(object, &FLASH_CLASS::LOG_E, syslogger, &SystemLogger::log_messages);
    QObject::connect(object, &FLASH_CLASS::LOG_W, syslogger, &SystemLogger::log_messages);
    QObject::connect(object, &FLASH_CLASS::LOG_I, syslogger, &SystemLogger::log_messages);
    QObject::connect(object, &FLASH_CLASS::LOG_D, syslogger, &SystemLogger::log_messages);

    // Stop in the operation window (ecu_operations.ui), for a read only: every module's closeEvent sets its kill_process, which its read
    // loop checks before each page. The close event is sent to the module rather than close() called, so the window and its log stay
    // open until the read has stopped. Writes have no Stop: a write stopped midway leaves the flash half-written.
    QPushButton *stop_button = object->template findChild<QPushButton*>("stopButton");
    if (stop_button)
    {
        stop_button->setVisible(ecu_operation_cmd_type == "read");
        QObject::connect(stop_button, &QPushButton::clicked, object, [object, stop_button]() {
            if (auto *hitachi = qobject_cast<FlashEcuSubaruHitachiSH72543rCan *>(object)) {
                hitachi->request_stop();
                return;
            }
            stop_button->setEnabled(false);
            stop_button->setText("Stopping...");
            emit object->LOG_I("Stopping the read after the current request...", true, true);
            QCloseEvent close_event;
            QCoreApplication::sendEvent(object, &close_event);
        });
    }

    object->run();
    if (stop_button)
        stop_button->setVisible(false);
    return object;
}

//External logger slot for string messages
void MainWindow::external_logger(QString message)
{
    emit LOG_D(Q_FUNC_INFO, true, false);
    emit LOG_D(" " + message, false, true);
    if (remote_utility->isValid())
        remote_utility->send_log_window_message(message);
}

//External progress bar slot
void MainWindow::external_logger_set_progressbar_value(int value)
{
    emit LOG_D(Q_FUNC_INFO, true, false);
    emit LOG_D(" " + QString::number(value), false, true);
    if (remote_utility->isValid())
        remote_utility->set_progressbar_value(value);
}

void MainWindow::send_message_to_log_window(QString msg)
{
    // EcuOperationsWindow
    QDialog *ecuOperationsWindow = this->findChild<QDialog*>("EcuOperationsWindow");
    if (ecuOperationsWindow)
    {
        //emit LOG_D("Found ecuOperationsWindow", true, true);
        QTextEdit *textEdit = ecuOperationsWindow->findChild<QTextEdit*>("text_edit");
        if (textEdit)
        {
            // Append at the end even when the operator moved the cursor.
            textEdit->moveCursor(QTextCursor::End);
            textEdit->insertPlainText(msg);
            textEdit->ensureCursorVisible();
        }
    }
    QDialog *biuOperationsSubaruWindow = this->findChild<QDialog*>("BiuOperationsSubaruWindow");
    if (biuOperationsSubaruWindow)
    {
        //emit LOG_D("Found biuOperationsSubaruWindow", true, true);
        QTextEdit *textEdit = biuOperationsSubaruWindow->findChild<QTextEdit*>("text_edit");
        if (textEdit)
        {
            //emit LOG_D("Found biuOperationsSubaruWindow->textEdit", true, true);
            textEdit->insertPlainText(msg);
            textEdit->ensureCursorVisible();
        }
    }
    QDialog *dtcOperationsWindow = this->findChild<QDialog*>("DtcOperationsWindow");
    if (dtcOperationsWindow)
    {
        //emit LOG_D("Found dtcOperationsWindow", true, true);
        QTextEdit *textEdit = dtcOperationsWindow->findChild<QTextEdit*>("text_edit");
        if (textEdit)
        {
            //emit LOG_D("Found dtcOperationsWindow->textEdit", true, true);
            textEdit->insertPlainText(msg);
            textEdit->ensureCursorVisible();
        }
    }
}

void MainWindow::update_vbatt()
{
    if (logger_owns_transport()) return;
    if (serial->responsive_j2534_wait_enabled())
        return;
    unsigned long vBatt = 0;

    if (terminal_active || terminal_requested || interface_operation_active || !serial->get_use_openport2_adapter())
        return;

    QScopedValueRollback<bool> polling(interface_operation_active, true);
    vBatt = serial->read_vbatt();

    QDialog *ecuOperationsWindow = this->findChild<QDialog*>("EcuOperationsWindow");
    if (ecuOperationsWindow)
    {
        //emit LOG_D("Found ecuOperationsWindow", true, true);
        QLabel *vBattLabel = ecuOperationsWindow->findChild<QLabel*>("vBattLabel");
        if (vBattLabel)
        {
            //emit LOG_D("Found ecuOperationsWindow->vBattLabel", true, true);
            QString vBattText = QString("Battery: %1").arg(vBatt/1000.0, 0, 'f', 3) + " V";
            vBattLabel->setText(vBattText);
            emit LOG_D(vBattText, true, true);
        }
    }
    QDialog *biuOperationsSubaruWindow = this->findChild<QDialog*>("BiuOperationsSubaruWindow");
    if (biuOperationsSubaruWindow)
    {
        //emit LOG_D("Found biuOperationsSubaruWindow", true, true);
        QLabel *vBattLabel = biuOperationsSubaruWindow->findChild<QLabel*>("vBattLabel");
        if (vBattLabel)
        {
            //emit LOG_D("Found biuOperationsSubaruWindow->vBattLabel", true, true);
            QString vBattText = QString("Battery: %1").arg(vBatt/1000.0, 0, 'f', 3) + " V";
            vBattLabel->setText(vBattText);
            emit LOG_D(vBattText, true, true);
        }
    }
    QDialog *dtcOperationsWindow = this->findChild<QDialog*>("DtcOperationsWindow");
    if (dtcOperationsWindow)
    {
        //emit LOG_D("Found dtcOperationsWindow", true, true);
        QLabel *vBattLabel = dtcOperationsWindow->findChild<QLabel*>("vBattLabel");
        if (vBattLabel)
        {
            //emit LOG_D("Found dtcOperationsWindow->vBattLabel", true, true);
            QString vBattText = QString("Battery: %1").arg(vBatt/1000.0, 0, 'f', 3) + " V";
            vBattLabel->setText(vBattText);
            emit LOG_D(vBattText, true, true);
        }
    }
    QDialog *dataTerminalWindow = this->findChild<QDialog*>("DataTerminalWindow");
    if (dataTerminalWindow)
    {
        emit LOG_D("Found dataTerminalWindow", true, true);
        QLabel *vBattLabel = dataTerminalWindow->findChild<QLabel*>("vBattLabel");
        if (vBattLabel)
        {
            emit LOG_D("Found dataTerminalWindow->vBattLabel", true, true);
            QString vBattText = QString("Battery: %1").arg(vBatt/1000.0, 0, 'f', 3) + " V";
            vBattLabel->setText(vBattText);
            emit LOG_D(vBattText, true, true);
        }
    }
}
