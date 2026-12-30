#ifndef USER_PATHS_H
#define USER_PATHS_H

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QStringList>

namespace user_paths {

inline QString absolutePath(const QString &path, const QString &base)
{
    const QString value = QDir::fromNativeSeparators(path.trimmed());
    if (value.isEmpty()) return QString();
    return QDir::cleanPath(QDir::isAbsolutePath(value) ? value : QDir(QDir::fromNativeSeparators(base)).absoluteFilePath(value));
}

inline QString directoryPath(const QString &path, const QString &base)
{
    QString value = absolutePath(path, base);
    if (!value.isEmpty() && !value.endsWith('/')) value.append('/');
    return value;
}

inline QString defaultRoot()
{
    QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (documents.isEmpty()) documents = QDir(QDir::homePath()).filePath("Documents");
    return directoryPath("FastECU", documents);
}

inline QString logCustomTablesFile(const QString &configured = QString())
{
    return absolutePath(configured.trimmed().isEmpty() ? QStringLiteral("log_custom_tables.xml") : configured, defaultRoot());
}

inline QStringList legacyRoots()
{
    QStringList roots;
#ifdef Q_OS_WIN
    const QString local = QDir::fromNativeSeparators(qEnvironmentVariable("LOCALAPPDATA"));
    if (QDir::isAbsolutePath(local)) roots.append(directoryPath("FastECU", local));
    roots.append(directoryPath("AppData/Local/FastECU", QDir::homePath()));
#else
    roots.append(directoryPath(".config/FastECU", QDir::homePath()));
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (!config.isEmpty()) roots.append(directoryPath("FastECU", config));
#endif
    roots.removeDuplicates();
    return roots;
}

inline bool present(const QString &path)
{
    const QFileInfo info(path);
    return info.exists() || info.isSymLink();
}

// Legacy version directories are migration sources, never new profile targets.
inline QString previousConfig(const QString &root, const QString &version)
{
    if (root.isEmpty() || !QDir(root).exists()) return QString();
    const QString flat = QDir(root).filePath("config/fastecu.cfg");
    if (present(flat)) return flat;
    const QString exact = QDir(root).filePath(version + "/config/fastecu.cfg");
    if (present(exact)) return exact;
    QFileInfo latest;
    const QFileInfoList versions = QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &dir : versions)
    {
        const QFileInfo candidate(QDir(dir.absoluteFilePath()).filePath("config/fastecu.cfg"));
        if (candidate.isFile() && (!latest.isFile() || candidate.lastModified() > latest.lastModified()))
            latest = candidate;
    }
    return latest.isFile() ? latest.absoluteFilePath() : QString();
}

struct ProfileSource
{
    QString file;
    QString movedFrom;
};

// A legacy build may have been used as a portable profile. The deployment
// script preserves it outside build/dist and records its old and new roots.
// This is an import source only. The new executable never writes to it.
inline ProfileSource portableProfile(const QString &appDir)
{
    const QString local = QDir(appDir).filePath("config/fastecu.cfg");
    if (QFileInfo::exists(QDir(appDir).filePath("build.txt")) && present(local))
        return {local, QString()};
    QFile record(QDir(appDir).filePath("legacy-profile.txt"));
    if (!record.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    const QString root = QDir::fromNativeSeparators(QString::fromUtf8(record.readLine(65536)).trimmed());
    const QString old = QDir::fromNativeSeparators(QString::fromUtf8(record.readLine(65536)).trimmed());
    if (!QDir::isAbsolutePath(root) || !QDir::isAbsolutePath(old) || !record.atEnd()) return {};
    const QString file = QDir(root).filePath("config/fastecu.cfg");
    if (!present(file)) return {};
    return {file, old};
}

// Existing destination settings always take precedence, even if unreadable or
// malformed. In that case the caller reports the error and does not overwrite.
inline ProfileSource configSource(const QString &target, const QString &root,
                                  const QString &version, const QStringList &legacy,
                                  const ProfileSource &portable = {})
{
    if (present(target)) return {target, QString()};
    QString source = previousConfig(root, version);
    if (!source.isEmpty()) return {source, QString()};
    if (!portable.file.isEmpty()) return portable;
    for (const QString &oldRoot : legacy)
    {
        source = previousConfig(oldRoot, version);
        if (!source.isEmpty()) return {source, QString()};
    }
    return {QStringLiteral(":/config/fastecu.cfg"), QString()};
}

inline QString sourceRoot(const QString &source, const QString &targetRoot)
{
    return source.startsWith(":/") ? targetRoot
        : directoryPath("..", QFileInfo(source).absolutePath());
}

inline Qt::CaseSensitivity pathCase()
{
#ifdef Q_OS_WIN
    return Qt::CaseInsensitive;
#else
    return Qt::CaseSensitive;
#endif
}

inline bool samePath(const QString &a, const QString &b)
{
    return a.compare(b, pathCase()) == 0;
}

// Remap paths inside a preserved legacy runtime to its actual backup. Do not
// remap external definitions, removable disks or similarly prefixed siblings.
inline QString importedPath(const QString &path, const QString &sourceBase,
                            const QString &movedFrom = QString())
{
    const QString value = absolutePath(path, sourceBase);
    if (value.isEmpty() || movedFrom.isEmpty()) return value;
    const QString old = directoryPath(movedFrom, sourceBase);
    if (!old.isEmpty() && samePath(value, QDir::cleanPath(old)))
        return QDir::cleanPath(sourceBase);
    if (!old.isEmpty() && value.startsWith(old, pathCase()))
        return absolutePath(value.mid(old.size()), sourceBase);
    return value;
}

// Existing nonempty data folders stay where the user left them; new and empty
// generated defaults use the flat profile. Do not erase a custom offline path.
inline QString dataDirectory(const QString &path, const QString &sourceBase,
                             const QString &targetBase, const QString &name,
                             const QString &movedFrom = QString())
{
    const QString target = directoryPath(name, targetBase);
    const QString value = directoryPath(importedPath(path, sourceBase, movedFrom), sourceBase);
    if (value.isEmpty() || samePath(value, target)) return target;
    if (samePath(value, directoryPath(name, sourceBase)))
    {
        const QDir old(value);
        if (!old.exists() || old.entryList(QDir::AllEntries | QDir::NoDotAndDotDot |
                                           QDir::Hidden | QDir::System).isEmpty()) return target;
    }
    const QString normalized = value.toLower();
    const QString suffix = QStringLiteral("/") + name.toLower() + "/";
    if (normalized.endsWith(suffix) &&
        (normalized.contains("/deployment/dist/") || normalized.contains("/deployment/build/")) &&
        !QDir(value).exists()) return target;
    return value;
}

// Embedded resources remain authoritative unless the operator opts in.
inline QString configResource(const QString &directory,const QString &name,bool overrides=false)
{
    const QString external=QDir(directory).filePath(name);
    const QString resource=QStringLiteral(":/config/")+name;
    return overrides&&present(external)?external:resource;
}
// Do not accept path components in a protocol kernel filename. The external
// override is selected explicitly; a missing/invalid file is not substituted.
inline QString kernelFile(const QString &directory, const QString &name,bool overrides=false)
{
    if(name.trimmed().isEmpty())return QString();
    if(QFileInfo(name).fileName()!=name||name.contains("/")||name.contains("\\")||name.contains(":"))return QString();
    const QString resource = QStringLiteral(":/kernels/") + name;
    const QString external=QDir(directory).filePath(name);
    return overrides&&present(external)?external:(QFileInfo(resource).isFile()?resource:external);
}

inline QString findEcuFlash(const QStringList &programFiles)
{
    for (const QString &root : programFiles)
    {
        const QString base = QDir::fromNativeSeparators(root.trimmed());
        if (!QDir::isAbsolutePath(base)) continue;
        const QString candidate = directoryPath("OpenECU/EcuFlash/rommetadata", base);
        if (QDir(candidate).exists()) return candidate;
    }
    return QString();
}

inline QString installedEcuFlash()
{
#ifdef Q_OS_WIN
    // EcuFlash is normally x86. ProgramFiles(x86) is absent on 32-bit Windows.
    // ProgramW6432 also covers the native 64-bit directory from a WOW64 process.
    QStringList roots;
    roots << qEnvironmentVariable("ProgramFiles(x86)")
          << qEnvironmentVariable("ProgramFiles")
          << qEnvironmentVariable("ProgramW6432");
    const QString drive = qEnvironmentVariable("SystemDrive");
    if (!drive.isEmpty())
        roots << drive + "/Program Files (x86)" << drive + "/Program Files";
    roots.removeDuplicates();
    return findEcuFlash(roots);
#else
    return QString();
#endif
}

} // namespace user_paths
#endif
