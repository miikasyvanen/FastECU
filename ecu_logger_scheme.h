#ifndef ECU_LOGGER_SCHEME_H
#define ECU_LOGGER_SCHEME_H
#include "ecu_logger_definitions.h"
#include <QCoreApplication>
#include <QHash>
#include <QMap>

namespace ecu_logger {
// A scheme selects channels from an existing definition. It cannot change
// diagnostic addresses, expressions, adapter settings or output directories.
struct LoggerScheme {
    QDomDocument doc;
    QHash<QString,int> matched; // definition ID -> position in vendor XML
    QHash<QString,QString> units,graphIds;
    QStringList missing,badUnits;
    QVector<int> missingIndexes;
    static QString key(QString s){return s.simplified().remove(' ').toCaseFolded();}
    static QString route(const Definition &d){
        return QString("%1/%2/%3/%4").arg(d.id,d.can?"CAN":"KLine").arg(d.tester,0,16).arg(d.ecu,0,16);
    }
    static QString tr(const char *s){return QCoreApplication::translate("EcuLoggerWindow",s);}
    static bool readXml(const QByteArray &xml,QDomDocument &document){
        return xml.size()<=4*1024*1024&&!xml.contains("<!DOCTYPE")&&!xml.contains('\0')&&
               static_cast<bool>(document.setContent(xml))&&document.documentElement().tagName()=="logscheme";
    }
    QString parse(const QByteArray &xml,const Definition &d){
        *this=LoggerScheme();
        if(!readXml(xml,doc))return tr("Invalid logger scheme XML or file larger than 4 MiB.");
        const auto root=doc.documentElement();
        if(root.attribute("fastecu_route",route(d))!=route(d))
            return tr("Select the protocol and endpoint for %1 first.").arg(root.attribute("fastecu_route"));
        auto list=root.firstChildElement("parameter");
        if(list.isNull()||!list.nextSiblingElement("parameter").isNull())return tr("Expected one parameter list.");
        QHash<QString,QString> names;
        QHash<QString,int> rows;
        for(int i=0;i<d.parameters.size();++i){
            const auto &p=d.parameters[i];
            rows.insert(p.id,i);
            auto k=key(p.name);
            if(d.id=="OBD"&&k.endsWith("(obd)"))k.chop(5);
            if(!names.contains(k))names.insert(k,p.id);
            else if(names.value(k)!=p.id)names[k].clear();
        }
        QSet<QString> original;
        for(auto e=list.firstChildElement("element");!e.isNull();e=e.nextSiblingElement("element"))
            original.insert(key(e.attribute("name")));
        int index=0;
        for(auto e=list.firstChildElement("element");!e.isNull();e=e.nextSiblingElement("element"),++index){
            const auto name=e.attribute("name").trimmed();
            if(name.isEmpty()||index>=10000)return tr("Missing channel name or excessive channel count.");
            auto k=key(name);
            if(d.id=="OBD"&&k.endsWith("(obd)"))k.chop(5);
            QString id=e.attribute("fastecu_id");
            if(id.isEmpty()){
                id=names.value(k);
                // Keep Vehicle Speed and Vehicle Speed_ distinct when both are present.
                if(!names.contains(k)&&(k.endsWith('*')||k.endsWith('_'))){
                    const auto plain=k.left(k.size()-1);
                    if(!original.contains(plain))id=names.value(plain);
                }
            }
            // Definitions for different vehicles may reuse an ID for a different channel.
            const bool renamed=rows.contains(id)&&e.hasAttribute("fastecu_name")&&
                key(e.attribute("fastecu_name"))!=key(d.parameters[rows.value(id)].name);
            if(!rows.contains(id)||matched.contains(id)||renamed){
                missing.append(name);missingIndexes.append(index);continue;
            }
            matched.insert(id,index);
            graphIds.insert(key(name),id);
            if(!e.hasAttribute("fastecu_units"))continue;
            const auto unit=e.attribute("fastecu_units");
            for(const auto &v:d.parameters[rows.value(id)].conversions)
                if(v.units==unit){units.insert(id,unit);break;}
            if(!units.contains(id))badUnits.append(name+" ("+unit+")");
        }
        if(!index)return tr("The scheme contains no channels.");
        return {};
    }

    QByteArray serialize(const Definition &d,const QVector<int> &selected,const QVector<int> &choices,
                         const QSet<QString> &plotted,bool savePlots) const {
        QDomDocument out;
        if(!doc.documentElement().isNull())out=doc.cloneNode(true).toDocument();
        auto root=out.documentElement();
        if(root.isNull()){
            root=out.createElement("logscheme");out.appendChild(root);
            root.appendChild(out.createElement("parameter"));
        }
        root.setAttribute("fastecu_route",route(d));
        auto list=root.firstChildElement("parameter");
        QVector<QDomElement> old;
        for(auto e=list.firstChildElement("element");!e.isNull();e=e.nextSiblingElement("element"))old.append(e);
        QSet<QString> saved;
        for(int i=0;i<selected.size();++i){
            const auto &p=d.parameters[i];
            if(!selected[i]||saved.contains(p.id))continue;
            saved.insert(p.id);
            auto e=old.value(matched.value(p.id,-1));
            if(e.isNull()){
                e=out.createElement("element");list.appendChild(e);
                e.setAttribute("name",p.name);
                e.setAttribute("read_freq","1");e.setAttribute("trashsound","");
            }
            e.setAttribute("fastecu_id",p.id);
            e.setAttribute("fastecu_name",p.name);
            e.setAttribute("fastecu_units",p.conversions[choices[i]].units);
            if(savePlots)e.setAttribute("fastecu_plot",plotted.contains(p.id)?"1":"0");
        }
        // Keep unknown channels, vendor thresholds and dashboard sections.
        for(auto it=matched.cbegin();it!=matched.cend();++it)
            if(!saved.contains(it.key()))list.removeChild(old[it.value()]);
        if(out.firstChild().isProcessingInstruction()&&out.firstChild().nodeName()=="xml")
            out.removeChild(out.firstChild());
        return out.toByteArray(2);
    }

    struct Layout {
        QVector<QVector<int>> groups;
        QMap<int,QPair<double,double>> limits;
        QSet<int> checked;
        bool explicitChecks=false;
    };
    Layout layout(const Definition &d,const QVector<int> &cycle,const QVector<int> &choices) const {
        Layout out;
        QHash<QString,int> columns;
        for(int i=0;i<cycle.size();++i)columns.insert(d.parameters[cycle[i]].id,i);
        const auto root=doc.documentElement();
        for(auto e=root.firstChildElement("parameter").firstChildElement("element");!e.isNull();e=e.nextSiblingElement("element")){
            const auto id=e.attribute("fastecu_id");
            if(!columns.contains(id)||!e.hasAttribute("fastecu_plot"))continue;
            out.explicitChecks=true;
            if(e.attribute("fastecu_plot")=="1")out.checked.insert(columns.value(id));
        }
        QSet<int> seen;
        for(auto e=root.firstChildElement("graph").firstChildElement("element");!e.isNull();e=e.nextSiblingElement("element")){
            if(!e.attribute("parameterX").isEmpty())continue;
            QVector<int> group;
            for(int j=1;j<=10;++j){
                const auto field="parameter"+QString::number(j);
                const auto value=e.attribute(field);
                const int col=columns.value(graphIds.value(key(value.section('|',0,0))),-1);
                if(col<0||seen.contains(col))continue;
                group.append(col);seen.insert(col);
                const int row=cycle[col];
                const auto &unit=d.parameters[row].conversions[choices[row]].units;
                if(unit.compare(value.section('|',1),Qt::CaseInsensitive)!=0)continue;
                bool ok1=false,ok2=false;
                const double lo=e.attribute(field+"min").toDouble(&ok1),hi=e.attribute(field+"max").toDouble(&ok2);
                if(ok1&&ok2&&lo!=2147483647&&hi!=2147483647&&lo<hi&&std::isfinite(hi-lo))
                    out.limits.insert(col,qMakePair(lo,hi));
            }
            if(!group.isEmpty())out.groups.append(group);
        }
        if(!out.explicitChecks)out.checked=seen;
        return out;
    }
};
}
#endif
