#ifndef ECU_LOGGER_DEFINITIONS_H
#define ECU_LOGGER_DEFINITIONS_H

#include "ecu_logger_core.h"
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QSet>
#include <map>
#include <QRegularExpression>

namespace ecu_logger {
struct Conversion {
    QString units, expression;
    int decimals=2;
    Storage type;
    QVector<QPair<int,int>> inputs;
    QStringList fragments;
    int evaluationCost=1;
};
struct Parameter {
    bool tcu=false;
    QString id, name, description;
    std::vector<std::uint32_t> addresses;
    std::vector<std::string> ecuIds;
    std::vector<MaskedAddress> masked;
    std::map<std::string,std::vector<std::uint32_t>> byEcu;
    int pid=-1, ecuByte=-1, ecuBit=-1;
    // <address bit="N"> data bit (logger.dtd). When 0..31 the converted value
    // is a single-bit test on the raw bytes (RomRaider), not the formula.
    int bit=-1;
    bool isSwitch=false;
    bool calculated=false;
    QVector<Conversion> conversions;
};
struct Definition {
    QString id;
    QString source;
    QDomElement diagnostics;
    bool can=false,subuds=false,tcu=false,dual=false;
    std::uint32_t tester=0x7e0, ecu=0x7e8;
    std::vector<std::string> tcuIds;
    std::uint32_t secondaryTester=0,secondaryModule=0;
    QVector<Parameter> parameters;
    int skipped=0;
};
inline bool isCanTransport(const QString &transport) { return transport.compare(QStringLiteral("iso15765"),Qt::CaseInsensitive)==0; }
inline bool isKlineTransport(const QString &transport) { return transport.compare(QStringLiteral("K-Line"),Qt::CaseInsensitive)==0; }
inline bool xmlTransportMatches(const QString &id,bool can) {
    const QString key=id.toLower();
    return can ? key=="iso15765" : (key=="kline"||key=="k-line"||key=="serial"||key=="iso9141"||key=="ssm"||key=="ssm2");
}
inline int decimalAttribute(const QDomElement &e,const QString &key,int fallback) {
    if(!e.hasAttribute(key))return fallback;
    bool ok=false;const int n=e.attribute(key).toInt(&ok,10);return ok?n:-1;
}
inline bool hexAddress(const QString &value,std::uint32_t &out) {
    bool ok=false;const auto n=value.trimmed().toUInt(&ok,16);if(ok)out=n;return ok;
}
inline bool moduleTarget(const QDomElement &e,bool tcu) {
    bool ok=false;const auto mask=e.attribute("target","1").toUInt(&ok,10);return ok&&mask<=3&&(mask&(tcu?2u:1u));
}
inline bool parseParameter(const QDomElement &e,bool obd,Parameter &p,const QDomElement &addressOwner=QDomElement(),bool subuds=false,bool did=false) {
    p.id=e.attribute("id").trimmed();p.name=e.attribute("name").trimmed();p.description=e.attribute("desc");
    if(p.id.isEmpty()||p.name.isEmpty()||!moduleTarget(e,p.tcu))return false;
    p.ecuByte=decimalAttribute(e,"ecubyteindex",-1);p.ecuBit=decimalAttribute(e,"ecubit",-1);
    // RomRaider switches share the data bit with the capability mask.
    if(e.tagName()=="switch"&&e.hasAttribute("ecubyteindex")&&!e.hasAttribute("ecubit"))p.ecuBit=decimalAttribute(e,"bit",-1);
    if(!obd&&(e.hasAttribute("ecubyteindex")||e.hasAttribute("ecubit"))&&(p.ecuByte<8||p.ecuBit<0||p.ecuBit>7))return false;
    p.isSwitch=e.tagName()=="switch";
    if(p.isSwitch) {
        std::uint32_t addr=0;const int bit=decimalAttribute(e,"bit",-1);
        if(obd||bit<0||bit>7||!hexAddress(e.attribute("byte"),addr)||addr>0xffffff)return false;
        p.addresses.push_back(addr);Conversion c;c.units="state";c.expression=QString("(x>>%1)&1").arg(bit);c.decimals=0;c.type=storage("uint8",1);p.conversions.append(c);return true;
    }
    const QDomElement first=(addressOwner.isNull()?e:addressOwner).firstChildElement("address");
    if(first.isNull())return false;
    const bool multiple=!first.nextSiblingElement("address").isNull();
    if(did){
        std::uint32_t id=0;
        if(multiple||!hexAddress(first.text(),id)||id>0xffff||first.hasAttribute("bit"))return false;
        p.pid=static_cast<int>(id);
    }else if(obd) {
        std::uint32_t addr=0;if(multiple||!hexAddress(first.text(),addr)||addr<1||addr>0xff||addr%32==0)return false;
        p.pid=static_cast<int>(addr);
        p.bit=decimalAttribute(first,"bit",-1);
    } else {
        int lastBit=-1;
        for(QDomElement a=first;!a.isNull();a=a.nextSiblingElement("address")) {
            std::uint32_t addr=0;
            const bool implicitFloat=!subuds&&!multiple&&!addressOwner.isNull()&&
                e.firstChildElement("conversions").firstChildElement("conversion").attribute("storagetype")=="float";
            const int n=decimalAttribute(a,"length",multiple?1:decimalAttribute(e,"length",implicitFloat?4:1));
            if(n<1||n>4||!hexAddress(a.text(),addr)||p.addresses.size()+unsigned(n)>4)return false;
            if(subuds){
                QString hex=a.text().trimmed();
                if(hex.startsWith("0x",Qt::CaseInsensitive))hex.remove(0,2);
                if(hex.isEmpty()||hex.size()>8||hex.startsWith('+')||hex.startsWith('-'))return false;
                if(hex.size()<=6&&(addr&0x800000u))addr|=0xff000000u;
            }
            if(addr>(subuds?0xffffffffu:0xffffffu)-unsigned(n-1))return false;
            for(int i=0;i<n;++i)p.addresses.push_back(addr+unsigned(i));
            // RomRaider reassigns the address bit at every <address> start tag,
            // so the last one decides; mirror that exactly.
            lastBit=decimalAttribute(a,"bit",-1);
        }
        if(p.addresses.empty())return false;
        p.bit=lastBit;
    }
    const QDomElement conversions=e.firstChildElement("conversions");
    for(QDomElement c=conversions.firstChildElement("conversion");!c.isNull();c=c.nextSiblingElement("conversion")) {
        Conversion v;v.units=c.attribute("units");v.expression=c.attribute("expr","x");
        const QString format=c.attribute("format","0.00");const int dot=format.indexOf('.');
        v.decimals=dot<0?0:qBound(0,static_cast<int>(format.size())-dot-1,6);
        const int fallback=(obd||did)?decimalAttribute(first,"length",decimalAttribute(e,"length",1)):static_cast<int>(p.addresses.size());
        v.type=storage(c.attribute("storagetype").trimmed().toLower().toStdString(),fallback);
        if(subuds||did){
            const auto endian=c.attribute("endian","big").trimmed().toLower();
            if(endian!="big"&&endian!="little")continue;
            v.type.littleEndian=endian=="little";
        }
        if(v.type.width<1||v.type.width>4||(!obd&&v.type.width!=fallback))continue;
        if(obd&&obdWireWidth(unsigned(p.pid),v.type.width)<v.type.width)continue;
        // v370 encodes unsigned high bytes via signed division. Floating point
        // division leaks the low word and the MIL flag into the displayed value.
        if(obd&&v.type.width==4&&v.type.signedValue){
            if(p.pid==1&&v.expression=="if(256+x/16777216>127,(256+x/16777216)-128,x/16777216)"){
                v.type.signedValue=false;v.expression="(x>>24)&127";
            }
            if((p.pid>=0x24&&p.pid<=0x2b)||(p.pid>=0x34&&p.pid<=0x3b)){
                for(const QString &factor:QStringList{"","*14.64"}){
                    if(v.expression==QString("if(65536+x/65536>32767,(65536+x/65536)/32768%1,x/65536/32768%1)").arg(factor)){
                        v.type.signedValue=false;v.expression="(x>>16)/32768"+factor;
                    }
                }
            }
        }
        // Validate this restricted expression language without executing XML code.
        double sample=0;const auto expr=v.expression.toStdString();
        if(!evaluate(expr,1,sample)&&!evaluate(expr,0,sample)&&!evaluate(expr,100,sample))continue;
        p.conversions.append(v);
    }
    return !p.conversions.isEmpty();
}
// Bind declared SSM inputs to earlier standard rows. This excludes cycles
// and keeps hidden inputs independent of the display unit selected by the user.
inline bool parseCalculated(const QDomElement &e,const QVector<Parameter> &rows,Parameter &p)
{
    p.id=e.attribute("id");p.name=e.attribute("name");p.description=e.attribute("desc");
    if(!moduleTarget(e,p.tcu)||p.id.isEmpty()||p.name.isEmpty()||!e.firstChildElement("address").isNull())return false;
    QSet<QString> declared;
    for(auto ref=e.firstChildElement("depends").firstChildElement("ref");!ref.isNull();ref=ref.nextSiblingElement("ref"))
        declared.insert(ref.attribute("parameter"));
    static const QRegularExpression token(R"(\[(P[0-9]+):([^\]]+)\]|\b(P[0-9]+)\b)");
    for(auto c=e.firstChildElement("conversions").firstChildElement("conversion");!c.isNull();c=c.nextSiblingElement("conversion")){
        Conversion v;v.units=c.attribute("units");v.expression=c.attribute("expr");
        if(v.expression.size()>256)continue;
        const auto fmt=c.attribute("format","0.00");
        v.decimals=fmt.contains('.')?qMin(6,int(fmt.size()-fmt.indexOf('.')-1)):0;
        int pos=0;QString test;
        auto it=token.globalMatch(v.expression);
        while(it.hasNext()){
            const auto m=it.next();
            const auto id=m.captured(1).isEmpty()?m.captured(3):m.captured(1);
            if(!declared.contains(id))return false;
            int row=0,unit=0;
            while(row<rows.size()&&rows[row].id!=id)++row;
            if(row==rows.size())return false;
            const auto &choices=rows[row].conversions;
            if(!m.captured(2).isEmpty())while(unit<choices.size()&&choices[unit].units!=m.captured(2))++unit;
            if(unit==choices.size())return false;
            // Bound expansion of nested formulas, including repeated references.
            v.evaluationCost+=choices[unit].evaluationCost;
            if(v.evaluationCost>64)return false;
            v.inputs.append(qMakePair(row,unit));
            v.fragments.append(v.expression.mid(pos,m.capturedStart()-pos));
            test+=v.fragments.last()+"1";pos=m.capturedEnd();
        }
        v.fragments.append(v.expression.mid(pos));
        double value;
        if(!v.inputs.isEmpty()&&evaluate((test+v.fragments.last()).toStdString(),0,value))p.conversions.append(v);
    }
    p.calculated=true;
    return !p.conversions.isEmpty();
}

// Exact IDs remain the default. Only explicit five-byte masks enable family matching.
inline bool parseEcuParameter(const QDomElement &e,QVector<Parameter> &variants,bool subuds=false,bool tcu=false) {
    variants.clear();QSet<QString> seen;
    if(e.tagName()!="ecuparam")return false;
    QSet<QString> conflicts;
    bool hasMasks=false;
    for(auto m=e.firstChildElement("ecu");!m.isNull();m=m.nextSiblingElement("ecu"))
        if(m.hasAttribute("mask"))hasMasks=true;
    if(!subuds&&!hasMasks){
        for(auto m=e.firstChildElement("ecu");!m.isNull();m=m.nextSiblingElement("ecu"))
            for(const auto &entry:m.attribute("id").split(',')){
                const auto id=entry.trimmed().toUpper();
                if(seen.contains(id))conflicts.insert(id);
                seen.insert(id);
            }
        seen.clear();
    }
    for(QDomElement m=e.firstChildElement("ecu");!m.isNull();m=m.nextSiblingElement("ecu")) {
        Parameter p;p.tcu=tcu;
        if(!parseParameter(e,false,p,m,subuds))return false;
        if((subuds||hasMasks)&&!variants.isEmpty()&&variants.first().addresses.size()!=p.addresses.size())return false;
        static const QRegularExpression hexId("^[0-9A-F]{10}$");
        const auto mask=m.attribute("mask","FFFFFFFFFF").trimmed().toUpper();
        if(!hexId.match(mask).hasMatch()||mask=="0000000000")return false;
        for(const QString &entry:m.attribute("id").split(',')) {
            const QString id=entry.trimmed().toUpper();
            if(mask!="FFFFFFFFFF"){
                if(!hexId.match(id).hasMatch())return false;
                p.masked.push_back({id.toULongLong(nullptr,16),mask.toULongLong(nullptr,16),p.addresses});
                continue;
            }
            if(!validEcuId(id.toStdString()))return false;
            if(conflicts.contains(id))continue;
            if(seen.contains(id))return false;
            seen.insert(id);p.ecuIds.push_back(id.toStdString());
        }
        if(p.ecuIds.empty()&&p.masked.empty())continue;
        if(subuds){
            if(variants.isEmpty()){variants.append(p);variants.first().masked.clear();}
            auto &group=variants.first();
            for(const auto &id:p.ecuIds)group.byEcu.emplace(id,p.addresses);
            group.masked.insert(group.masked.end(),p.masked.begin(),p.masked.end());
            group.ecuIds.clear();
        }else variants.append(p);
    }
    if(subuds&&!variants.isEmpty())variants.first().addresses.clear();
    return !variants.isEmpty();
}
// Read the legacy per-ECU gauge/switch selection, without modifying logger.cfg.
inline QSet<QString> savedLoggerSelection(const QString &fileName,const QString &ecuId,const QString &protocol) {
    QSet<QString> ids;
    if(!validEcuId(ecuId.toStdString()))return ids;
    QFile file(fileName);QDomDocument doc;
    if(!file.open(QIODevice::ReadOnly)||file.size()>16*1024*1024||!static_cast<bool>(doc.setContent(&file))||doc.documentElement().tagName()!="config")return ids;
    const auto logger=doc.documentElement().firstChildElement("logger");
    for(QDomElement e=logger.firstChildElement("ecu");!e.isNull();e=e.nextSiblingElement("ecu")) {
        if(e.attribute("id").trimmed().toUpper()!=ecuId)continue;
        for(QDomElement p=e.firstChildElement("protocol");!p.isNull();p=p.nextSiblingElement("protocol")) {
            if(p.attribute("id").toUpper()!=protocol)continue;
            const auto group=p.firstChildElement("parameters");
            for(const QString &tag:QStringList{"gauges","lower_panel"}) {
                for(QDomElement item=group.firstChildElement(tag).firstChildElement("parameter");!item.isNull();item=item.nextSiblingElement("parameter"))ids.insert(item.attribute("id"));
            }
            for(QDomElement item=p.firstChildElement("switches").firstChildElement("switch");!item.isNull();item=item.nextSiblingElement("switch"))ids.insert(item.attribute("id"));
        }
    }
    return ids;
}
inline bool loadDefinitions(const QString &fileName,const QString &transport,QVector<Definition> &definitions,QString &error,QStringList &unsupported,bool tcu=false) {
    definitions.clear();error.clear();unsupported.clear();
    const bool can=isCanTransport(transport);
    if(!can&&!isKlineTransport(transport)){error=QStringLiteral("Select ISO15765 CAN or K-Line (SSM2) logging transport.");return false;}
    QFile file(fileName);
    if(fileName.isEmpty()||!file.open(QIODevice::ReadOnly)){error=QStringLiteral("Select a readable logger XML file in Settings > Files.");return false;}
    if(file.size()>16*1024*1024){error=QStringLiteral("Logger XML exceeds 16 MiB.");return false;}
    QDomDocument doc;
    if(!static_cast<bool>(doc.setContent(&file))||doc.documentElement().tagName()!="logger") {error=QStringLiteral("Invalid logger XML (expected <logger> root).");return false;}
    const auto protocols=doc.documentElement().firstChildElement("protocols");
    QSet<QString> ids;
    for(QDomElement pr=protocols.firstChildElement("protocol");!pr.isNull();pr=pr.nextSiblingElement("protocol")) {
        Definition d;d.id=pr.attribute("id").toUpper();d.can=can;
        d.source=fileName;d.diagnostics=pr;d.tcu=tcu;
        d.subuds=d.id=="SH725XX"||d.id=="RH850"||d.id=="MPC574XR"||d.id=="SUBUDS";
        if(d.subuds&&(tcu||!can||decimalAttribute(pr,"baud",500000)!=500000))continue;
        const bool did=d.id=="SSM4";
        if(did&&(!can||decimalAttribute(pr,"baud",500000)!=500000))continue;
        if(d.id!="SSM"&&d.id!="OBD"&&!d.subuds&&!did){if(!d.id.isEmpty())unsupported.append(d.id);continue;}
        if(d.id=="OBD"&&!can)continue;
        if(ids.contains(d.id)){error=QStringLiteral("Duplicate logger protocol: ")+d.id;definitions.clear();return false;}
        // Only use a module/transport described by the selected definition.
        // Standard legacy SSM definitions without a transport block are K-Line.
        const auto transports=pr.firstChildElement("transports");
        QSet<unsigned> endpoints;
        bool compatible=!tcu&&transports.isNull()&&!can&&d.id=="SSM";
        if(!can){d.tester=0xf0;d.ecu=0x10;}
        for(QDomElement t=transports.firstChildElement("transport");!t.isNull()&&(!compatible||d.subuds);t=t.nextSiblingElement("transport")) {
            if(!xmlTransportMatches(t.attribute("id"),can))continue;
            for(QDomElement m=t.firstChildElement("module");!m.isNull();m=m.nextSiblingElement("module")) {
                const auto module=m.attribute("id").toLower();
                if(tcu){
                    if(module!="tcu"||!m.hasAttribute("address")||!m.hasAttribute("tester"))continue;
                }else if(module!="ecu"&&!(d.subuds&&module=="ecu (7e0)"))continue;
                if((d.subuds||did)&&(!m.hasAttribute("tester")||!m.hasAttribute("address")))continue;
                std::uint32_t ecu=0,tester=0;
                if(!hexAddress(m.attribute("address",can?"0x7E8":"0x10"),ecu)||!hexAddress(m.attribute("tester",can?"0x7E0":"0xF0"),tester))continue;
                // FHI-CAN component 204: translate only the complete logical
                // TCU pair to LawId. Never probe both pairs or infer a peer.
                if(can&&tcu&&d.id=="SSM"&&tester==0x7a3&&ecu==0x7ab){
                    tester=0x7e1;ecu=0x7e9;
                }
                if(!loggerEndpoint(can,tcu,tester,ecu))continue;
                if(d.subuds){
                    if((tester!=0x7e0&&tester!=0x7a2)||ecu!=tester+8)continue;
                    if(module=="ecu (7e0)"&&tester!=0x7e0)continue;
                    endpoints.insert(tester);
                    if(compatible)continue;
                }
                if(did&&tcu){
                    for(const auto &item:m.attribute("romids").split(',')){
                        const auto id=item.trimmed().toUpper().toStdString();
                        if(!validEcuId(id)){d.tcuIds.clear();break;}
                        d.tcuIds.push_back(id);
                    }
                    if(d.tcuIds.empty())continue;
                }
                d.ecu=ecu;d.tester=tester;compatible=true;
                if(!d.subuds)break;
            }
        }
        if(!compatible)continue;
        QSet<QString> parameterIds;
        QSet<int> dids;
        const QStringList groups{QStringLiteral("parameters"),QStringLiteral("switches"),QStringLiteral("ecuparams")};
        for(const QString &tag:groups) {
            if(d.subuds&&tag!="ecuparams")continue;
            const auto group=pr.firstChildElement(tag);
            for(QDomElement e=group.firstChildElement();!e.isNull();e=e.nextSiblingElement()) {
                Parameter p;p.tcu=tcu;
                if(did){
                    if(tag!="parameters"||e.tagName()!="parameter"||!e.hasAttribute("target")||
                       !moduleTarget(e,tcu))continue;
                    if(!parseParameter(e,false,p,QDomElement(),false,true)||parameterIds.contains(p.id)||dids.contains(p.pid)){
                        ++d.skipped;continue;
                    }
                    dids.insert(p.pid);parameterIds.insert(p.id);d.parameters.append(p);
                }else if(tag=="ecuparams") {
                    QVector<Parameter> variants;
                    const bool parsed=d.subuds?parseEcuParameter(e,variants,true):(d.id=="SSM"&&parseEcuParameter(e,variants,false,tcu));
                    if(!parsed||parameterIds.contains(variants.first().id)){++d.skipped;continue;}
                    parameterIds.insert(variants.first().id);
                    for(const auto &variant:variants)d.parameters.append(variant);
                } else {
                    if((e.tagName()!="parameter"&&e.tagName()!="switch")||!e.firstChildElement("ecu").isNull()||!(d.id=="SSM"&&!e.firstChildElement("depends").isNull()?parseCalculated(e,d.parameters,p):parseParameter(e,d.id=="OBD",p))||parameterIds.contains(p.id)){++d.skipped;continue;}
                    parameterIds.insert(p.id);d.parameters.append(p);
                }
            }
        }
        if(!d.parameters.isEmpty()){
            ids.insert(d.id);
            definitions.append(d);
            endpoints.remove(d.tester);
            for(auto tester:endpoints){
                d.tester=tester;d.ecu=tester+8;
                definitions.append(d);
            }
        }
    }
    if(definitions.isEmpty()){error=QStringLiteral("No supported SSM/OBD/SUBUDS ECU parameters for this transport in the selected XML.");if(!unsupported.isEmpty())error+=QStringLiteral(" Unsupported protocols: ")+unsupported.join(", ");return false;}
    return true;
}
} // namespace ecu_logger
#endif
