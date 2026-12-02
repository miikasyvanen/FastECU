#ifndef ROM_INSPECTOR_DEFS_H
#define ROM_INSPECTOR_DEFS_H
#include "rom_inspector_core.h"
#include <QByteArray>
#include <QStringList>
#include <QVector>
#include <functional>

class FileActions;
namespace rom_inspector {
using Reader = std::function<QByteArray(qint64,qint64)>;
struct SeriesScaling {
    QString unit, storage, endian, expression, inverse, format, minimum, maximum, fine, coarse;
    QStringList labels, choices;
};
struct Series : SeriesScaling {
    Span bytes;
    qint64 xmlAddress=-1; // declared base, before startpos is applied
    QString name;
    QStringList fixed;
    std::vector<SeriesScaling> alternatives;
    bool declared=false;
    bool valid() const {return bytes.count>0 || !fixed.isEmpty();}
};
struct Map {
    QString name, category, type, description;
    int columns=0, rows=0;
    Series data, x, y;
    DefinitionFields definition;
};
struct Definitions {
    QString source, id, path, notice, flashMethod;
    QString xmlFlashMethod, memModel, xmlMake, xmlChecksumModule, checksumProtocol, checksumPolicy, checksumNotice;
    QVector<Map> maps;
    int rejected=0;
    qint64 idAddress=-1;
    QByteArray idBytes;
};
using Loader = std::function<Definitions(qint64,const Reader &)>;
// Match on bytes in the actual ROM, not on its filename or current protocol.
Definitions loadDefinitions(FileActions &files,qint64 size,const Reader &read);
} // namespace rom_inspector
#endif
