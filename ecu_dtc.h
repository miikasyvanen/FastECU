#ifndef ECU_DTC_H
#define ECU_DTC_H
#include <QDateTime>
#include <QMap>
#include <QStringList>
#include <vector>
#include <cstdint>

namespace ecu_dtc {
using Payload = std::vector<std::uint8_t>;
enum Format { Obd, Uds, Ssm };
enum State { Temporary=1, Stored=2, Permanent=4, Active=8, Ambiguous=16 };
inline QString hex(unsigned n,int width) {
    return QStringLiteral("0x")+QString::number(n,16).rightJustified(width,'0').toUpper();
}
inline QString sae(unsigned value) {
    return QString("PCBU").mid((value>>14)&3,1)+hex(value&0x3fff,4).mid(2);
}
inline QStringList flags(unsigned bits) {
    static const QStringList labels={"Test failed","Test failed this operation cycle","Pending DTC",
        "Confirmed DTC","Test not completed since last clear","Test failed since last clear",
        "Test not completed this operation cycle","Warning indicator requested"};
    QStringList out;
    for(int i=0;i<8;++i)if(bits&(1u<<i))out<<labels[i];
    return out;
}
struct Record {
    Format format=Obd;
    bool tcu=false;
    unsigned raw=0,status=0,mask=0,state=0;
    QString id,name,description,source;
    QDateTime time=QDateTime::currentDateTime();
    QString code() const {
        if(format==Obd)return sae(raw);
        if(format==Uds)return hex(raw,6);
        const auto token=name.section(' ',0,0);
        bool ok=false;
        if(token.size()==5&&QStringLiteral("PCBU").contains(token.at(0))){
            token.mid(1).toUInt(&ok,16);
            if(ok)return token;
        }
        return id.isEmpty()?name:id;
    }
    QStringList states() const {
        if(format==Uds)return flags(status&mask);
        QStringList out;
        if(state&Temporary)out<<(format==Ssm?"Temporary":"Pending");
        if(state&Stored)out<<"Stored";
        if(state&Permanent)out<<"Permanent";
        if(state&Ambiguous)out<<"Unverified FF data";
        return out;
    }
    QString detail() const {
        QStringList out{tcu?"TCU":"ECU",time.toString(Qt::ISODate),code(),name,description,source};
        if(!id.isEmpty()&&id!=code())out<<id;
        if(format==Uds)out<<"Status "+hex(status,2)<<"Availability "+hex(mask,2)
            <<"Supported: "+flags(mask).join(", ");
        if(format==Obd)out<<"Raw "+hex(raw,4);
        out<<states().join(", ");
        return out.join(" | ");
    }
};
using Records=QMap<unsigned,Record>;
inline bool uds(const Payload &p,Records &out) {
    if(p.size()<3||p[0]!=0x59||p[1]!=2||(p.size()-3)%4)return false;
    Records parsed;
    for(size_t i=3;i<p.size();i+=4){
        const unsigned code=(p[i]<<16)|(p[i+1]<<8)|p[i+2];
        auto &r=parsed[code];r.format=Uds;r.raw=code;r.mask=p[2];r.status|=p[i+3];
        const unsigned valid=r.status&r.mask;
        r.state=((valid&4)?Temporary:0)|((valid&8)?Stored:0)|((valid&1)?Active:0);
    }
    out=parsed;return true;
}
// ISO 15765 Mode 03/07/0A includes a count. Legacy K-Line carries pairs only.
inline bool obd(const Payload &p,unsigned sid,bool counted,bool tcu,Records &out) {
    const size_t first=counted?2:1;
    if((sid!=3&&sid!=7&&sid!=10)||p.size()<first||p[0]!=sid+0x40||
       (p.size()-first)%2||(counted&&size_t(p[1])!=(p.size()-first)/2))return false;
    for(size_t i=first;i<p.size();i+=2){
        const unsigned code=(p[i]<<8)|p[i+1];
        if(!code)continue;
        auto &r=out[code];r.tcu=tcu;r.raw=code;
        r.state|=sid==3?Stored:sid==7?Temporary:Permanent;
    }
    return true;
}
inline bool clearAck(const Payload &p,bool isUds) {
    return p.size()==1&&p.front()==(isUds?0x54:0x44);
}
inline QString readiness(const Payload &p) {
    if(p.size()!=6||p[0]!=0x41||p[1]!=1)return {};
    QStringList result{QString("MIL %1, DTC count %2").arg((p[2]&128)?"ON":"OFF").arg(p[2]&127)};
    const bool diesel=p[3]&8;
    const QStringList common={"Misfire","Fuel system","Components"};
    const QStringList names=diesel?
        QStringList{"NMHC catalyst","NOx/SCR","","Boost","","Exhaust sensor","PM filter","EGR/VVT"}:
        QStringList{"Catalyst","Heated catalyst","EVAP","Secondary air","A/C","Oxygen sensor","Oxygen heater","EGR/VVT"};
    for(int i=0;i<3;++i)if(p[3]&(1<<i))result<<common[i]+((p[3]&(16<<i))?" incomplete":" complete");
    for(int i=0;i<8;++i)if((p[4]&(1<<i))&&!names[i].isEmpty())
        result<<names[i]+((p[5]&(1<<i))?" incomplete":" complete");
    return result.join(", ");
}
}
#endif
