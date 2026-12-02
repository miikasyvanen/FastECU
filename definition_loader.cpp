#include "file_actions.h"
#include <QFileInfo>
#include <QMap>
#include "definition_normalized.h"

namespace {
using namespace definition_resolver;
using Cal = FileActions::EcuCalDefStructure;
QString q(const std::string &s){return QString::fromStdString(s);}
Node convert(const QDomElement &e){
    Node n;n.tag=e.tagName().toStdString();
    const auto attributes=e.attributes();
    for(int i=0;i<attributes.count();++i){const auto a=attributes.item(i);n.attributes[a.nodeName().toStdString()]=a.nodeValue().toStdString();}
    QString text;
    for(auto c=e.firstChild();!c.isNull();c=c.nextSibling()){
        if(c.isElement())n.children.push_back(convert(c.toElement()));
        else if(c.isText()||c.isCDATASection())text+=c.nodeValue();
    }
    n.text=text.trimmed().toStdString();return n;
}
QStringList stringList(const std::vector<std::string> &values){QStringList result;for(const auto &s:values)result<<q(s);return result;}
QString nonEmpty(const std::string &s){return s.empty()?QStringLiteral(" "):q(s);}
void populateScale(Cal &c,int index,int part,const Scale &s,bool rr,FileActions &files){
    QString format=nonEmpty(s.format);
    if(format.contains('%'))format=files.convert_value_format(format);
    QString fine=nonEmpty(s.fine);
    if(!rr&&s.fine.empty()&&!s.coarse.empty())fine=QString::number(q(s.coarse).toDouble()/10.0);
#define SCALE_FIELD(field,value) do { \
    if(part==0)c.field##List.replace(index,value); \
    else if(part==1)c.XScale##field##List.replace(index,value); \
    else c.YScale##field##List.replace(index,value); \
} while(false)
    SCALE_FIELD(StorageType,nonEmpty(s.storage));
    SCALE_FIELD(Endian,nonEmpty(s.endian));
    SCALE_FIELD(Units,nonEmpty(s.unit));
    SCALE_FIELD(FromByte,nonEmpty(s.from));
    SCALE_FIELD(ToByte,nonEmpty(s.to));
    SCALE_FIELD(Format,format);
    SCALE_FIELD(MinValue,nonEmpty(s.minimum));
    SCALE_FIELD(MaxValue,nonEmpty(s.maximum));
    SCALE_FIELD(FineInc,fine);
    SCALE_FIELD(CoarseInc,nonEmpty(s.coarse));
#undef SCALE_FIELD
    if(part==0){
        auto labels=stringList(s.labels);for(auto &label:labels)label.replace(',',':');
        c.SelectionsNameList.replace(index,labels.isEmpty()?QStringLiteral(" "):labels.join(',')+",");
        const auto values=stringList(s.choices);
        c.SelectionsValueList.replace(index,values.isEmpty()?QStringLiteral(" "):values.join(',')+",");
    }
}
void populateSeries(Cal &c,int index,int part,const Series &s,bool rr,FileActions &files){
    if(part==0){c.AddressList[index]=nonEmpty(s.address);c.StartPosList[index]=q(s.start);c.IntervalList[index]=q(s.interval);c.LogParamList[index]=nonEmpty(s.logparam);}
    else if(part==1){c.XScaleLogParamList[index]=nonEmpty(s.logparam);c.XScaleTypeList[index]=nonEmpty(s.type);c.XScaleNameList[index]=nonEmpty(s.name);c.XScaleAddressList[index]=nonEmpty(s.address);c.XScaleStartPosList[index]=q(s.start);c.XScaleIntervalList[index]=q(s.interval);c.XScaleStaticDataList[index]=s.fixed.empty()?QStringLiteral(" "):stringList(s.fixed).join(',')+",";}
    else {c.YScaleLogParamList[index]=nonEmpty(s.logparam);c.YScaleTypeList[index]=nonEmpty(s.type);c.YScaleNameList[index]=nonEmpty(s.name);c.YScaleAddressList[index]=nonEmpty(s.address);c.YScaleStartPosList[index]=q(s.start);c.YScaleIntervalList[index]=q(s.interval);}
    if(!s.scales.empty())populateScale(c,index,part,s.scales.front(),rr,files);
}
}

void FileActions::index_definition_file(ConfigValuesStructure *cfg,const QString &path,bool rr){
    auto &ids=rr?cfg->romraider_def_cal_id:cfg->ecuflash_def_cal_id;
    auto &addresses=rr?cfg->romraider_def_cal_id_addr:cfg->ecuflash_def_cal_id_addr;
    auto &identities=rr?cfg->romraider_def_internal_id:cfg->ecuflash_def_internal_id;
    auto &ecus=rr?cfg->romraider_def_ecu_id:cfg->ecuflash_def_ecu_id;
    auto &paths=rr?cfg->romraider_def_filename:cfg->ecuflash_def_filename;
    const QFileInfo info(path);
    const QString indexedPath=info.canonicalFilePath().isEmpty()?info.absoluteFilePath():info.canonicalFilePath();
    // Updating or re-adding a file replaces all of its previous index rows.
    for(int i=paths.size();i>0;--i)if(paths.at(i-1)==indexedPath){
        ids.removeAt(i-1);addresses.removeAt(i-1);identities.removeAt(i-1);ecus.removeAt(i-1);paths.removeAt(i-1);
    }
    QFile file(indexedPath);QDomDocument doc;
    if(!file.open(QIODevice::ReadOnly)||!doc.setContent(&file)){emit LOG_W(tr("Cannot read XML definition %1").arg(path),true,true);return;}
    const auto roms=doc.elementsByTagName("rom");
    for(int i=0;i<roms.count();++i){
        const auto meta=roms.at(i).toElement().firstChildElement("romid");const auto id=meta.firstChildElement("xmlid").text().trimmed();
        if(id.isEmpty())continue;
        if(ids.contains(id))emit LOG_W(tr("Duplicate XML ID %1 in %2").arg(id,path),true,true);
        ids<<id;paths<<indexedPath;addresses<<meta.firstChildElement("internalidaddress").text().trimmed();
        identities<<meta.firstChildElement("internalidstring").text().trimmed();ecus<<meta.firstChildElement("ecuid").text().trimmed();
    }
}

FileActions::EcuCalDefStructure *FileActions::read_resolved_ecu_def(EcuCalDefStructure *cal,const QString &id,bool rr){
    if(!cal||id.isEmpty())return cal;
    const auto &cfg=ConfigValuesStruct;
    const auto &ids=rr?cfg.romraider_def_cal_id:cfg.ecuflash_def_cal_id;
    const auto &paths=rr?cfg.romraider_def_filename:cfg.ecuflash_def_filename;
    QMap<QString,QString> selectedPaths;
    std::map<std::string,Node> cache;
    QMap<QString,QDomDocument> documents;
    std::vector<std::string> diagnostics;
    Lookup lookup=[&](const std::string &key,Node &out,std::string &error){
        const auto cached=cache.find(key);if(cached!=cache.end()){out=cached->second;return true;}
        const QString wanted=q(key);std::vector<DefinitionCandidate> candidates;
        const bool include=!rr&&wanted!=id;
        for(int i=0;i<ids.size()&&i<paths.size();++i){
            const QFileInfo f(paths.at(i));
            if(ids.at(i)!=wanted&&(!include||f.completeBaseName()!=wanted))continue;
            const auto path=f.canonicalFilePath().isEmpty()?f.absoluteFilePath():f.canonicalFilePath();
            candidates.push_back({path.toStdString(),ids.at(i).toStdString(),f.completeBaseName().toStdString()});
        }
        std::string selected;
        if(!chooseDefinitionFile(key,include,candidates,selected,error))return false;
        const auto path=q(selected);
        if(!documents.contains(path)){
            QFile file(path);QDomDocument doc;
            if(!file.open(QIODevice::ReadOnly)||!doc.setContent(&file)){error="Cannot read/parse XML: "+path.toStdString();return false;}
            documents.insert(path,doc);
        }
        const auto roms=documents.value(path).elementsByTagName(QStringLiteral("rom"));int matches=0;
        for(int i=0;i<roms.count();++i){
            const auto rom=roms.at(i).toElement();
            if(rom.firstChildElement("romid").firstChildElement("xmlid").text().trimmed()==wanted){out=convert(rom);++matches;}
        }
        // Explicit EcuFlash include by filename may refer to a temporary BASE
        // whose internal xmlid still names another template. Do not alias a ROM.
        if(!matches&&include&&QFileInfo(path).completeBaseName()==wanted&&roms.count()==1){
            auto candidate=convert(roms.at(0).toElement());
            if(candidate.child("romid")&&!candidate.child("romid")->childText("xmlid").empty()&&!concrete(candidate)){out=std::move(candidate);++matches;}
        }
        if(matches!=1){error="Missing/duplicate XML ID "+key+" in "+path.toStdString();return false;}
        std::set<std::string> candidatesById;
        for(const auto &candidate:candidates)if(candidate.xmlid==key)candidatesById.insert(candidate.path);
        if(include&&(candidatesById.size()>1||!out.child("romid")||out.child("romid")->childText("xmlid")!=key))
            diagnostics.push_back("EcuFlash include "+key+" resolved explicitly to "+selected);
        selectedPaths[wanted]=path;cache.emplace(key,out);return true;
    };
    Node resolved;std::string error;
    if(!resolve(id.toStdString(),rr,lookup,resolved,error,&diagnostics)){
        for(const auto &message:diagnostics)emit LOG_W(q(message),true,true);
        emit LOG_W(q(error),true,true);return cal;
    }
    const auto *meta=resolved.child("romid");
    if(!meta){emit LOG_W(tr("Definition has no romid: %1").arg(id),true,true);return cal;}
    // Build atomically: a failed primary definition must not leave partial tables
    // or protocol metadata that contaminates the fallback format.
    EcuCalDefStructure parsed{};
    parsed.RomId=id;parsed.DefinitionFileName=selectedPaths.value(id);
    for(const auto &key:parsed.RomInfoNames)parsed.RomInfo<<nonEmpty(meta->childText(key.toStdString()));
    parsed.RomInfo.replace(DefFile,parsed.DefinitionFileName);
    const auto leaf=cache.find(id.toStdString());
    if(leaf!=cache.end()){
        parsed.RomBase=q(rr?leaf->second.attr("base"):leaf->second.childText("include"));
        if(!parsed.RomBase.isEmpty())parsed.RomInfo.replace(RomBase,parsed.RomBase);
    }
    const auto originalMethod=parsed.RomInfo.value(FlashMethod);
    parsed.inspectorXmlMethod=originalMethod.trimmed();
    parsed.inspectorXmlModule=parsed.RomInfo.value(ChecksumModule).trimmed();
    // Preserve upstream's alias selection semantics. The checksum/MCU profile
    // resolver is intentionally deferred to another contribution.
    for(int i=0;i<cfg.flash_protocol_protocol_name.size();++i){
        if(cfg.flash_protocol_alias.value(i).split(',').contains(originalMethod)){
            parsed.RomInfo.replace(FlashMethod,cfg.flash_protocol_protocol_name.at(i));
            if(!rr)break;
        }
    }
    const std::string bytes(cal->FullRomData.constData(),std::size_t(cal->FullRomData.size()));
    if(!matchesIdentity(bytes,meta->childText("internalidaddress"),meta->childText("internalidstring"))){
        emit LOG_W(tr("ROM internal identity does not match %1").arg(id),true,true);return cal;
    }
    parsed.definitionIdentityAddress=qint64(integer(meta->childText("internalidaddress"),16));
    const auto literal=q(meta->childText("internalidstring")).toUtf8();
    parsed.definitionIdentityBytes=cal->FullRomData.mid(parsed.definitionIdentityAddress,literal.size())==literal
        ? literal : QByteArray::fromHex(literal);
    parsed.definitionRevision=cal->definitionRevision+1;
    const Offset fileSize=cal->FullRomData.size();
    Offset size=fileSize;
    if(parsed.RomInfo.value(FlashMethod).startsWith("sub_ecu_denso_mc68hc16y5_02") && fileSize==0x28000)
        size+=0x8000; // same logical size as the existing open_subaru_rom_file padding
    int rejected=0;
    for(const auto &n:resolved.children)if(n.tag=="table"){
        Table rich;std::string richReason;
        if(normalizeTable(n,resolved,rr,size,rich,richReason,true)){
            parsed.inspectorTables.push_back(std::move(rich));
        }else if(richReason!="template without ROM address"){
            ++parsed.inspectorRejected;
            parsed.inspectorDiagnostics<<q(n.attr("name")+": "+richReason);
        }
        Table t;std::string reason;
        if(!normalizeTable(n,resolved,rr,size,t,reason)){
            if(reason!="template without ROM address"){
                ++rejected;diagnostics.push_back(n.attr("name")+": "+reason);
            }
            continue;
        }
        add_ecuflash_def_list_item(&parsed);
        const int index=parsed.NameList.size()-1;
        parsed.NameList[index]=q(t.name);parsed.TypeList[index]=q(t.type);parsed.CategoryList[index]=nonEmpty(t.category);
        parsed.XSizeList[index]=QString::number(qint64(t.columns));parsed.YSizeList[index]=QString::number(qint64(t.rows));
        parsed.IdList[index]=parsed.RomInfo.value(EcuId);
        parsed.DescriptionList[index]=nonEmpty(t.description);
        populateSeries(parsed,index,0,t.data,rr,*this);
        if(t.x.present)populateSeries(parsed,index,1,t.x,rr,*this);
        if(t.y.present)populateSeries(parsed,index,2,t.y,rr,*this);
    }
    for(const auto &message:diagnostics)emit LOG_W(q(message),true,true);
    if(parsed.NameList.isEmpty()&&parsed.inspectorTables.empty()){
        emit LOG_W(tr("No supported tables for %1").arg(id),true,true);return cal;
    }
    parsed.use_romraider_definition=rr;parsed.use_ecuflash_definition=!rr;
    parsed.SyncedWithEcu=true;parsed.FullRomData=cal->FullRomData;
    parsed.FileName=cal->FileName;parsed.FullFileName=cal->FullFileName;parsed.FileSize=cal->FileSize;
    parsed.McuType=cal->McuType;parsed.FlashMethod=cal->FlashMethod;parsed.Kernel=cal->Kernel;parsed.KernelStartAddr=cal->KernelStartAddr;
    parsed.RomInfoExpanded=cal->RomInfoExpanded;
    *cal=std::move(parsed);
    emit LOG_I(tr("%1: %2 resolved tables, %3 unsupported definitions").arg(id).arg(cal->NameList.size()).arg(rejected),true,true);
    return cal;
}

FileActions::EcuCalDefStructure *FileActions::identify_definition(EcuCalDefStructure *cal,bool rr){
    if(!cal)return cal;
    cal->RomId.clear();
    const auto &cfg=ConfigValuesStruct;
    const auto &ids=rr?cfg.romraider_def_cal_id:cfg.ecuflash_def_cal_id;
    const auto &addresses=rr?cfg.romraider_def_cal_id_addr:cfg.ecuflash_def_cal_id_addr;
    const auto &identities=rr?cfg.romraider_def_internal_id:cfg.ecuflash_def_internal_id;
    const std::string bytes(cal->FullRomData.constData(),std::size_t(cal->FullRomData.size()));
    for(int i=0;i<ids.size();++i){
        if(ids.at(i).isEmpty()||!matchesIdentity(bytes,addresses.value(i).toStdString(),identities.value(i).toStdString()))continue;
        if(!cal->RomId.isEmpty()&&cal->RomId!=ids.at(i)){
            emit LOG_W(tr("Ambiguous ROM internal identity: %1 and %2").arg(cal->RomId,ids.at(i)),true,true);
            cal->RomId.clear();return cal;
        }
        cal->RomId=ids.at(i);
    }
    return cal;
}

bool FileActions::load_calibration_definition(EcuCalDefStructure *cal){
    if(!cal||cal->FullRomData.isEmpty())return false;
    const auto &cfg=ConfigValuesStruct;
    const bool rr=cfg.use_romraider_definitions=="enabled"&&!cfg.romraider_definition_files.isEmpty();
    const bool ef=cfg.use_ecuflash_definitions=="enabled"&&!cfg.ecuflash_definition_files_directory.isEmpty();
    const bool found=selectDefinition(rr,ef,cfg.primary_definition_base=="romraider",[&](bool useRR){
        if(useRR)parse_ecuid_romraider_def_files(cal,false);
        else parse_ecuid_ecuflash_def_files(cal,false);
        if(cal->RomId.isEmpty())return false;
        const QString id=cal->RomId;
        if(useRR)read_romraider_ecu_def(cal,id);
        else read_ecuflash_ecu_def(cal,id);
        return useRR?cal->use_romraider_definition:cal->use_ecuflash_definition;
    });
    if(!found)cal->RomId.clear();
    return found;
}
