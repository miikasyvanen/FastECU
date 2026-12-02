#ifndef ROM_DEFINITION_SIGNATURE_H
#define ROM_DEFINITION_SIGNATURE_H
#include <QDomElement>
#include <QStringList>

namespace rom_inspector {
// Length-prefix tokens to preserve unambiguous boundaries. Only fields that
// affect the table/axis layout or interpretation belong in this signature.
inline void definitionToken(QString &out,const QString &value) {
    out+=QString::number(value.size())+QLatin1Char(':')+value;
}
inline QString definitionFragment(const QDomElement &element) {
    const auto tag=element.tagName();
    const bool table=tag==QStringLiteral("table");
    const bool scaling=tag==QStringLiteral("scaling");
    const bool data=tag==QStringLiteral("data")||tag==QStringLiteral("state");
    // Ignore description, notes and other non-technical XML subtrees entirely.
    if(!table&&!scaling&&!data)return {};
    QStringList names;
    if(table)names=QStringList{QStringLiteral("type"),QStringLiteral("sizex"),QStringLiteral("sizey"),
                    QStringLiteral("elements"),QStringLiteral("startpos"),QStringLiteral("interval"),
                    QStringLiteral("scaling")};
    if(table||scaling)names+=QStringList{QStringLiteral("storagetype"),QStringLiteral("endian"),
                                    QStringLiteral("units"),QStringLiteral("unit"),
                                    QStringLiteral("expression"),QStringLiteral("to_byte"),
                                    QStringLiteral("from_byte"),QStringLiteral("toexpr"),QStringLiteral("frexpr")};
    if(data)names=QStringList{QStringLiteral("name"),QStringLiteral("value"),QStringLiteral("data")};
    names.sort(Qt::CaseSensitive);
    QString body;
    for(const auto &name:names) {
        if(element.hasAttribute(name)) {
            definitionToken(body,name);definitionToken(body,element.attribute(name));
        }
    }
    QString children;
    QString dataText;
    for(auto child=element.firstChild();!child.isNull();child=child.nextSibling()) {
        if(child.isElement()&&(table||scaling)) {
            const auto fragment=definitionFragment(child.toElement());
            if(!fragment.isEmpty())definitionToken(children,fragment);
        } else if(data&&(child.isText()||child.isCDATASection()))dataText+=child.nodeValue();
    }
    if(data)definitionToken(children,dataText.trimmed());
    // An address-only or description-only override contributes no new metadata.
    if(body.isEmpty()&&children.isEmpty())return {};
    QString out;
    definitionToken(out,tag);definitionToken(out,body);definitionToken(out,children);
    return out;
}
} // namespace rom_inspector
#endif
