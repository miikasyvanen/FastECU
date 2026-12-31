#ifndef ECU_LOG_TEMPLATES_H
#define ECU_LOG_TEMPLATES_H

#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QMap>
#include <QObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <cmath>

namespace log_templates {
inline QString defaultName(){return QStringLiteral("RPM(6800) vs Load(5.6) 16x16");}

struct Table {
    QString name,rows,cols;
    QString x,y,data;
    int view=0,mapping=0;
};

inline QStringList points(const QString &text){
    return text.split(QRegularExpression("[,;\\s]+"),Qt::SkipEmptyParts);
}
inline bool validAxis(const QStringList &values){
    if(values.isEmpty()||values.size()>64)return false;
    bool first=true;
    double previous=0;
    for(const auto &value:values){
        bool ok=false;
        const double n=value.toDouble(&ok);
        if(!ok||!std::isfinite(n)||(!first&&n<=previous))return false;
        previous=n;first=false;
    }
    return true;
}

inline void append(QDomDocument &doc,const Table &t){
    auto node=doc.createElement("log_custom_table");
    node.setAttribute("type",3);
    node.setAttribute("name",t.name);
    // Axis-only files need no FastECU-specific channel bindings.
    if(!t.x.isEmpty()){
        node.setAttribute("x",t.x);node.setAttribute("y",t.y);
        node.setAttribute("data",t.data);node.setAttribute("view",t.view);
        node.setAttribute("mapping",t.mapping);
    }
    const auto axis=[&](const QString &tag,const QString &text){
        auto axisNode=doc.createElement(tag);
        for(const auto &item:points(text)){
            auto value=doc.createElement("value");
            value.appendChild(doc.createTextNode(item));
            axisNode.appendChild(value);
        }
        node.appendChild(axisNode);
    };
    axis("rows",t.rows);axis("cols",t.cols);
    doc.documentElement().firstChildElement("ecu_tools").appendChild(node);
}

// Only seed a missing file. Never replace a supplied catalog at startup.
inline QString create(const QString &path,QSettings *legacy=nullptr){
    if(!QDir().mkpath(QFileInfo(path).absolutePath()))return QObject::tr("Cannot create the templates directory.");
    QDomDocument doc;
    doc.appendChild(doc.createElement("ecus"));
    doc.documentElement().appendChild(doc.createElement("ecu_tools"));
    Table stock;
    stock.name=defaultName();
    stock.rows="800 1200 1600 2000 2400 2800 3200 3600 4000 4400 4800 5200 5600 6000 6400 6800";
    stock.cols="0.35 0.70 1.05 1.40 1.75 2.10 2.45 2.80 3.15 3.50 3.85 4.20 4.55 4.90 5.25 5.60";
    append(doc,stock);
    // Migrate on first creation of the default catalog. Keep the INI as a backup.
    if(legacy&&!legacy->value("grid/migratedToXml",false).toBool()){
        legacy->beginGroup("templates");
        QStringList used{stock.name};
        for(const auto &key:legacy->childKeys()){
            const auto v=legacy->value(key).toStringList();
            auto name=QString::fromUtf8(QByteArray::fromHex(key.toLatin1())).trimmed();
            if(name.isEmpty()||v.size()!=7||!validAxis(points(v[3]))||!validAxis(points(v[4])))continue;
            while(used.contains(name))name+=" (INI)";
            used.append(name);
            append(doc,{name,v[4],v[3],v[0],v[1],v[2],v[5].toInt(),v[6].toInt()});
        }
        legacy->endGroup();
    }
    QLockFile lock(path+".lock");
    if(!lock.tryLock(0))return QObject::tr("Cannot lock the templates file.");
    QFile file(path);
    if(!file.open(QIODevice::WriteOnly|QIODevice::NewOnly))return file.errorString();
    const auto bytes=doc.toByteArray(2);
    if(file.write(bytes)!=bytes.size()||!file.flush()){
        const auto error=file.errorString();
        file.remove();
        return error;
    }
    file.close();
    if(legacy)legacy->setValue("grid/migratedToXml",true);
    return {};
}

class Catalog {
    QByteArray original_;
    QDomDocument document_;
    QMap<QString,Table> items_;
    static constexpr int limit=4*1024*1024;
    static QStringList axis(const QDomElement &table,const QString &tag){
        const auto a=table.firstChildElement(tag);
        if(!a.nextSiblingElement(tag).isNull())return {};
        QStringList result;
        for(auto v=a.firstChildElement();!v.isNull();v=v.nextSiblingElement()){
            if(v.tagName()!="value"||!v.firstChildElement().isNull())return {};
            result.append(v.text().trimmed());
        }
        return result;
    }
    QString commit(const QDomDocument &updated){
        const auto bytes=updated.toByteArray(2);
        if(bytes.size()>limit)return QObject::tr("Templates exceed 4 MiB.");
        QLockFile lock(path+".lock");
        if(!lock.tryLock(0))return QObject::tr("Cannot lock the templates file.");
        QFile current(path);
        if(original_.isEmpty()||!current.open(QIODevice::ReadOnly)||current.read(limit+1)!=original_)
            return QObject::tr("Templates changed or unavailable. Reload before editing.");
        current.close();
        QSaveFile out(path);
        if(!out.open(QIODevice::WriteOnly)||out.write(bytes)!=bytes.size()||!out.commit())return out.errorString();
        return read();
    }
public:
    const QString path;
    explicit Catalog(const QString &file):path(file){}
    QStringList names() const {return items_.keys();}
    Table table(const QString &name) const {return items_.value(name);}
    QString read(){
        QFile file(path);
        if(!file.open(QIODevice::ReadOnly))return file.errorString();
        const auto bytes=file.read(limit+1);
        if(bytes.size()>limit)return QObject::tr("Templates exceed 4 MiB.");
        if(file.error()!=QFile::NoError)return file.errorString();
        QDomDocument doc;
        if(bytes.contains("<!DOCTYPE"))return QObject::tr("Document type declarations are not supported.");
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        const auto result=doc.setContent(bytes,QDomDocument::ParseOption::Default);
        if(!result)return QObject::tr("XML line %1: %2").arg(result.errorLine).arg(result.errorMessage);
#else
        QString message;
        int line=0;
        if(!doc.setContent(bytes,false,&message,&line))return QObject::tr("XML line %1: %2").arg(line).arg(message);
#endif
        const auto root=doc.documentElement();
        const auto tools=root.firstChildElement("ecu_tools");
        if(root.tagName()!="ecus"||tools.isNull()||!tools.nextSiblingElement("ecu_tools").isNull())
            return QObject::tr("Expected <ecus> with one <ecu_tools> element.");
        QMap<QString,Table> parsed;
        for(auto node=tools.firstChildElement("log_custom_table");!node.isNull();node=node.nextSiblingElement("log_custom_table")){
            if(node.attribute("type")!="3")continue;
            Table t;
            t.name=node.attribute("name").trimmed();
            const auto rows=axis(node,"rows"),cols=axis(node,"cols");
            if(t.name.isEmpty()||parsed.contains(t.name)||!validAxis(rows)||!validAxis(cols))
                return QObject::tr("Invalid axis or duplicate template name: %1").arg(t.name);
            t.rows=rows.join(" ");t.cols=cols.join(" ");
            t.x=node.attribute("x");t.y=node.attribute("y");t.data=node.attribute("data");
            t.view=qBound(0,node.attribute("view").toInt(),5);
            t.mapping=qBound(0,node.attribute("mapping").toInt(),1);
            parsed.insert(t.name,t);
        }
        original_=bytes;document_=doc;items_=parsed;
        return {};
    }
    QString add(const Table &t){
        if(t.name.isEmpty()||items_.contains(t.name)||!validAxis(points(t.rows))||!validAxis(points(t.cols)))
            return QObject::tr("Invalid or duplicate template.");
        auto updated=document_.cloneNode().toDocument();
        append(updated,t);
        return commit(updated);
    }
    QString remove(const QString &name){
        auto updated=document_.cloneNode().toDocument();
        auto tools=updated.documentElement().firstChildElement("ecu_tools");
        for(auto node=tools.firstChildElement("log_custom_table");!node.isNull();node=node.nextSiblingElement("log_custom_table")){
            if(node.attribute("type")=="3"&&node.attribute("name").trimmed()==name){
                tools.removeChild(node);
                return commit(updated);
            }
        }
        return QObject::tr("Template not found. Reload before editing.");
    }
};
}
#endif
