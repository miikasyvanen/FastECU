#include "rom_inspector_defs.h"
#include "file_actions.h"
#include "rom_checksum_profile.h"
#include <QFileInfo>

namespace rom_inspector {
namespace {
using Cal = FileActions::EcuCalDefStructure;
QString q(const std::string &s) { return QString::fromStdString(s); }
QStringList strings(const std::vector<std::string> &values) {
    QStringList result;
    for (const auto &value : values) result << q(value);
    return result;
}
SeriesScaling convertScale(const definition_resolver::Scale &scale) {
    SeriesScaling result;
    result.storage=q(scale.storage);result.endian=q(scale.endian);result.unit=q(scale.unit);
    result.expression=q(scale.from);result.inverse=q(scale.to);result.format=q(scale.format);
    result.minimum=q(scale.minimum);result.maximum=q(scale.maximum);
    result.fine=q(scale.fine);result.coarse=q(scale.coarse);
    result.labels=strings(scale.labels);result.choices=strings(scale.choices);
    return result;
}
Series convertSeries(const definition_resolver::Series &source, qint64 size) {
    Series result;
    result.declared=source.present;result.name=q(source.name);result.fixed=strings(source.fixed);
    result.bytes=source.layout;result.xmlAddress=definition_resolver::integer(source.address,16);
    if(result.bytes.count && (result.bytes.first<0 || result.bytes.end()>size)) result.bytes={};
    if(!source.scales.empty()) {
        static_cast<SeriesScaling &>(result)=convertScale(source.scales.front());
        // Static axis labels are already physical values, not stored bytes.
        // Do not reinterpret them, or selectable/bit-field states, via an
        // alternative numeric scale. All alternatives must use the same
        // storage type and endianness as the normalized layout.
        if(result.fixed.isEmpty()&&result.storage!="bloblist"&&result.bytes.count>0){
            for(std::size_t i=1;i<source.scales.size();++i){
                const auto &scale=source.scales[i];
                if(q(scale.storage)==result.storage&&q(scale.endian)==result.endian&&
                   !scale.from.empty()&&scale.labels.empty()&&scale.choices.empty())
                    result.alternatives.push_back(convertScale(scale));
            }
        }
    }
    return result;
}
DefinitionFields technicalFields(const definition_resolver::Table &table) {
    DefinitionFields fields;
    fields.emplace_back("Type",table.type);
    fields.emplace_back("XSize",std::to_string(table.columns));
    fields.emplace_back("YSize",std::to_string(table.rows));
    for(const auto *part : {&table.data,&table.x,&table.y}) {
        fields.emplace_back("Present",part->present?"1":"0");
        fields.emplace_back("StartPos",part->start);
        fields.emplace_back("Interval",part->interval);
        // The selected scaling and exact geometry are also compared in seriesMismatch.
    }
    return fields;
}
}
Definitions fromCalibration(const FileActions::EcuCalDefStructure &cal) {
    Definitions result;
    result.id=cal.RomId;result.path=cal.DefinitionFileName;
    result.source=cal.use_romraider_definition?QStringLiteral("RomRaider"):cal.use_ecuflash_definition?QStringLiteral("EcuFlash"):QString();
    result.flashMethod=cal.RomInfo.value(FileActions::FlashMethod).trimmed();
    result.xmlFlashMethod=cal.inspectorXmlMethod;result.xmlChecksumModule=cal.inspectorXmlModule;
    result.xmlMake=cal.RomInfo.value(FileActions::Make).trimmed();result.memModel=cal.RomInfo.value(FileActions::MemModel).trimmed();
    result.idAddress=cal.definitionIdentityAddress;result.idBytes=cal.definitionIdentityBytes;
    result.rejected=cal.inspectorRejected;result.notice=cal.inspectorDiagnostics.join('\n');
    if(result.source.isEmpty()) {result.notice=QObject::tr("No usable definition found for this ROM.");return result;}
    if(!cal.inspectorIdentityValid(cal.FullRomData)) {
        result.notice=QObject::tr("ROM internal identity changed. Reload the original definition before using maps.");
        return result;
    }
    // Keep legacy WRX02 representations out of the new shared editor until the
    // original compact-file vs padded workspace policy is contributed separately.
    if(definition_resolver::wrx02Method(result.flashMethod.toStdString()) ||
       definition_resolver::wrx02Method(result.xmlFlashMethod.toStdString())) {
        result.notice=QObject::tr("Legacy WRX02 workspace layout: map comparison is unavailable in this contribution.");
        result.flashMethod.clear();return result;
    }
    const auto size=cal.FullRomData.size();
    if(const auto *profile=rom_checksum_profile::resolve(result.xmlMake.toLower().toStdString(),result.xmlFlashMethod.toStdString(),
            result.memModel.toStdString(),result.xmlChecksumModule.toStdString(),std::size_t(size)))
        result.checksumProtocol=QString::fromLatin1(profile->protocol);
    for(const auto &table:cal.inspectorTables) {
        Map map;map.name=q(table.name);map.type=q(table.type);map.category=q(table.category);map.description=q(table.description);
        map.columns=int(table.columns);map.rows=int(table.rows);map.definition=technicalFields(table);
        map.data=convertSeries(table.data,size);map.x=convertSeries(table.x,size);map.y=convertSeries(table.y,size);
        if(!map.data.valid()||(map.x.declared&&!map.x.valid())||(map.y.declared&&!map.y.valid())) {++result.rejected;continue;}
        result.maps.append(map);
    }
    return result;
}
Definitions loadDefinitions(FileActions &files,qint64 size,const Reader &read) {
    Definitions result;
    if(size<=0||size>64*1024*1024)return result;
    Cal cal{};cal.FullRomData=read(0,size);
    if(cal.FullRomData.size()!=size)return result;
    if(files.load_calibration_definition(&cal))return fromCalibration(cal);
    result.notice=QObject::tr("No usable definition found for this ROM.");return result;
}
} // namespace rom_inspector
