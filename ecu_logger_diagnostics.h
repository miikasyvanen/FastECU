#ifndef ECU_LOGGER_DIAGNOSTICS_H
#define ECU_LOGGER_DIAGNOSTICS_H
#include "ecu_logger_definitions.h"

namespace ecu_logger {
struct LearnedBlock {
    QString name,expression,rowsAxis,colsAxis;
    Storage type;
    int rows,cols;
};
struct LearningPlan {
    QVector<LearnedBlock> blocks;
    std::vector<std::vector<uint32_t>> addresses;
    bool build(const QDomElement &group,const QString &id){
        blocks.clear();addresses.clear();
        QDomElement ecu;
        for(auto e=group.firstChildElement("learningecu");!e.isNull();e=e.nextSiblingElement("learningecu")){
            if(!e.attribute("ids").toUpper().remove(' ').split(',').contains(id))continue;
            if(!ecu.isNull())return false;
            ecu=e;
        }
        if(ecu.isNull())return false;
        const auto attr=[&](QString k,QString def=QString()){return ecu.attribute(k,group.attribute(k,def));};
        for(QString key:QStringList{"dam","flkc","aflearning","intake1","intake2","exhaust1","exhaust2"}){
            if(!ecu.hasAttribute(key))continue;
            const auto address=ecu.attribute(key);
            uint32_t base=0;
            if(!hexAddress(address,base)||!base)return false;
            if(address.size()<=8&&(base&0x800000u))base|=0xff000000u;
            const QString prefix=key=="aflearning"?"af":key=="flkc"||key=="dam"?key:QString("vvt");
            auto type=storage(attr(prefix+"type").toStdString(),0);
            type.littleEndian=attr("endian")=="little";
            const int rows=attr(prefix+"rows","1").toInt(),cols=attr(prefix+"cols","1").toInt();
            int stride=attr(prefix+"stride","0").toInt();
            if(!stride)stride=type.width;
            if(type.width<1||stride<type.width||stride>64||rows<1||cols<1||rows>32||cols>32||rows*cols>256)return false;
            if(uint64_t(base)+(rows*cols-1)*stride+type.width>0x100000000ULL)return false;
            blocks.append({key.toUpper(),attr(prefix+"expr","x"),attr(prefix+"rowvalues"),attr(prefix+"colvalues"),type,rows,cols});
            for(int i=0;i<rows*cols;++i){
                std::vector<uint32_t> bytes;
                for(int j=0;j<type.width;++j)bytes.push_back(base+i*stride+j);
                addresses.push_back(bytes);
            }
        }
        return !blocks.isEmpty();
    }
    bool render(const std::vector<Bytes> &data,QStringList &lines)const{
        if(data.size()!=addresses.size())return false;
        size_t pos=0;
        for(const auto &b:blocks){
            lines<<b.name;
            if(!b.rowsAxis.isEmpty())lines<<"Row boundaries: "+b.rowsAxis;
            if(!b.colsAxis.isEmpty())lines<<"Column boundaries: "+b.colsAxis;
            for(int r=0;r<b.rows;++r){
                QStringList cells;
                for(int c=0;c<b.cols;++c){
                    double x=0,y=0;
                    if(!decode(data[pos++],b.type,x)||!evaluate(b.expression.toStdString(),x,y))return false;
                    cells<<QString::number(y,'f',3).rightJustified(10);
                }
                lines<<cells.join(" ");
            }
        }
        return true;
    }
};
}
#endif
