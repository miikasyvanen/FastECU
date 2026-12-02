#include <QCommandLineParser>
#include "mainwindow.h"
#include "window_fit.h"

#include <QApplication>
#include <QSettings>
#include <QMessageBox>
#include "user_paths.h"

int main(int argc, char *argv[])
{
    bool debug_console = false;

    QCommandLineParser cmdParser;
    cmdParser.setApplicationDescription("FastECU - software to work on and modify ECUs");
    cmdParser.addHelpOption();
    QCommandLineOption cmdHost(QStringList() << "s" << "host",
                               "Remote host address and port, for example 127.0.0.1:33314, local:33315",
                               "host:port");
    cmdParser.addOption(cmdHost);
    QCommandLineOption cmdPassword(QStringList() << "p" << "password",
                                   "Remote host password",
                                   "password");
    cmdParser.addOption(cmdPassword);
    QCommandLineOption cmdDebug(QStringList() << "d" << "debug",
                                "Enable console debug output");
    cmdParser.addOption(cmdDebug);
    QCommandLineOption cmdPortable("portable", "Use an explicit portable profile directory (no host profile migration)", "directory");
    QCommandLineOption cmdExternal("external-resources", "Opt in to validated external menu/protocol catalogs and external kernel overrides");
    cmdParser.addOption(cmdPortable);
    cmdParser.addOption(cmdExternal);

    //Locate debug option before QCommandLineParser to open console properly
    for (int i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "-d") ||
            !strcmp(argv[i], "--debug") ||
            !strcmp(argv[i],  "-debug"))
            debug_console = true;
    }

#ifdef _WIN32
    if (!debug_console)
    {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            freopen("CONOUT$", "w", stdout);
            freopen("CONOUT$", "w", stderr);
        }
    }
    else
    {
        if (AttachConsole(ATTACH_PARENT_PROCESS) || AllocConsole()) {
            freopen("CONOUT$", "w", stdout);
            freopen("CONOUT$", "w", stderr);
        }
    }
#else
    Q_UNUSED(debug_console) // the console option only matters on Windows
#endif

    int return_code;

    do
    {
        QApplication a(argc, argv);
        QCoreApplication::setOrganizationName(QStringLiteral("FastECU"));
        QCoreApplication::setApplicationName(QStringLiteral("FastECU"));

        //Parser works only after QApplication initialization
        cmdParser.process(a);

        QString addr = cmdParser.value(cmdHost);
        QString password = cmdParser.value(cmdPassword);

        QString portableDirectory;
        if(cmdParser.isSet(cmdPortable)){
            const QString requested=QDir::fromNativeSeparators(cmdParser.value(cmdPortable).trimmed());
            if(!QDir::isAbsolutePath(requested)||requested.startsWith(":/")||!QDir().mkpath(requested)){
                QMessageBox::critical(nullptr,QObject::tr("Portable profile"),QObject::tr("Choose a writable absolute directory for --portable."));return 1;
            }
            portableDirectory=user_paths::directoryPath(requested,QDir::currentPath());
            // Keep normal UI settings in the same profile. Explicit registry
            // access for installed J2534 drivers is intentionally unchanged.
            QSettings::setDefaultFormat(QSettings::IniFormat);
            QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,portableDirectory+"settings");
            QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,portableDirectory+"settings/system");
        }
        MainWindow w(addr, password, nullptr,portableDirectory,cmdParser.isSet(cmdExternal));

        QScreen *screen = QGuiApplication::primaryScreen();
        QRect  screenGeometry = screen->geometry();
        w.move(screenGeometry.center() - w.rect().center());

        WindowFit::wrapCentral(&w);
        WindowFit::attach(&w);
        w.show();

        return_code = a.exec();
    } while (return_code == RESTART_CODE);

    return return_code;
}
