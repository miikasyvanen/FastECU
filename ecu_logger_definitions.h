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

namespace ecu_logger {
struct Conversion {
    QString units, expression;
    int decimals=2;
    Storage type;
};
struct Parameter {
    QString id, name, description;
    std::vector<std::uint32_t> addresses;
    std::vector<std::string> ecuIds;
    int pid=-1, ecuByte=-1, ecuBit=-1;
    bool isSwitch=false;
    QVector<Conversion> conversions;
};
struct Definition {
    QString id;
    bool can=false;
    std::uint32_t tester=0x7e0, ecu=0x7e8;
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
inline bool ecuTarget(const QDomElement &e) {
    bool ok=false;const auto mask=e.attribute("target","1").toUInt(&ok,10);return ok&&(mask&1u);
}
inline bool parseParameter(const QDomElement &e,bool obd,Parameter &p,const QDomElement &addressOwner=QDomElement()) {
    p.id=e.attribute("id").trimmed();p.name=e.attribute("name").trimmed();p.description=e.attribute("desc");
    if(p.id.isEmpty()||p.name.isEmpty()||!ecuTarget(e))return false;
    p.ecuByte=decimalAttribute(e,"ecubyteindex",-1);p.ecuBit=decimalAttribute(e,"ecubit",-1);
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
    if(obd) {
        std::uint32_t addr=0;if(multiple||!hexAddress(first.text(),addr)||addr<1||addr>0xff||addr%32==0)return false;
        p.pid=static_cast<int>(addr);
    } else {
        for(QDomElement a=first;!a.isNull();a=a.nextSiblingElement("address")) {
            std::uint32_t addr=0;
            const int n=decimalAttribute(a,"length",multiple?1:decimalAttribute(e,"length",1));
            if(n<1||n>4||!hexAddress(a.text(),addr)||addr>0xffffffu-unsigned(n-1)||p.addresses.size()+unsigned(n)>4)return false;
            for(int i=0;i<n;++i)p.addresses.push_back(addr+unsigned(i));
        }
        if(p.addresses.empty())return false;
    }
    const QDomElement conversions=e.firstChildElement("conversions");
    for(QDomElement c=conversions.firstChildElement("conversion");!c.isNull();c=c.nextSiblingElement("conversion")) {
        Conversion v;v.units=c.attribute("units");v.expression=c.attribute("expr","x");
        const QString format=c.attribute("format","0.00");const int dot=format.indexOf('.');
        v.decimals=dot<0?0:qBound(0,static_cast<int>(format.size())-dot-1,6);
        const int fallback=obd?decimalAttribute(first,"length",decimalAttribute(e,"length",1)):static_cast<int>(p.addresses.size());
        v.type=storage(c.attribute("storagetype").trimmed().toLower().toStdString(),fallback);
        if(v.type.width<1||v.type.width>4||(!obd&&v.type.width!=static_cast<int>(p.addresses.size())))continue;
        if(obd&&obdWireWidth(unsigned(p.pid),v.type.width)<v.type.width)continue;
        // Validate this restricted expression language without executing XML code.
        double sample=0;const auto expr=v.expression.toStdString();
        if(!evaluate(expr,1,sample)&&!evaluate(expr,0,sample)&&!evaluate(expr,100,sample))continue;
        p.conversions.append(v);
    }
    return !p.conversions.isEmpty();
}
// Resolve variants only by an exact five-byte ECU ID, not CAL ID prefixes or
// a default address. Reject overlapping ECU IDs for the same parameter.
inline bool parseEcuParameter(const QDomElement &e,QVector<Parameter> &variants) {
    variants.clear();QSet<QString> seen;
    if(e.tagName()!="ecuparam")return false;
    for(QDomElement m=e.firstChildElement("ecu");!m.isNull();m=m.nextSiblingElement("ecu")) {
        Parameter p;
        if(!parseParameter(e,false,p,m))return false;
        for(const QString &entry:m.attribute("id").split(',')) {
            const QString id=entry.trimmed().toUpper();
            if(!validEcuId(id.toStdString())||seen.contains(id))return false;
            seen.insert(id);p.ecuIds.push_back(id.toStdString());
        }
        if(p.ecuIds.empty())return false;
        variants.append(p);
    }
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
inline bool loadDefinitions(const QString &fileName,const QString &transport,QVector<Definition> &definitions,QString &error,QStringList &unsupported) {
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
        if(d.id!="SSM"&&d.id!="OBD"){if(!d.id.isEmpty())unsupported.append(d.id);continue;}
        if(d.id=="OBD"&&!can)continue;
        if(ids.contains(d.id)){error=QStringLiteral("Duplicate logger protocol: ")+d.id;definitions.clear();return false;}
        // Only use a module/transport described by the selected definition.
        // Standard legacy SSM definitions without a transport block are K-Line.
        const auto transports=pr.firstChildElement("transports");
        bool compatible=transports.isNull()&&!can&&d.id=="SSM";
        if(!can){d.tester=0xf0;d.ecu=0x10;}
        for(QDomElement t=transports.firstChildElement("transport");!t.isNull()&&!compatible;t=t.nextSiblingElement("transport")) {
            if(!xmlTransportMatches(t.attribute("id"),can))continue;
            for(QDomElement m=t.firstChildElement("module");!m.isNull();m=m.nextSiblingElement("module")) {
                if(m.attribute("id").toLower()!="ecu")continue;
                std::uint32_t ecu=0,tester=0;
                if(!hexAddress(m.attribute("address",can?"0x7E8":"0x10"),ecu)||!hexAddress(m.attribute("tester",can?"0x7E0":"0xF0"),tester))continue;
                if(can?(ecu>0x7ff||tester>0x7ff||ecu==tester):(ecu!=0x10||tester!=0xf0))continue;
                d.ecu=ecu;d.tester=tester;compatible=true;break;
            }
        }
        if(!compatible)continue;
        QSet<QString> parameterIds;
        const QStringList groups{QStringLiteral("parameters"),QStringLiteral("switches"),QStringLiteral("ecuparams")};
        for(const QString &tag:groups) {
            const auto group=pr.firstChildElement(tag);
            for(QDomElement e=group.firstChildElement();!e.isNull();e=e.nextSiblingElement()) {
                Parameter p;
                if(tag=="ecuparams") {
                    QVector<Parameter> variants;
                    if(d.id!="SSM"||!parseEcuParameter(e,variants)||parameterIds.contains(variants.first().id)){++d.skipped;continue;}
                    parameterIds.insert(variants.first().id);
                    for(const auto &variant:variants)d.parameters.append(variant);
                } else {
                    if((e.tagName()!="parameter"&&e.tagName()!="switch")||!e.firstChildElement("ecu").isNull()||!parseParameter(e,d.id=="OBD",p)||parameterIds.contains(p.id)){++d.skipped;continue;}
                    parameterIds.insert(p.id);d.parameters.append(p);
                }
            }
        }
        if(!d.parameters.isEmpty()){ids.insert(d.id);definitions.append(d);}
    }
    if(definitions.isEmpty()){error=QStringLiteral("No supported SSM/OBD ECU parameters for this transport in the selected XML.");if(!unsupported.isEmpty())error+=QStringLiteral(" Unsupported protocols: ")+unsupported.join(", ");return false;}
    return true;
}
} // namespace ecu_logger
#endif
