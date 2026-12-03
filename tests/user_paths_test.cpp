// Native Qt helper smoke test. All writes are confined to QTemporaryDir.
#include "user_paths.h"
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTextStream>
#include <cstdlib>

static unsigned checks = 0;
static void require(bool ok, const char *description)
{
    ++checks;
    if (!ok) {
        QTextStream(stderr) << "FAIL: " << description << '\n';
        std::exit(1);
    }
}

static void writeFixture(const QString &path, const QByteArray &bytes)
{
    require(QDir().mkpath(QFileInfo(path).absolutePath()), "create fixture directory");
    QSaveFile file(path);
    require(file.open(QIODevice::WriteOnly), "open fixture");
    require(file.write(bytes) == bytes.size(), "write fixture");
    require(file.commit(), "commit fixture");
}

static QByteArray readFixture(const QString &path)
{
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), "read fixture/resource");
    return file.readAll();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    using namespace user_paths;
    QTemporaryDir tmp;
    require(tmp.isValid(), "temporary root");
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString expected = documents.isEmpty() ? QDir(QDir::homePath()).filePath("Documents") : documents;
    require(defaultRoot() == directoryPath("FastECU", expected), "native Documents location");
    const QString root = tmp.path() + "/Documents with spaces/FastECU/";
    const QString target = root + "config/fastecu.cfg";
    const QString legacy = tmp.path() + "/Old AppData/FastECU";
    const QString old = legacy + "/beta8/config/fastecu.cfg";
    require(configSource(target, root, "beta8", {}).file == ":/config/fastecu.cfg", "fresh template");
    require(!readFixture(":/config/fastecu.cfg").isEmpty(), "embedded settings template");
    require(!readFixture(":/config/protocols.cfg").isEmpty(), "embedded protocol catalog");
    writeFixture(old, "legacy settings");
    writeFixture(legacy + "/beta9/config/fastecu.cfg", "other version");
    require(previousConfig(legacy, "beta8") == old, "legacy exact-version preference");
    require(configSource(target, root, "beta8", {legacy}).file == old, "migration source");
    const QString portable = tmp.path() + "/backup/runtime";
    const QString original = tmp.path() + "/deployment/dist/runtime";
    const QString appDir = tmp.path() + "/new application/runtime";
    writeFixture(portable + "/config/fastecu.cfg", "legacy portable settings");
    writeFixture(appDir + "/legacy-profile.txt", portable.toUtf8() + '\n' + original.toUtf8() + '\n');
    const auto source = portableProfile(appDir);
    require(source.file == portable + "/config/fastecu.cfg", "portable migration source");
    require(source.movedFrom == original, "original portable root");
    require(configSource(target, root, "beta8", {legacy}, source).file == source.file, "portable precedence");
    require(sourceRoot(source.file, root) == portable + '/', "portable root");
    require(importedPath(original + "/definitions/map.xml", portable, original) == portable + "/definitions/map.xml", "moved definition path");
    require(importedPath(original + "-other/map.xml", portable, original) == original + "-other/map.xml", "unrelated path preserved");
    require(importedPath("definitions/rr.xml", portable, original) == portable + "/definitions/rr.xml", "relative paths are source-relative");
    require(QDir().mkpath(portable + "/calibrations"), "create old default dir");
    require(dataDirectory("calibrations", portable, root, "calibrations") == root + "calibrations/", "empty default moves to new profile");
    writeFixture(portable + "/calibrations/rom.bin", "synthetic ROM");
    require(dataDirectory(original + "/calibrations", portable, root, "calibrations", original) == portable + "/calibrations/", "retain nonempty old data directory");
    require(dataDirectory(tmp.path() + "/offline", portable, root, "datalogs") == tmp.path() + "/offline/", "retain offline custom path");
    writeFixture(target, "new profile");
    require(configSource(target, root, "future release", {legacy}, source).file == target, "flat profile survives version change");
    require(readFixture(target) == "new profile" && readFixture(old) == "legacy settings", "source and destination remain intact");
    const QString pf86 = tmp.path() + "/Program Files (x86)";
    const QString pf32 = tmp.path() + "/Program Files";
    const QString suffix = "/OpenECU/EcuFlash/rommetadata/";
    require(QDir().mkpath(pf86 + suffix) && QDir().mkpath(pf32 + suffix), "create simulated EcuFlash installations");
    require(findEcuFlash({pf86, pf32}) == pf86 + suffix, "prefer x86 EcuFlash folder on x64");
    require(findEcuFlash({QString(), pf32}) == pf32 + suffix, "Win32 EcuFlash folder");
    require(findEcuFlash({tmp.path() + "/missing"}).isEmpty(), "no fabricated definition path");
    const QString kernel = "ssmk_can_sh7055.bin";
    require(kernelFile(root + "kernels", kernel) == ":/kernels/" + kernel, "bundled kernel default");
    const QByteArray stock = readFixture(kernelFile(root + "kernels", kernel));
    require(!stock.isEmpty(), "native QFile reads embedded kernel");
    writeFixture(root + "kernels/" + kernel, "stale local copy");
    require(kernelFile(root + "kernels", kernel) == ":/kernels/" + kernel, "stale local file cannot override stock");
    require(readFixture(kernelFile(root + "kernels", kernel)) == stock, "resource content unchanged");
    require(kernelFile(root+"kernels",kernel,true)==root+"kernels/"+kernel,"explicit external kernel");
    require(kernelFile(root+"kernels","../bad.bin",true).isEmpty(),"reject kernel traversal");
    writeFixture(root+"config/menu.cfg","custom menu");
    require(configResource(root+"config","menu.cfg")==":/config/menu.cfg","embedded menu default");
    require(configResource(root+"config","menu.cfg",true)==root+"config/menu.cfg","explicit external menu");
    require(readFixture(root + "kernels/" + kernel) == "stale local copy", "old file preserved");
    const QString custom = "custom-not-bundled.bin";
    writeFixture(root + "kernels/" + custom, "custom kernel fixture");
    require(kernelFile(root + "kernels", custom) == root + "kernels/" + custom, "custom non-bundled file fallback");
    require(!readFixture(":/kernels/ssmk_tcu_kline_sh7054.bin").isEmpty(), "additional stock resource is available");
    QTextStream(stdout) << "PASS " << checks << " native Qt path/resource assertions\n";
    return 0;
}
