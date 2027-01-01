#ifndef APP_SETTINGS_H
#define APP_SETTINGS_H

#include <QDir>
#include <QFileInfo>
#include <QObject>
#include <QSettings>
#include <QString>

#include "user_paths.h"

// Single source of truth for the two portable stores shared between the
// logger window, the Settings dialog and the Log Viewer. The files stay where
// they always were (profile folder for the logger, config folder for the
// viewer); only the path/compat logic is shared here so no component can
// drift to a duplicate location.
namespace app_settings {

inline QString loggerIniFile(const QString &profileFile)
{
    const QString dir = profileFile.isEmpty() ? user_paths::defaultRoot()
                                              : QFileInfo(profileFile).absolutePath();
    return QDir(dir).filePath("ecu_logger.ini");
}

inline QSettings *loggerSettings(QObject *parent, const QString &profileFile)
{
    return new QSettings(loggerIniFile(profileFile), QSettings::IniFormat, parent);
}

inline QSettings *logViewerSettings(QObject *parent, const QString &configDir)
{
    return configDir.isEmpty()
        ? new QSettings(QSettings::IniFormat, QSettings::UserScope, "FastECU", "LogViewer", parent)
        : new QSettings(QDir(configDir).filePath("log_viewer.ini"), QSettings::IniFormat, parent);
}

// The batch polling option was renamed from "fastPoll"; an existing saved
// choice under the old key must survive an update.
inline bool batchPolling(const QSettings &settings)
{
    return settings.contains("batchPolling")
        ? settings.value("batchPolling").toBool()
        : settings.value("fastPoll", true).toBool();
}

} // namespace app_settings

#endif // APP_SETTINGS_H
